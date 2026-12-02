// Self-update gate: the production UpdateService/UpdateLogic/UpdateRelaunch
// against a loopback fake GitHub. Manifests are signed by the real release
// tool or by openssl with throwaway keys from run.sh.
#include "UpdateLogic.h"
#include "UpdateRelaunch.h"
#include "UpdateService.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <cstdio>
#include <functional>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Zuuned::Update;

namespace {
int checks = 0, failures = 0;
void check(bool ok, const QString &what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAIL %s\n", qUtf8Printable(what));
    }
}

bool waitFor(const std::function<bool()> &done, int ms = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > ms)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return true;
}

void settle(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
}

QByteArray readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void writeFile(const QString &path, const QByteArray &bytes) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(bytes) != bytes.size())
        qFatal("cannot write %s", qPrintable(path));
}

// An ELF/AppImage type 2 header and seeded filler.
QByteArray fakeAppImage(qint64 size, quint32 seed) {
    QByteArray bytes(size, Qt::Uninitialized);
    QRandomGenerator rng(seed);
    for (qint64 i = 0; i < size; ++i)
        bytes[i] = char(rng.generate() & 0xff);
    const QByteArray head("\x7f" "ELF\x02\x01\x01\x00" "AI\x02", 11);
    bytes.replace(0, head.size(), head);
    return bytes;
}

QByteArray run(const QString &program, const QStringList &args, const QByteArray &input = {}) {
    QProcess p;
    p.start(program, args);
    if (!input.isEmpty())
        p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        std::fprintf(stderr, "%s %s failed: %s\n", qPrintable(program), qPrintable(args.join(' ')),
                     p.readAllStandardError().constData());
        return {};
    }
    return p.readAllStandardOutput();
}

QByteArray rawPublicKey(const QString &pem) {
    const QByteArray der = run(QStringLiteral("openssl"), {"pkey", "-in", pem, "-pubout", "-outform", "DER"});
    return der.right(32);
}

QString work() { return qEnvironmentVariable("UPDATE_TEST_WORK"); }

// base64 Ed25519 signature of `bytes` by `pem`, as the release tool writes it.
QByteArray sign(const QByteArray &bytes, const QString &pem) {
    const QString in = work() + "/sign-in", out = work() + "/sign-out";
    writeFile(in, bytes);
    run(QStringLiteral("openssl"), {"pkeyutl", "-sign", "-rawin", "-inkey", pem, "-in", in, "-out", out});
    return readFile(out).toBase64() + "\n";
}

QByteArray manifestJson(const QString &version, const QString &arch, const QString &asset, qint64 size,
                        const QByteArray &sha256Hex, const QString &product = QStringLiteral("zuuned-linux")) {
    QJsonObject o{{"format", 1}, {"product", product}, {"version", version}, {"arch", arch},
                  {"asset", asset}, {"size", double(size)}, {"sha256", QString::fromLatin1(sha256Hex)}};
    return QJsonDocument(o).toJson();
}

// ---- A minimal HTTP/1.1 server ------------------------------------------

struct Route {
    int status = 200;
    QByteArray body;
    QByteArray location;  // 302 to this path
    bool stall = false;   // send half the body, then hold the connection
    qint64 declared = -1; // Content-Length when it differs from the body
};

class FakeGitHub : public QObject {
public:
    FakeGitHub() {
        if (!server.listen(QHostAddress::LocalHost))
            qFatal("cannot listen");
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                socket->setParent(this);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onRead(socket); });
            }
        });
    }
    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
    QString url(const QString &path) const { return base() + path; }
    void set(const QString &path, const Route &route) { routes.insert(path, route); }
    int hitCount(const QString &path) const { return hits.value(path); }
    void reset() {
        routes.clear();
        hits.clear();
        for (QTcpSocket *s : std::as_const(held))
            if (s)
                s->abort();
        held.clear();
    }

