#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>

// The parts of the updater that need no network or event loop, kept apart
// so the tests can drive each rule directly.
namespace Zuuned::Update {

// "0.3.0", "v0.3.0", "0.1.0-test.20261001". Missing minor/patch count as 0.
struct Version {
    QList<int> core;
    QStringList prerelease;
    bool valid = false;
    static Version parse(QString text);
};
// <0, 0, >0 like strcmp; SemVer 2.0 precedence. Invalid sorts lowest.
int compareVersions(const Version &a, const Version &b);
int compareVersions(const QString &a, const QString &b);

struct ReleaseAsset {
    QString url;
    qint64 size = 0;
};

// One GitHub release that is newer than the running version and carries a
// signed update manifest for this architecture.
struct ReleaseCandidate {
    QString version;      // tag without the leading "v"
    QString tag;
    QString notes;        // sanitized Markdown
    QString htmlUrl;
    QString manifestUrl;
    QString signatureUrl;
    QHash<QString, ReleaseAsset> assets;
};

QString manifestName(const QString &arch);   // zuuned-update-<arch>.json
QString signatureName(const QString &arch);  // zuuned-update-<arch>.json.sig

// Picks the highest published (non-draft) release newer than `current` that
// has both manifest assets for `arch`. nullopt with an empty error means up
// to date; a non-empty error means the list could not be read.
std::optional<ReleaseCandidate> pickRelease(const QByteArray &releasesJson,
                                            const QString &current,
                                            const QString &arch,
                                            QString *error);

// The signed description of one AppImage (format 1).
struct Manifest {
    QString version;
    QString arch;
    QString asset;
    qint64 size = 0;
    QByteArray sha256; // raw 32 bytes
};
inline constexpr char kProduct[] = "zuuned-linux";
inline constexpr qint64 kMaxAppImageBytes = 1024LL * 1024 * 1024;
std::optional<Manifest> parseManifest(const QByteArray &bytes, QString *error);

// Initializes libgcrypt the way libzune's MTPZ code does (idempotent). Call
// once early in main, before any worker thread may touch libgcrypt.
bool ensureCrypto();
// Ed25519 (RFC 8032, pure) over `message`; `signature` is 64 raw bytes,
// `publicKey` 32 raw bytes.
bool verifyEd25519(const QByteArray &publicKey, const QByteArray &message,
                   const QByteArray &signature);
// The .sig asset: base64 of the 64-byte signature, surrounding whitespace allowed.
QByteArray decodeSignature(const QByteArray &text);
QByteArray decodeHexKey(const QString &hex); // 64 hex chars -> 32 bytes, else empty

// Release notes come from the network: keep text and links, drop images and
// HTML (QML rich text would fetch remote images), bound the length.
QString sanitizeNotes(const QString &markdown);

// ELF header with the AppImage type 2 magic ("AI\x02" at offset 8).
bool looksLikeAppImage(const QString &path);

// "x86_64" / "aarch64" for the architecture this binary was built for.
QString buildArch();

// The environment for the relaunched AppImage: the old AppImage's mount and
// runtime variables removed, ZUUNED_AFTER_UPDATE=1 added.
QStringList relaunchEnvironment(const QStringList &environment, const QString &appDir);

} // namespace Zuuned::Update
