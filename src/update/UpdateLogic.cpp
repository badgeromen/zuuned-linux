#include "UpdateLogic.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>

#include <gcrypt.h>

namespace Zuuned::Update {

Version Version::parse(QString text) {
    Version v;
    text = text.trimmed();
    if (text.startsWith(QLatin1Char('v')) || text.startsWith(QLatin1Char('V')))
        text.remove(0, 1);
    // Build metadata never affects precedence.
    if (const int plus = text.indexOf(QLatin1Char('+')); plus >= 0)
        text.truncate(plus);
    QString core = text;
    if (const int dash = text.indexOf(QLatin1Char('-')); dash >= 0) {
        core = text.left(dash);
        const QString pre = text.mid(dash + 1);
        if (pre.isEmpty())
            return v;
        v.prerelease = pre.split(QLatin1Char('.'));
        for (const QString &id : v.prerelease)
            if (id.isEmpty())
                return Version();
    }
    const QStringList parts = core.split(QLatin1Char('.'));
    if (parts.isEmpty() || parts.size() > 4)
        return Version();
    for (const QString &part : parts) {
        bool ok = false;
        const int n = part.toInt(&ok);
        if (!ok || n < 0 || part.isEmpty())
            return Version();
        v.core.append(n);
    }
    while (v.core.size() < 3)
        v.core.append(0);
    v.valid = true;
    return v;
}

int compareVersions(const Version &a, const Version &b) {
    if (a.valid != b.valid)
        return a.valid ? 1 : -1;
    if (!a.valid)
        return 0;
    const int n = int(qMax(a.core.size(), b.core.size()));
    for (int i = 0; i < n; ++i) {
        const int x = i < a.core.size() ? a.core[i] : 0;
        const int y = i < b.core.size() ? b.core[i] : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    // A release outranks its prereleases.
    if (a.prerelease.isEmpty() != b.prerelease.isEmpty())
        return a.prerelease.isEmpty() ? 1 : -1;
    const int m = int(qMin(a.prerelease.size(), b.prerelease.size()));
    for (int i = 0; i < m; ++i) {
        bool an = false, bn = false;
        const qlonglong x = a.prerelease[i].toLongLong(&an);
        const qlonglong y = b.prerelease[i].toLongLong(&bn);
        if (an && bn) {
            if (x != y)
                return x < y ? -1 : 1;
        } else if (an != bn) {
            return an ? -1 : 1; // numeric identifiers sort first
        } else if (const int c = QString::compare(a.prerelease[i], b.prerelease[i]); c != 0) {
            return c < 0 ? -1 : 1;
        }
    }
    if (a.prerelease.size() != b.prerelease.size())
        return a.prerelease.size() < b.prerelease.size() ? -1 : 1;
    return 0;
}

int compareVersions(const QString &a, const QString &b) {
    return compareVersions(Version::parse(a), Version::parse(b));
}

QString manifestName(const QString &arch) {
    return QStringLiteral("zuuned-update-%1.json").arg(arch);
}

QString signatureName(const QString &arch) {
    return manifestName(arch) + QStringLiteral(".sig");
}

std::optional<ReleaseCandidate> pickRelease(const QByteArray &releasesJson,
                                            const QString &current,
                                            const QString &arch,
                                            QString *error) {
    if (error)
        error->clear();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(releasesJson, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        if (error)
            *error = QStringLiteral("GitHub's release list could not be read");
        return std::nullopt;
    }
    const Version running = Version::parse(current);
    if (!running.valid) {
        if (error)
            *error = QStringLiteral("this build's version (%1) is not a release version").arg(current);
        return std::nullopt;
    }
    std::optional<ReleaseCandidate> best;
    Version bestVersion;
    const QString manifest = manifestName(arch);
    const QString signature = signatureName(arch);
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject release = value.toObject();
        if (release.value(QStringLiteral("draft")).toBool(true))
            continue;
        const QString tag = release.value(QStringLiteral("tag_name")).toString();
        const Version version = Version::parse(tag);
        if (!version.valid || compareVersions(version, running) <= 0)
            continue;
        if (best && compareVersions(version, bestVersion) <= 0)
            continue;
        ReleaseCandidate candidate;
        for (const QJsonValue &a : release.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject asset = a.toObject();
            const QString name = asset.value(QStringLiteral("name")).toString();
            const QString url = asset.value(QStringLiteral("browser_download_url")).toString();
            if (name.isEmpty() || url.isEmpty())
                continue;
            candidate.assets.insert(name, {url, qint64(asset.value(QStringLiteral("size")).toDouble(-1))});
        }
        if (!candidate.assets.contains(manifest) || !candidate.assets.contains(signature))
            continue; // released before signed updates, or not built for this arch yet
        candidate.tag = tag;
        candidate.version = tag.startsWith(QLatin1Char('v')) || tag.startsWith(QLatin1Char('V'))
                                ? tag.mid(1) : tag;
        candidate.notes = sanitizeNotes(release.value(QStringLiteral("body")).toString());
        candidate.htmlUrl = release.value(QStringLiteral("html_url")).toString();
        candidate.manifestUrl = candidate.assets.value(manifest).url;
        candidate.signatureUrl = candidate.assets.value(signature).url;
        best = candidate;
        bestVersion = version;
    }
    return best;
}

std::optional<Manifest> parseManifest(const QByteArray &bytes, QString *error) {
    auto refuse = [error](const QString &why) -> std::optional<Manifest> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return refuse(QStringLiteral("the update description is not valid JSON"));
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("format")).toInt() != 1)
        return refuse(QStringLiteral("the update description has an unknown format"));
    if (o.value(QStringLiteral("product")).toString() != QLatin1String(kProduct))
        return refuse(QStringLiteral("the update description is for another product"));
    Manifest m;
    m.version = o.value(QStringLiteral("version")).toString();
    m.arch = o.value(QStringLiteral("arch")).toString();
    m.asset = o.value(QStringLiteral("asset")).toString();
    const double size = o.value(QStringLiteral("size")).toDouble(-1);
    m.size = qint64(size);
    m.sha256 = QByteArray::fromHex(o.value(QStringLiteral("sha256")).toString().toLatin1());
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    if (!Version::parse(m.version).valid || m.arch.isEmpty() || m.asset.isEmpty()
        || m.asset.contains(QLatin1Char('/')) || double(m.size) != size || m.size <= 0
        || m.size > kMaxAppImageBytes
        || !hex.match(o.value(QStringLiteral("sha256")).toString()).hasMatch()
        || m.sha256.size() != 32)
        return refuse(QStringLiteral("the update description is incomplete"));
    return m;
}