private:
    void onRead(QTcpSocket *socket) {
        QByteArray &buf = buffers[socket];
        buf += socket->readAll();
        const int end = int(buf.indexOf("\r\n\r\n"));
        if (end < 0)
            return;
        const QList<QByteArray> line = buf.left(buf.indexOf("\r\n")).split(' ');
        buffers.remove(socket);
        QString path = line.size() > 1 ? QString::fromLatin1(line[1]) : QString();
        if (const int q = int(path.indexOf('?')); q >= 0)
            path.truncate(q);
        hits[path]++;
        const Route route = routes.value(path, Route{404, "not found"});
        if (!route.location.isEmpty()) {
            socket->write("HTTP/1.1 302 Found\r\nLocation: " + route.location
                          + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        const qint64 length = route.declared >= 0 ? route.declared : route.body.size();
        socket->write("HTTP/1.1 " + QByteArray::number(route.status) + " X\r\nContent-Length: "
                      + QByteArray::number(length) + "\r\nContent-Type: application/octet-stream\r\nConnection: close\r\n\r\n");
        if (route.stall) {
            socket->write(route.body.left(route.body.size() / 2));
            held.append(socket);
            return;
        }
        socket->write(route.body);
        socket->disconnectFromHost();
    }

    QTcpServer server;
    QHash<QString, Route> routes;
    QHash<QString, int> hits;
    QHash<QTcpSocket *, QByteArray> buffers;
    QList<QPointer<QTcpSocket>> held;
};

// ---- Fixtures --------------------------------------------------------------

struct Release {
    QString tag;
    bool draft = false;
    QJsonArray assets;
    QString body = QStringLiteral("## Changes\n\n- Better syncs. ![shot](https://example.com/x.png) <b>bold</b>");
    void add(const QString &name, const QString &url, qint64 size) {
        assets.append(QJsonObject{{"name", name}, {"browser_download_url", url}, {"size", double(size)}});
    }
    QJsonObject json() const {
        return {{"tag_name", tag}, {"draft", draft}, {"prerelease", true}, {"body", body},
                {"html_url", "https://github.com/badgeromen/zuuned-linux/releases/tag/" + tag}, {"assets", assets}};
    }
};

QByteArray releasesJson(const QList<Release> &releases) {
    QJsonArray a;
    for (const Release &r : releases)
        a.append(r.json());
    return QJsonDocument(a).toJson();
}

struct Published {
    QByteArray appImage;
    QByteArray manifest;
    QByteArray signature;
    QString name;
};

// The normal case: an AppImage and its description signed by the release tool.
Published publish(FakeGitHub &gh, const QString &version, qint64 size, quint32 seed,
                  const QString &arch = QStringLiteral("x86_64")) {
    Published p;
    p.name = QStringLiteral("Zuuned-Linux-%1-%2.AppImage").arg(version, arch);
    p.appImage = fakeAppImage(size, seed);
    const QString dir = work() + "/publish-" + version + "-" + arch;
    QDir().mkpath(dir);
    writeFile(dir + "/" + p.name, p.appImage);
    run(qEnvironmentVariable("UPDATE_TEST_TOOL"),
        {dir + "/" + p.name, version, arch, qEnvironmentVariable("UPDATE_TEST_KEY"), dir + "/out"});
    p.manifest = readFile(dir + "/out/zuuned-update-" + arch + ".json");
    p.signature = readFile(dir + "/out/zuuned-update-" + arch + ".json.sig");
    const QString tag = "/dl/v" + version + "/";
    gh.set(tag + p.name, {200, p.appImage});
    gh.set(tag + manifestName(arch), {200, p.manifest});
    gh.set(tag + signatureName(arch), {200, p.signature});
    return p;
}

Release releaseFor(FakeGitHub &gh, const QString &version, const Published &p,
                   const QString &arch = QStringLiteral("x86_64")) {
    Release r;
    r.tag = "v" + version;
    const QString tag = "/dl/v" + version + "/";
    r.add(p.name, gh.url(tag + p.name), p.appImage.size());
    r.add(manifestName(arch), gh.url(tag + manifestName(arch)), p.manifest.size());
    r.add(signatureName(arch), gh.url(tag + signatureName(arch)), p.signature.size());
    return r;
}

int caseNumber = 0;

struct Install {
    QString dir;
    QString path;
    QByteArray original;
};

Install installedAppImage() {
    Install in;
    in.dir = work() + QStringLiteral("/install-%1").arg(++caseNumber);
    QDir().mkpath(in.dir);
    in.path = in.dir + "/Zuuned.AppImage";
    in.original = fakeAppImage(300000, 7);
    writeFile(in.path, in.original);
    QFile::setPermissions(in.path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                                       | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
    return in;
}

UpdateConfig configFor(FakeGitHub &gh, const Install &in, const QString &group) {
    UpdateConfig c;
    c.feedUrl = gh.url("/repos/badgeromen/zuuned-linux/releases") + "?per_page=20";
    c.publicKey = rawPublicKey(qEnvironmentVariable("UPDATE_TEST_KEY"));
    c.currentVersion = QStringLiteral("0.3.0");
    c.arch = QStringLiteral("x86_64");
    c.appImagePath = in.path;
    c.settingsGroup = group;
    c.firstCheckDelayMs = 30;
    c.checkIntervalMs = 24LL * 60 * 60 * 1000;
    return c;
}

void setConsentDirect(const QString &group, const QString &consent, bool autoInstall = false) {
    QSettings s;
    s.beginGroup(group);
    s.setValue("consent", consent);
    s.setValue("autoInstall", autoInstall);
    s.sync();
}

bool leftovers(const QString &dir) {
    return !QDir(dir).entryList({".zuuned-update-*"}, QDir::Files | QDir::Hidden).isEmpty();
}

bool settledIn(UpdateService &s, std::initializer_list<const char *> states, int ms = 15000) {
    return waitFor([&] {
        for (const char *st : states)
            if (s.state() == QLatin1String(st))
                return true;
        return false;
    }, ms);
}

QString feedPath() { return QStringLiteral("/repos/badgeromen/zuuned-linux/releases"); }

// ---- Pure rules ------------------------------------------------------------

void testVersions() {
    check(compareVersions("0.3.0", "0.2.1") > 0, "0.3.0 is newer than 0.2.1");
    check(compareVersions("v0.2.1", "0.2.1") == 0, "a leading v is ignored");
    check(compareVersions("0.2", "0.2.0") == 0, "missing patch counts as 0");
    check(compareVersions("0.10.0", "0.9.9") > 0, "components compare as numbers");
    check(compareVersions("0.1.0-test.20261001", "0.1.0") < 0, "a prerelease sorts before its release");
    check(compareVersions("1.0.0-alpha", "1.0.0-alpha.1") < 0
              && compareVersions("1.0.0-alpha.1", "1.0.0-beta") < 0
              && compareVersions("1.0.0-beta.2", "1.0.0-beta.11") < 0,
          "SemVer prerelease precedence");
    check(compareVersions("1.0.0+build.5", "1.0.0") == 0, "build metadata is ignored");
    check(!Version::parse("latest").valid && !Version::parse("1..2").valid && !Version::parse("").valid
              && !Version::parse("1.0.0-").valid,
          "non-versions are invalid");
    check(compareVersions("garbage", "0.0.1") < 0, "an invalid version sorts lowest");
}

void testPickRelease() {
    auto rel = [](const QString &tag, bool withManifest, const QString &arch = "x86_64", bool draft = false) {
        Release r;
        r.tag = tag;
        r.draft = draft;
        r.add("Zuuned-Linux-" + tag.mid(1) + "-" + arch + ".AppImage", "https://h/a", 100);
        if (withManifest) {
            r.add(manifestName(arch), "https://h/m", 10);
            r.add(signatureName(arch), "https://h/s", 10);
        }
        return r;
    };
    QString error;
    auto pick = [&](const QList<Release> &list, const QString &current = "0.3.0") {
        return pickRelease(releasesJson(list), current, "x86_64", &error);
    };
    auto c = pick({rel("v0.2.1", true), rel("v0.3.1", true), rel("v0.4.0", true), rel("v0.3.5", true)});
    check(c && c->version == "0.4.0" && error.isEmpty(), "the highest newer signed release is picked");
    c = pick({rel("v0.4.0", true, "x86_64", true), rel("v0.3.1", true)});
    check(c && c->version == "0.3.1", "drafts are never picked");
    c = pick({rel("v0.4.0", false), rel("v0.3.1", true)});
    check(c && c->version == "0.3.1", "a release without a signed description is passed over");
    c = pick({rel("v0.4.0", true, "aarch64")});
    check(!c && error.isEmpty(), "another architecture's description does not count");
    c = pick({rel("v0.2.1", true), rel("v0.3.0", true)});
    check(!c && error.isEmpty(), "nothing newer: up to date");
    c = pick({rel("v0.3.0-rc.1", true)}, "0.3.0-beta.2");
    check(c && c->version == "0.3.0-rc.1", "prerelease builds see newer prereleases");
    c = pickRelease("{\"message\":\"API rate limit exceeded\"}", "0.3.0", "x86_64", &error);
    check(!c && !error.isEmpty(), "an unreadable list is an error, not up to date");
    c = pickRelease("[]", "dev", "x86_64", &error);
    check(!c && !error.isEmpty(), "a build without a release version cannot compare");
    c = pick({rel("v0.4.0", true)});
    check(c && !c->notes.contains("example.com/x.png") && !c->notes.contains("<b>") && c->notes.contains("Better syncs"),
          "release notes lose images and HTML, keep text");
}

void testManifest() {
    const QByteArray sha(64, 'a');
    QString error;
    check(parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", 123, sha), &error).has_value(), "a complete description parses");
    check(!parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", 123, sha, "other"), &error), "another product is refused");
    check(!parseManifest(manifestJson("0.4.0", "x86_64", "../Z.AppImage", 123, sha), &error)
              && !parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", 0, sha), &error)
              && !parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", kMaxAppImageBytes + 1, sha), &error)
              && !parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", 123, QByteArray(63, 'a')), &error)
              && !parseManifest(manifestJson("0.4.0", "x86_64", "Z.AppImage", 123, QByteArray(64, 'A')), &error)
              && !parseManifest(manifestJson("x", "x86_64", "Z.AppImage", 123, sha), &error)
              && !parseManifest("not json", &error),
          "incomplete or odd descriptions are refused");
}

void testSignatures() {
    const QByteArray key = rawPublicKey(qEnvironmentVariable("UPDATE_TEST_KEY"));
    const QByteArray other = rawPublicKey(qEnvironmentVariable("UPDATE_TEST_OTHER_KEY"));
    const QByteArray message = "the exact bytes";
    const QByteArray sig = decodeSignature(sign(message, qEnvironmentVariable("UPDATE_TEST_KEY")));
    check(sig.size() == 64, "an openssl signature decodes to 64 bytes");
    check(verifyEd25519(key, message, sig), "libgcrypt verifies an openssl Ed25519 signature");
    QByteArray flipped = message;
    flipped[0] = char(flipped[0] ^ 1);
    check(!verifyEd25519(key, flipped, sig), "a changed message fails");
    QByteArray badSig = sig;
    badSig[10] = char(badSig[10] ^ 0x40);
    check(!verifyEd25519(key, message, badSig), "a changed signature fails");
    check(!verifyEd25519(other, message, sig), "another key fails");
    check(decodeSignature("not base64!!").isEmpty() && decodeSignature(QByteArray(10, 'A')).isEmpty(),
          "malformed signatures decode to nothing");
    check(decodeHexKey("0a925c3aa2709a0b42440952feeb01aa8dcf74c0ca7fcb90af2349a464b4befc").size() == 32
              && decodeHexKey("xyz").isEmpty(),
          "hex keys decode");
}

void testEnvironment() {
    const QStringList env = {
        "HOME=/home/u", "APPDIR=/tmp/.mount_Zu1", "APPIMAGE=/home/u/Z.AppImage", "ARGV0=Z", "OWD=/home/u",
        "PATH=/tmp/.mount_Zu1/usr/bin:/usr/local/bin:/usr/bin",
        "LD_LIBRARY_PATH=/tmp/.mount_Zu1/usr/lib", "QT_PLUGIN_PATH=/tmp/.mount_Zu1/usr/plugins",
        "QML2_IMPORT_PATH=/tmp/.mount_Zu1/usr/qml:/opt/qml", "PATHX=/tmp/.mount_Zu1", "ZUUNED_AFTER_UPDATE=0",
        "XDG_RUNTIME_DIR=/run/user/1000",
    };
    const QStringList out = relaunchEnvironment(env, "/tmp/.mount_Zu1");
    check(out.contains("HOME=/home/u") && out.contains("XDG_RUNTIME_DIR=/run/user/1000") && out.contains("PATHX=/tmp/.mount_Zu1"),
          "ordinary variables are kept");
    check(!out.join('\n').contains("APPDIR=") && !out.join('\n').contains("APPIMAGE=")
              && !out.join('\n').contains("ARGV0=") && !out.join('\n').contains("OWD="),
          "the old AppImage's runtime variables are dropped");
    check(out.contains("PATH=/usr/local/bin:/usr/bin") && out.contains("QML2_IMPORT_PATH=/opt/qml"),
          "search paths lose the old mount, keep the rest");
    check(!out.join('\n').contains("LD_LIBRARY_PATH") && !out.join('\n').contains("QT_PLUGIN_PATH"),
          "a search path only into the old mount is dropped");
    check(out.count("ZUUNED_AFTER_UPDATE=1") == 1 && !out.contains("ZUUNED_AFTER_UPDATE=0"),
          "the new process is told it follows an update");
}

void testAppImageMagic() {
    const QString dir = work() + "/magic";
    QDir().mkpath(dir);
    writeFile(dir + "/good", fakeAppImage(64, 1));
    QByteArray bad = fakeAppImage(64, 1);
    bad[10] = 0x01; // type 1
    writeFile(dir + "/type1", bad);
    writeFile(dir + "/short", "\x7f" "ELF");
    check(looksLikeAppImage(dir + "/good") && !looksLikeAppImage(dir + "/type1") && !looksLikeAppImage(dir + "/short")
              && !looksLikeAppImage(dir + "/missing"),
          "only a type 2 AppImage header passes");
}

// ---- The service against the fake GitHub -----------------------------------

void testUnsupported(FakeGitHub &gh) {
    const Install in = installedAppImage();
    UpdateConfig c = configFor(gh, in, "unsupported");
    c.feedUrl.clear();
    setConsentDirect("unsupported", "on");
    UpdateService s(c);
    check(!s.supported() && !s.canInstall() && !s.installNote().isEmpty(), "a build without a feed does not update");
    s.checkNow();
    settle(150);
    check(gh.hitCount(feedPath()) == 0 && s.state() == "idle" && !s.error().isEmpty(),
          "it never contacts the feed, even when asked");
    UpdateConfig badKey = configFor(gh, in, "unsupported2");
    badKey.publicKey = "short";
    check(!UpdateService(badKey).supported(), "a build without a valid key does not update");
    UpdateConfig dev = configFor(gh, in, "unsupported3");
    dev.currentVersion = "dev";
    check(!UpdateService(dev).supported(), "a build without a release version does not update");
    UpdateConfig insecure = configFor(gh, in, "unsupported4");
    insecure.feedUrl = "http://example.com/repos/x/releases";
    check(!UpdateService(insecure).supported(), "a plain-HTTP feed off loopback is refused");
}

void testConsent(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    const Published p = publish(gh, "0.4.0", 400000, 11);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    {
        UpdateService s(configFor(gh, in, "consent-ask"));
        check(s.consent() == "ask", "consent starts unanswered");
        settle(300);
        check(gh.hitCount(feedPath()) == 0 && s.state() == "idle", "unanswered: no automatic check");
        s.setConsent("off");
        settle(200);
        check(s.consent() == "off" && gh.hitCount(feedPath()) == 0, "off: no automatic check");
        s.setConsent("bogus");
        check(s.consent() == "off", "unknown consent values are ignored");
        QSignalSpy finished(&s, &UpdateService::checkFinished);
        s.checkNow();
        check(settledIn(s, {"available", "failed"}) && s.state() == "available", "a manual check works with checks off");
        check(finished.count() == 1 && finished.first().value(0).toBool() && s.lastCheckManual(),
              "a manual check reports itself as manual");
    }
    gh.reset();
    publish(gh, "0.4.0", 400000, 11);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    setConsentDirect("consent-on", "on");
    UpdateService s(configFor(gh, in, "consent-on"));
    QSignalSpy finished(&s, &UpdateService::checkFinished);
    check(settledIn(s, {"available", "failed"}) && s.state() == "available", "on: the daily check runs after start");
    check(finished.count() == 1 && !finished.first().value(0).toBool(), "an automatic check reports itself as automatic");
    check(s.offerPending() && s.latestVersion() == "0.4.0" && qint64(s.downloadSize()) == 400000
              && s.releaseUrl().endsWith("/v0.4.0") && s.releaseNotes().contains("Better syncs"),
          "the found update is offered with its version, size, page and notes");
    check(s.lastChecked().isValid() && s.lastChecked().secsTo(QDateTime::currentDateTimeUtc()) < 60, "the check time is kept");
    check(gh.hitCount("/dl/v0.4.0/" + p.name) == 0 && QFile(in.path).size() == in.original.size(),
          "finding an update downloads nothing and changes nothing");
    // Another start within a day does not check again.
    UpdateService again(configFor(gh, in, "consent-on"));
    settle(300);
    check(gh.hitCount(feedPath()) == 1 && again.state() == "idle", "a check within the day is not repeated at start");
}

void testUpToDateAndErrors(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    const Published old = publish(gh, "0.2.1", 1000, 3);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.2.1", old)})});
    UpdateService s(configFor(gh, in, "uptodate"));
    QSignalSpy finished(&s, &UpdateService::checkFinished);
    s.checkNow();
    check(settledIn(s, {"upToDate", "failed"}) && s.state() == "upToDate" && !s.offerPending() && finished.count() == 1,
          "only older releases: up to date");
    gh.set(feedPath(), {500, "boom"});
    s.checkNow();
    check(settledIn(s, {"failed"}) && s.error().contains("GitHub"), "a server error is reported");
    gh.set(feedPath(), {200, "{\"message\":\"rate limited\"}"});
    s.checkNow();
    check(settledIn(s, {"failed"}) && !s.error().isEmpty() && !s.offerPending(), "an unreadable answer is a failure, not an offer");
}

void testInstall(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    const Published p = publish(gh, "0.4.0", 2500000, 21);
    Release r = releaseFor(gh, "0.4.0", p);
    // The AppImage arrives through a redirect, as GitHub serves assets.
    gh.set("/dl/v0.4.0/" + p.name, {302, {}, gh.url("/objects/blob-0.4.0").toLatin1()});
    gh.set("/objects/blob-0.4.0", {200, p.appImage});
    gh.set(feedPath(), {200, releasesJson({r})});
    UpdateService s(configFor(gh, in, "install"));
    check(s.canInstall() && s.installNote().isEmpty(), "a writable AppImage can replace itself");
    check(!s.requestRestart(), "no restart before anything is installed");
    s.checkNow();
    check(settledIn(s, {"available", "failed"}) && s.state() == "available", "the update is found");
    QSignalSpy progress(&s, &UpdateService::progressChanged);
    s.install();
    check(s.state() == "downloading", "install starts the download");
    check(settledIn(s, {"ready", "failed"}) && s.state() == "ready" && s.restartPending(), "the update installs");
    check(progress.count() > 0 && s.progress() == 1.0 && qint64(s.downloadedBytes()) == p.appImage.size(),
          "progress reaches the whole size");
    check(readFile(in.path) == p.appImage, "the AppImage file now holds the new version, byte for byte");
    check(QFileInfo(in.path).permissions() & QFile::ExeOwner, "the new AppImage is executable");
    check((QFileInfo(in.path).permissions() & QFile::ExeOther) && (QFileInfo(in.path).permissions() & QFile::ReadGroup),
          "the old file's permissions carry over");
    check(!leftovers(in.dir), "no partial download is left behind");
    check(gh.hitCount("/objects/blob-0.4.0") == 1, "the redirect was followed once");
    s.checkNow();
    settle(150);
    check(s.state() == "ready" && gh.hitCount(feedPath()) == 1, "no checks while the installed update waits for a restart");
    check(s.requestRestart() && relaunchTarget() == in.path, "restart is armed for the AppImage path");
    s.cancelRestart();
    check(relaunchTarget().isEmpty(), "and can be called off");

    // The next start of the new version says so once.
    UpdateConfig next = configFor(gh, in, "install");
    next.currentVersion = "0.4.0";
    {
        UpdateService started(next);
        check(started.justUpdatedTo() == "0.4.0", "the new version knows it was just installed");
        started.acknowledgeJustUpdated();
        check(started.justUpdatedTo().isEmpty(), "acknowledged");
    }
    UpdateService third(next);
    check(third.justUpdatedTo().isEmpty(), "only the first start says so");
}

void testRefusals(FakeGitHub &gh) {
    const QString key = qEnvironmentVariable("UPDATE_TEST_KEY");
    const QString other = qEnvironmentVariable("UPDATE_TEST_OTHER_KEY");
    struct Case {
        const char *name;
        std::function<void(FakeGitHub &, Published &, Release &)> spoil;
        bool atCheck; // refused before any download
        const char *errorPart;
    };
    const QList<Case> cases = {
        {"tampered description", [](FakeGitHub &g, Published &p, Release &) {
             QByteArray m = p.manifest;
             m.replace("\"size\": 600000", "\"size\": 600001");
             g.set("/dl/v0.4.0/" + manifestName("x86_64"), {200, m});
         }, true, "not signed"},
        {"signed by another key", [other](FakeGitHub &g, Published &p, Release &) {
             g.set("/dl/v0.4.0/" + signatureName("x86_64"), {200, sign(p.manifest, other)});
         }, true, "not signed"},
        {"garbage signature", [](FakeGitHub &g, Published &, Release &) {
             g.set("/dl/v0.4.0/" + signatureName("x86_64"), {200, "AAAA"});
         }, true, "not signed"},
        {"description for an older version", [key](FakeGitHub &g, Published &p, Release &) {
             const QByteArray sha = QCryptographicHash::hash(p.appImage, QCryptographicHash::Sha256).toHex();
             const QByteArray m = manifestJson("0.3.9", "x86_64", p.name, p.appImage.size(), sha);
             g.set("/dl/v0.4.0/" + manifestName("x86_64"), {200, m});
             g.set("/dl/v0.4.0/" + signatureName("x86_64"), {200, sign(m, key)});
         }, true, "doesn't match"},
        {"description for another file", [key](FakeGitHub &g, Published &p, Release &) {
             const QByteArray sha = QCryptographicHash::hash(p.appImage, QCryptographicHash::Sha256).toHex();
             const QByteArray m = manifestJson("0.4.0", "x86_64", "Other.AppImage", p.appImage.size(), sha);
             g.set("/dl/v0.4.0/" + manifestName("x86_64"), {200, m});
             g.set("/dl/v0.4.0/" + signatureName("x86_64"), {200, sign(m, key)});
         }, true, "doesn't match"},
        {"release asset size differs", [](FakeGitHub &g, Published &p, Release &r) {
             QJsonArray assets;
             for (const QJsonValue &v : std::as_const(r.assets)) {
                 QJsonObject a = v.toObject();
                 if (a.value("name").toString() == p.name)
                     a.insert("size", double(p.appImage.size() + 1));
                 assets.append(a);
             }
             r.assets = assets;
             Q_UNUSED(g);
         }, true, "doesn't match"},
        {"download differs from the checksum", [](FakeGitHub &g, Published &p, Release &) {
             g.set("/dl/v0.4.0/" + p.name, {200, fakeAppImage(p.appImage.size(), 999)});
         }, false, "checksum"},
        {"download larger than signed", [](FakeGitHub &g, Published &p, Release &) {
             g.set("/dl/v0.4.0/" + p.name, {200, p.appImage + QByteArray(4096, 'x')});
         }, false, "larger"},
        {"download cut short", [](FakeGitHub &g, Published &p, Release &) {
             g.set("/dl/v0.4.0/" + p.name, {200, p.appImage.left(p.appImage.size() - 100)});
         }, false, "ended early"},
        {"signed, but not an AppImage", [key](FakeGitHub &g, Published &p, Release &) {
             QByteArray notApp = p.appImage;
             notApp[9] = 'X';
             const QByteArray sha = QCryptographicHash::hash(notApp, QCryptographicHash::Sha256).toHex();
             const QByteArray m = manifestJson("0.4.0", "x86_64", p.name, notApp.size(), sha);
             g.set("/dl/v0.4.0/" + p.name, {200, notApp});
             g.set("/dl/v0.4.0/" + manifestName("x86_64"), {200, m});
             g.set("/dl/v0.4.0/" + signatureName("x86_64"), {200, sign(m, key)});
         }, false, "not an AppImage"},
        {"insecure asset address", [](FakeGitHub &g, Published &, Release &r) {
             QJsonArray assets;
             for (const QJsonValue &v : std::as_const(r.assets)) {
                 QJsonObject a = v.toObject();
                 if (a.value("name").toString().endsWith(".AppImage"))
                     a.insert("browser_download_url", "http://example.com/x.AppImage");
                 assets.append(a);
             }
             r.assets = assets;
             Q_UNUSED(g);
         }, true, "doesn't match"},
    };
    for (const Case &c : cases) {
        gh.reset();
        const Install in = installedAppImage();
        Published p = publish(gh, "0.4.0", 600000, 31);
        Release r = releaseFor(gh, "0.4.0", p);
        c.spoil(gh, p, r);
        gh.set(feedPath(), {200, releasesJson({r})});
        UpdateService s(configFor(gh, in, QStringLiteral("refuse-%1").arg(caseNumber)));
        s.checkNow();
        settledIn(s, {"available", "failed"});
        if (c.atCheck) {
            check(s.state() == "failed" && !s.offerPending() && s.error().contains(c.errorPart),
                  QStringLiteral("%1: refused at the check (%2)").arg(c.name, s.error()));
            s.install();
            settle(100);
            check(gh.hitCount("/dl/v0.4.0/" + p.name) == 0, QStringLiteral("%1: nothing downloaded").arg(c.name));
        } else {
            check(s.state() == "available", QStringLiteral("%1: offered").arg(c.name));
            s.install();
            settledIn(s, {"ready", "failed"});
            check(s.state() == "failed" && s.error().contains(c.errorPart) && !s.restartPending(),
                  QStringLiteral("%1: refused after the download (%2)").arg(c.name, s.error()));
        }
        check(readFile(in.path) == in.original && !leftovers(in.dir),
              QStringLiteral("%1: the installed AppImage is untouched, nothing left behind").arg(c.name));
    }
}

void testAnswers(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    const Published p4 = publish(gh, "0.4.0", 300000, 41);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p4)})});
    UpdateService s(configFor(gh, in, "answers"));
    s.checkNow();
    settledIn(s, {"available", "failed"});
    s.dismissOffer();
    check(!s.offerPending() && s.state() == "available", "Later hides the offer for now");
    s.checkNow();
    settledIn(s, {"available", "failed"});
    check(!s.offerPending(), "the same version stays put off this session");
    s.skipVersion();
    UpdateService fresh(configFor(gh, in, "answers"));
    fresh.checkNow();
    settledIn(fresh, {"available", "failed"});
    check(fresh.state() == "available" && !fresh.offerPending(), "a skipped version is not offered again after a restart");
    const Published p5 = publish(gh, "0.5.0", 300000, 51);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p4), releaseFor(gh, "0.5.0", p5)})});
    fresh.checkNow();
    settledIn(fresh, {"available", "failed"});
    check(fresh.offerPending() && fresh.latestVersion() == "0.5.0", "a newer version is offered again");
    s.checkNow();
    settledIn(s, {"available", "failed"});
    check(s.offerPending() && s.latestVersion() == "0.5.0", "a newer version than the one put off is offered");
}

