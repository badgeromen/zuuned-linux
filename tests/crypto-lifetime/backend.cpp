#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <atomic>
#include <barrier>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sys/prctl.h>
#include <thread>
#include <vector>

int main(int argc, char **argv) {
    if ((argc != 2 && argc != 3) || (argc == 3 && std::strcmp(argv[2], "--unanchored") != 0)) return 2;
    // RLIMIT_CORE alone does not suppress a piped systemd-coredump handler.
    if (prctl(PR_SET_DUMPABLE, 0) != 0) return 6;
    // Match main.cpp: acquire before Qt/app startup and release after every
    // worker and Qt object. Never reset/move this object during the run.
    std::unique_ptr<QCryptographicHash> lifetime;
    if (argc == 2) lifetime = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    if (lifetime && lifetime->result().size() != 32) return 3;
    QCoreApplication app(argc, argv);
    QFile file(QString::fromLocal8Bit(argv[1]));
    if (!file.open(QIODevice::ReadOnly)) return 4;
    const QByteArray pem = file.readAll();
    if (pem.isEmpty()) return 5;
    constexpr int iterations = 200;
    std::atomic_int failures{0};
    std::barrier start(4);
    std::vector<std::thread> workers;
    // No TLS warmup before the barrier: certificate backend initialization
    // must overlap temporary digest creation/destruction as in the crash.
    for (int worker = 0; worker < 4; ++worker) {
        workers.emplace_back([&, worker] {
            start.arrive_and_wait();
            if (worker < 2) {
                const auto algorithm = worker == 0 ? QCryptographicHash::Md5 : QCryptographicHash::Sha256;
                const QByteArray expected = worker == 0
                    ? QByteArray("900150983cd24fb0d6963f7d28e17f72")
                    : QByteArray("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
                for (int i = 0; i < iterations * 50; ++i)
                    if (QCryptographicHash::hash(QByteArrayView("abc", 3), algorithm).toHex() != expected)
                        ++failures;
            } else {
                const auto configuration = QSslConfiguration::defaultConfiguration();
                // Accessing a public key exercises Qt's X509 duplication and
                // OpenSSL decoder method enumeration, not just PEM tokenizing.
                for (int i = 0; i < iterations; ++i) {
                    const auto certificates = QSslCertificate::fromData(pem);
                    if (certificates.size() != 1 || certificates.front().publicKey().isNull())
                        ++failures;
                }
            }
        });
    }
    for (auto &worker : workers) worker.join();
    if (lifetime && lifetime->result().size() != 32) ++failures;
    if (failures.load()) std::fprintf(stderr, "Crypto lifetime: %d invalid results\n", failures.load());
    return failures.load() ? 1 : 0;
}