bool ensureCrypto() {
    // Same sequence as libzune's mtpz.c: whoever comes first initializes.
    if (gcry_control(GCRYCTL_INITIALIZATION_FINISHED_P))
        return true;
    if (!gcry_check_version(GCRYPT_VERSION))
        return false;
    gcry_control(GCRYCTL_INITIALIZATION_FINISHED, 0);
    return true;
}

bool verifyEd25519(const QByteArray &publicKey, const QByteArray &message,
                   const QByteArray &signature) {
    if (publicKey.size() != 32 || signature.size() != 64 || !ensureCrypto())
        return false;
    gcry_sexp_t key = nullptr, sig = nullptr, data = nullptr;
    bool ok = false;
    if (!gcry_sexp_build(&key, nullptr, "(public-key (ecc (curve Ed25519) (flags eddsa) (q %b)))",
                         int(publicKey.size()), publicKey.constData())
        && !gcry_sexp_build(&sig, nullptr, "(sig-val (eddsa (r %b) (s %b)))",
                            32, signature.constData(), 32, signature.constData() + 32)
        && !gcry_sexp_build(&data, nullptr, "(data (flags eddsa) (hash-algo sha512) (value %b))",
                            int(message.size()), message.constData()))
        ok = gcry_pk_verify(sig, data, key) == 0;
    gcry_sexp_release(key);
    gcry_sexp_release(sig);
    gcry_sexp_release(data);
    return ok;
}

QByteArray decodeSignature(const QByteArray &text) {
    const auto decoded = QByteArray::fromBase64Encoding(
        text.trimmed(), QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.size() != 64)
        return {};
    return decoded.decoded;
}

QByteArray decodeHexKey(const QString &hex) {
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-fA-F]{64}$"));
    if (!pattern.match(hex).hasMatch())
        return {};
    return QByteArray::fromHex(hex.toLatin1());
}

QString sanitizeNotes(const QString &markdown) {
    QString text = markdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    // ![alt](url) and ![alt][ref] keep only their alt text.
    static const QRegularExpression image(QStringLiteral("!\\[([^\\]]*)\\]\\s*(\\([^)]*\\)|\\[[^\\]]*\\])"));
    text.replace(image, QStringLiteral("\\1"));
    static const QRegularExpression comment(QStringLiteral("<!--.*?-->"),
                                            QRegularExpression::DotMatchesEverythingOption);
    text.remove(comment);
    static const QRegularExpression tag(QStringLiteral("</?[A-Za-z][^>]*>"));
    text.remove(tag);
    constexpr int kMax = 16000;
    if (text.size() > kMax)
        text = text.left(kMax).trimmed() + QStringLiteral("\n\n…");
    return text.trimmed();
}

bool looksLikeAppImage(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = file.read(11);
    return head.size() == 11 && head.startsWith("\x7f" "ELF")
           && head.mid(8, 3) == QByteArray("AI\x02", 3);
}

QString buildArch() {
    const QString arch = QSysInfo::buildCpuArchitecture();
    if (arch == QLatin1String("arm64"))
        return QStringLiteral("aarch64");
    return arch;
}

QStringList relaunchEnvironment(const QStringList &environment, const QString &appDir) {
    QStringList out;
    const QString mount = appDir.endsWith(QLatin1Char('/')) ? appDir.chopped(1) : appDir;
    auto inMount = [&mount](const QString &entry) {
        return !mount.isEmpty()
               && (entry == mount || entry.startsWith(mount + QLatin1Char('/')));
    };
    // Set by the AppImage runtime or by our AppRun for the old mount; the new
    // AppImage sets its own.
    static const QStringList runtime = {
        QStringLiteral("APPDIR"), QStringLiteral("APPIMAGE"), QStringLiteral("ARGV0"),
        QStringLiteral("OWD"), QStringLiteral("ZUUNED_AFTER_UPDATE"),
    };
    static const QStringList mountLists = {
        QStringLiteral("PATH"), QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("QT_PLUGIN_PATH"),
        QStringLiteral("QML_IMPORT_PATH"), QStringLiteral("QML2_IMPORT_PATH"),
    };
    for (const QString &entry : environment) {
        const int eq = entry.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString name = entry.left(eq);
        if (runtime.contains(name))
            continue;
        if (mountLists.contains(name)) {
            QStringList kept;
            for (const QString &part : entry.mid(eq + 1).split(QLatin1Char(':')))
                if (!part.isEmpty() && !inMount(part))
                    kept.append(part);
            if (kept.isEmpty())
                continue;
            out.append(name + QLatin1Char('=') + kept.join(QLatin1Char(':')));
            continue;
        }
        out.append(entry);
    }
    out.append(QStringLiteral("ZUUNED_AFTER_UPDATE=1"));
    return out;
}

} // namespace Zuuned::Update