void testAutomaticInstall(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    const Published p = publish(gh, "0.4.0", 500000, 61);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    setConsentDirect("auto", "on", true);
    UpdateService s(configFor(gh, in, "auto"));
    bool everOffered = false;
    QStringList states;
    QObject::connect(&s, &UpdateService::changed, &s, [&] {
        everOffered = everOffered || s.offerPending();
        if (states.isEmpty() || states.last() != s.state())
            states.append(s.state());
    });
    check(settledIn(s, {"ready", "failed"}) && s.state() == "ready" && readFile(in.path) == p.appImage,
          "automatic installs need no click");
    check(!everOffered && states == QStringList({"checking", "downloading", "verifying", "ready"}),
          QStringLiteral("an automatic install never shows the offer (%1)").arg(states.join(" > ")));
    check(!s.offerPending() && s.restartPending(), "nothing to answer, only the restart");

    gh.reset();
    const Install in2 = installedAppImage();
    publish(gh, "0.4.0", 500000, 61);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    setConsentDirect("auto-skipped", "on", true);
    {
        QSettings st;
        st.setValue("auto-skipped/skippedVersion", "0.4.0");
    }
    UpdateService skipped(configFor(gh, in2, "auto-skipped"));
    check(settledIn(skipped, {"available", "failed"}) && skipped.state() == "available", "the skipped version is found");
    settle(200);
    check(skipped.state() == "available" && readFile(in2.path) == in2.original,
          "a skipped version is not installed automatically");

    gh.reset();
    const Install in3 = installedAppImage();
    publish(gh, "0.4.0", 500000, 61);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    setConsentDirect("auto-off", "off", true);
    UpdateService off(configFor(gh, in3, "auto-off"));
    settle(300);
    check(gh.hitCount(feedPath()) == 0 && readFile(in3.path) == in3.original,
          "automatic installs never run with checks off");
}

void testStaleSweep(FakeGitHub &gh) {
    const Install in = installedAppImage();
    writeFile(in.dir + "/.zuuned-update-AbC123", "left by a crash");
    writeFile(in.dir + "/.zuuned-other", "not ours");
    UpdateService s(configFor(gh, in, "sweep"));
    check(!QFile::exists(in.dir + "/.zuuned-update-AbC123") && QFile::exists(in.dir + "/.zuuned-other")
              && readFile(in.path) == in.original,
          "a partial update left by a killed run is removed at start, nothing else");
}

void testCannotInstall(FakeGitHub &gh) {
    gh.reset();
    const Published p = publish(gh, "0.4.0", 300000, 71);
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    Install in = installedAppImage();
    UpdateConfig notAppImage = configFor(gh, in, "cannot-1");
    notAppImage.appImagePath.clear();
    UpdateService a(notAppImage);
    a.checkNow();
    settledIn(a, {"available", "failed"});
    check(a.supported() && !a.canInstall() && !a.installNote().isEmpty() && a.offerPending(),
          "not an AppImage: the update is still offered (as a download)");
    a.install();
    settle(100);
    check(a.state() == "available" && gh.hitCount("/dl/v0.4.0/" + p.name) == 0, "and install does nothing");

    Install ro = installedAppImage();
    chmod(QFile::encodeName(ro.dir).constData(), 0555);
    UpdateService b(configFor(gh, ro, "cannot-2"));
    check(!b.canInstall() && b.installNote().contains(ro.dir), "a read-only folder: cannot replace, says where");
    chmod(QFile::encodeName(ro.dir).constData(), 0755);
}

void testCancel(FakeGitHub &gh) {
    gh.reset();
    const Install in = installedAppImage();
    Published p = publish(gh, "0.4.0", 3000000, 81);
    gh.set("/dl/v0.4.0/" + p.name, {200, p.appImage, {}, true});
    gh.set(feedPath(), {200, releasesJson({releaseFor(gh, "0.4.0", p)})});
    UpdateService s(configFor(gh, in, "cancel"));
    s.checkNow();
    settledIn(s, {"available", "failed"});
    s.install();
    check(waitFor([&] { return s.downloadedBytes() > 0; }), "the stalled download started");
    // Qt keeps the partial download unnamed (O_TMPFILE) where it can.
    check(readFile(in.path) == in.original, "the AppImage is untouched while downloading");
    s.cancel();
    check(s.state() == "available" && !leftovers(in.dir) && readFile(in.path) == in.original,
          "cancel removes the partial file and leaves the AppImage alone");
    gh.set("/dl/v0.4.0/" + p.name, {200, p.appImage});
    s.install();
    check(settledIn(s, {"ready", "failed"}) && s.state() == "ready", "installing after a cancel works");
}

void testRelaunch() {
    const QString dir = work() + "/relaunch";
    QDir().mkpath(dir);
    const QString script = dir + "/fake.AppImage";
    const QString out = dir + "/env.txt";
    writeFile(script, QStringLiteral("#!/bin/sh\nenv > '%1.tmp' && mv '%1.tmp' '%1'\n").arg(out).toUtf8());
    QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    qputenv("APPDIR", "/tmp/.mount_Old");
    qputenv("APPIMAGE", "/old/Zuuned.AppImage");
    setRelaunchTarget(QString());
    check(!relaunchIfRequested(), "nothing to relaunch by default");
    setRelaunchTarget(script);
    check(relaunchIfRequested(), "the relaunch starts the AppImage");
    check(waitFor([&] { return QFile::exists(out); }, 5000), "the new process ran");
    const QString env = QString::fromUtf8(readFile(out));
    check(env.contains("ZUUNED_AFTER_UPDATE=1") && !env.contains("APPDIR=") && !env.contains("APPIMAGE="),
          "with the update marker and without the old AppImage's variables");

    // The new process inherits nothing but stdin, stdout and the stderr it
    // is handed. Seen on a desktop (November 15): it held the old AppImage
    // runtime's pipe and mount folder, so the old version's mount and its
    // replaced file stayed until the new Zuuned quit. And while the session
    // log captures, fd 2 is the capture pipe, whose reader exits with us.
    const QString fds = dir + "/fds.txt";
    const QString console = dir + "/console.txt";
    writeFile(script, QStringLiteral("#!/bin/sh\necho child-stderr >&2\n"
                                     "for f in /proc/$$/fd/*; do echo \"${f##*/} $(readlink \"$f\")\"; done"
                                     " > '%1.tmp' && mv '%1.tmp' '%1'\n").arg(fds).toUtf8());
    int keepalive[2] {-1, -1};
    int capture[2] {-1, -1};
    const bool made = ::pipe(keepalive) == 0 && ::pipe2(capture, O_CLOEXEC) == 0;
    const int folder = ::open(QFile::encodeName(dir).constData(), O_RDONLY | O_DIRECTORY);
    const int folderHigh = ::fcntl(folder, F_DUPFD, 1023); // like the runtime's mount folder
    const int consoleFd = ::open(QFile::encodeName(console).constData(),
                                 O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const int savedStderr = ::fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
    check(made && folder >= 0 && folderHigh >= 1023 && consoleFd >= 0 && savedStderr >= 0,
          "descriptors for the inheritance check");
    struct stat keepaliveStat {}, captureStat {};
    ::fstat(keepalive[1], &keepaliveStat);
    ::fstat(capture[1], &captureStat);
    ::dup2(capture[1], STDERR_FILENO); // as the session log does while capturing
    setRelaunchTarget(script);
    const bool started = relaunchIfRequested(consoleFd);
    ::dup2(savedStderr, STDERR_FILENO);
    check(started, "the relaunch starts with descriptors open");
    check(waitFor([&] { return QFile::exists(fds); }, 5000), "and the new process ran");
    QHash<int, QString> open;
    for (const QByteArray &line : readFile(fds).split('\n')) {
        const qsizetype space = line.indexOf(' ');
        if (space > 0)
            open.insert(line.left(space).toInt(), QString::fromUtf8(line.mid(space + 1)));
    }
    const QString keepalivePipe = QStringLiteral("pipe:[%1]").arg(keepaliveStat.st_ino);
    const QString capturePipe = QStringLiteral("pipe:[%1]").arg(captureStat.st_ino);
    const QString folderPath = QFileInfo(dir).canonicalFilePath();
    bool leaked = false;
    for (auto it = open.cbegin(); it != open.cend(); ++it)
        leaked = leaked || it.value() == keepalivePipe || it.value() == capturePipe || it.value() == folderPath;
    check(!open.isEmpty() && !leaked && !open.contains(folderHigh),
          "it inherits no pipe or folder of the old process");
    check(open.value(STDERR_FILENO) == QFileInfo(console).canonicalFilePath()
              && readFile(console).contains("child-stderr"),
          "its stderr is the one handed to it, not the capture pipe");
    check(open.contains(STDIN_FILENO) && open.contains(STDOUT_FILENO), "stdin and stdout pass through");
    for (int fd : {keepalive[0], keepalive[1], capture[0], capture[1], folder, folderHigh, consoleFd, savedStderr})
        if (fd >= 0)
            ::close(fd);

    setRelaunchTarget(dir + "/missing");
    check(!relaunchIfRequested(), "a missing target is not started");
    setRelaunchTarget(QString());
    qunsetenv("APPDIR");
    qunsetenv("APPIMAGE");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("ZuunedUpdateTest");
    QCoreApplication::setApplicationName("ZuunedUpdateTest");
    if (work().isEmpty()) {
        std::fprintf(stderr, "run through tests/auto-update/run.sh\n");
        return 2;
    }
    ensureCrypto();
    testVersions();
    testPickRelease();
    testManifest();
    testSignatures();
    testEnvironment();
    testAppImageMagic();
    FakeGitHub gh;
    testUnsupported(gh);
    testConsent(gh);
    testUpToDateAndErrors(gh);
    testInstall(gh);
    testRefusals(gh);
    testAnswers(gh);
    testAutomaticInstall(gh);
    testCannotInstall(gh);
    testStaleSweep(gh);
    testCancel(gh);
    testRelaunch();
    std::printf("auto-update: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
