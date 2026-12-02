#include "UpdateService.h"

#include "UpdateLogic.h"
#include "UpdateRelaunch.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#ifndef ZUUNED_UPDATE_FEED
#define ZUUNED_UPDATE_FEED ""
#endif
#ifndef ZUUNED_UPDATE_KEY
#define ZUUNED_UPDATE_KEY ""
#endif
#ifndef ZUUNED_PROJECT_VERSION
#define ZUUNED_PROJECT_VERSION "0.0.0"
#endif

using namespace Zuuned::Update;

namespace {
// The official release signing key (Ed25519, raw public key). Its private
// half never enters a repository; see docs/AUTO_UPDATE.md.
constexpr char kOfficialKey[] = "0a925c3aa2709a0b42440952feeb01aa8dcf74c0ca7fcb90af2349a464b4befc";

constexpr qint64 kMaxReleasesBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxManifestBytes = 64 * 1024;
constexpr qint64 kMaxSignatureBytes = 4 * 1024;
constexpr qint64 kFreeSpaceMargin = 32LL * 1024 * 1024;
constexpr qint64 kRetryAfterFailureMs = 6LL * 60 * 60 * 1000;
constexpr int kInactivityTimeoutMs = 60000;

QString feedFromSetting(const QString &feed) {
    if (feed.startsWith(QLatin1String("github:"))) {
        const QString repo = feed.mid(7);
        static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"));
        if (!valid.match(repo).hasMatch())
            return {};
        return QStringLiteral("https://api.github.com/repos/%1/releases?per_page=20").arg(repo);
    }
    return feed;
}

QString megabytes(qint64 bytes) {
    return QString::number(double(bytes) / (1024.0 * 1024.0), 'f', 0) + QStringLiteral(" MB");
}

void log(const QString &line) {
    std::fprintf(stderr, "[update] %s\n", qUtf8Printable(line));
}
} // namespace

UpdateConfig UpdateConfig::fromBuild() {
    UpdateConfig config;
    config.feedUrl = feedFromSetting(QString::fromUtf8(ZUUNED_UPDATE_FEED));
    const QString key = QString::fromLatin1(ZUUNED_UPDATE_KEY);
    config.publicKey = decodeHexKey(key.isEmpty() ? QString::fromLatin1(kOfficialKey) : key);
    config.currentVersion = QString::fromLatin1(ZUUNED_PROJECT_VERSION);
    config.arch = buildArch();
    // Only trust $APPIMAGE when this very executable runs from that
    // AppImage's mount: a variable inherited by another build means nothing.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString appDir = qEnvironmentVariable("APPDIR");
    const QString self = QCoreApplication::applicationFilePath();
    if (!appImage.isEmpty() && !appDir.isEmpty()
        && QFileInfo(self).canonicalFilePath().startsWith(QFileInfo(appDir).canonicalFilePath() + QLatin1Char('/')))
        config.appImagePath = QFileInfo(appImage).canonicalFilePath();
    return config;
}

UpdateService::UpdateService(QObject *parent)
    : UpdateService(UpdateConfig::fromBuild(), parent) {}

UpdateService::UpdateService(const UpdateConfig &config, QObject *parent)
    : QObject(parent), m_config(config) {
    init();
}

UpdateService::~UpdateService() {
    abortReply();
    discardDownload();
}

void UpdateService::init() {
    m_settings = std::make_unique<QSettings>();
    m_settings->beginGroup(m_config.settingsGroup);
    const QUrl feed(m_config.feedUrl);
    m_supported = feed.isValid() && !m_config.feedUrl.isEmpty()
                  && (feed.scheme() == QLatin1String("https") || urlAllowed(m_config.feedUrl))
                  && m_config.publicKey.size() == 32 && Version::parse(m_config.currentVersion).valid
                  && !m_config.arch.isEmpty();
    if (!m_supported) {
        m_installNote = QStringLiteral("This build doesn't update itself.");
    } else if (m_config.appImagePath.isEmpty() || !looksLikeAppImage(m_config.appImagePath)) {
        m_installNote = QStringLiteral("Zuuned isn't running from its AppImage, so it can't replace itself.");
    } else {
        const QFileInfo dir(QFileInfo(m_config.appImagePath).absolutePath());
        if (!dir.isWritable())
            m_installNote = QStringLiteral("Zuuned can't write to the folder its AppImage is in (%1), so it can't replace itself.")
                                .arg(dir.absoluteFilePath());
        else
            m_canInstall = true;
    }
    if (m_canInstall) {
        // A partial download from a run that was killed (one instance runs
        // at a time, so any such file is stale). Qt usually keeps it
        // unnamed, but not on every filesystem.
        QDir dir(QFileInfo(m_config.appImagePath).absolutePath());
        for (const QString &name : dir.entryList({QStringLiteral(".zuuned-update-*")},
                                                 QDir::Files | QDir::Hidden | QDir::System))
            if (dir.remove(name))
                log(QStringLiteral("removed a partial update download left by an earlier run"));
    }

    // The first start of a version this service installed.
    const QString installed = m_settings->value(QStringLiteral("installedVersion")).toString();
    if (!installed.isEmpty() && compareVersions(m_config.currentVersion, installed) >= 0) {
        if (compareVersions(m_config.currentVersion, installed) == 0)
            m_justUpdatedTo = installed;
        m_settings->remove(QStringLiteral("installedVersion"));
    }

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { startCheck(false); });
    if (m_supported) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
        scheduleAutomaticCheck();
    }
}

QString UpdateService::consent() const {
    const QString value = m_settings->value(QStringLiteral("consent")).toString();
    return value == QLatin1String("on") || value == QLatin1String("off") ? value : QStringLiteral("ask");
}

void UpdateService::setConsent(const QString &value) {
    if (value != QLatin1String("on") && value != QLatin1String("off") && value != QLatin1String("ask"))
        return;
    if (consent() == value)
        return;
    if (value == QLatin1String("ask"))
        m_settings->remove(QStringLiteral("consent"));
    else
        m_settings->setValue(QStringLiteral("consent"), value);
    m_settings->sync();
    log(QStringLiteral("automatic checks %1").arg(value));
    emit changed();
    if (value == QLatin1String("on")) {
        // Just agreed: look soon rather than tomorrow.
        if (m_supported && m_state != QLatin1String("checking"))
            m_timer.start(3000);
    } else {
        m_timer.stop();
    }
}

bool UpdateService::autoInstall() const {
    return m_settings->value(QStringLiteral("autoInstall"), false).toBool();
}

void UpdateService::setAutoInstall(bool value) {
    if (autoInstall() == value)
        return;
    m_settings->setValue(QStringLiteral("autoInstall"), value);
    m_settings->sync();
    emit changed();
}

double UpdateService::progress() const {
    if (m_assetSize <= 0)
        return 0.0;
    return qBound(0.0, double(m_received) / double(m_assetSize), 1.0);
}

QDateTime UpdateService::lastChecked() const {
    return m_settings->value(QStringLiteral("lastChecked")).toDateTime();
}

bool UpdateService::offerPending() const {
    return m_state == QLatin1String("available") && !m_dismissed
           && m_latestVersion != m_settings->value(QStringLiteral("skippedVersion")).toString();
}

void UpdateService::scheduleAutomaticCheck() {
    m_timer.stop();
    if (!m_supported || consent() != QLatin1String("on"))
        return;
    qint64 delay = m_config.firstCheckDelayMs;
    const QDateTime last = lastChecked();
    if (last.isValid()) {
        const qint64 due = QDateTime::currentDateTimeUtc().msecsTo(last.addMSecs(m_config.checkIntervalMs));
        delay = qMax<qint64>(delay, due);
    }
    m_timer.start(int(qMin<qint64>(delay, m_config.checkIntervalMs)));
}

void UpdateService::checkNow() {
    if (!m_supported) {
        m_error = m_installNote;
        emit changed();
        return;
    }
    startCheck(true);
}

void UpdateService::startCheck(bool manual) {
    // Busy, or the next version is already installed and waits for a restart.
    if (m_state == QLatin1String("checking") || m_state == QLatin1String("downloading")
        || m_state == QLatin1String("verifying") || m_state == QLatin1String("ready"))
        return;
    if (!manual && consent() != QLatin1String("on"))
        return;
    m_timer.stop();
    m_checkManual = manual;
    m_error.clear();
    m_verified = false;
    log(QStringLiteral("checking for a version newer than %1 (%2)")
            .arg(m_config.currentVersion, manual ? QStringLiteral("asked") : QStringLiteral("daily")));
    setState(QStringLiteral("checking"));
    m_reply = get(m_config.feedUrl, "application/vnd.github+json");
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        if (received > kMaxReleasesBytes)
            fail(QStringLiteral("GitHub's release list is too large"));
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateService::onReleasesReply);
}

QNetworkReply *UpdateService::get(const QString &url, const QByteArray &accept) {
    QNetworkRequest request{QUrl(url)};
    request.setRawHeader("Accept", accept);
    // Generic client name only: nothing about the user or their library.
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Zuuned-Linux/%1 (update check)").arg(m_config.currentVersion));
    request.setTransferTimeout(kInactivityTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    return m_network->get(request);
}

bool UpdateService::urlAllowed(const QString &url) const {
    const QUrl u(url);
    if (!u.isValid() || u.host().isEmpty())
        return false;
    if (u.scheme() == QLatin1String("https"))
        return true;
    // Plain HTTP only for a loopback test feed, and only when the feed itself is one.
    const QUrl feed(m_config.feedUrl);
    auto loopback = [](const QUrl &x) {
        return x.host() == QLatin1String("127.0.0.1") || x.host() == QLatin1String("localhost")
               || x.host() == QLatin1String("::1");
    };
    return u.scheme() == QLatin1String("http") && loopback(u) && feed.scheme() == QLatin1String("http")
           && loopback(feed);
}

void UpdateService::onReleasesReply() {
    QNetworkReply *reply = m_reply;
    if (!reply || sender() != reply)
        return;
    m_reply = nullptr;
    reply->deleteLater();
    if (m_state != QLatin1String("checking"))
        return; // cancelled or failed while it ran
    if (reply->error() != QNetworkReply::NoError) {
        fail(QStringLiteral("Couldn't reach GitHub: %1").arg(reply->errorString()));
        return;
    }
    QString error;
    const auto candidate = pickRelease(reply->readAll(), m_config.currentVersion, m_config.arch, &error);
    if (!error.isEmpty()) {
        fail(error);
        return;
    }
    if (!candidate) {
        log(QStringLiteral("up to date (%1)").arg(m_config.currentVersion));
        m_settings->setValue(QStringLiteral("lastChecked"), QDateTime::currentDateTimeUtc());
        m_lastCheckManual = m_checkManual;
        setState(QStringLiteral("upToDate"));
        emit checkFinished(m_checkManual);
        scheduleAutomaticCheck();
        return;
    }
    if (!urlAllowed(candidate->manifestUrl) || !urlAllowed(candidate->signatureUrl)) {
        fail(QStringLiteral("the update's download address is not secure"));
        return;
    }
    if (candidate->version != m_latestVersion)
        m_dismissed = false; // a newer version than the one put off
    m_latestVersion = candidate->version;
    m_releaseNotes = candidate->notes;
    m_releaseUrl = candidate->htmlUrl;
    m_manifestUrl = candidate->manifestUrl;
    m_signatureUrl = candidate->signatureUrl;
    m_manifest.clear();
    m_signature.clear();
    m_assetName.clear();
    m_assetUrl.clear();
    m_assetSize = 0;
    // Remember the release's assets for the manifest checks.
    m_assetUrls.clear();
    for (auto it = candidate->assets.cbegin(); it != candidate->assets.cend(); ++it)
        m_assetUrls.insert(it.key(), {it.value().url, it.value().size});
    fetchManifest();
}

void UpdateService::fetchManifest() {
    m_reply = get(m_manifestUrl, "application/octet-stream");
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        if (received > kMaxManifestBytes)
            fail(QStringLiteral("the update description is too large"));
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateService::onManifestReply);
}

void UpdateService::onManifestReply() {
    QNetworkReply *reply = m_reply;
    if (!reply || sender() != reply)
        return;
    m_reply = nullptr;
    reply->deleteLater();
    if (m_state != QLatin1String("checking"))
        return;
    if (reply->error() != QNetworkReply::NoError) {
        fail(QStringLiteral("Couldn't download the update description: %1").arg(reply->errorString()));
        return;
    }
    m_manifest = reply->readAll();
    m_reply = get(m_signatureUrl, "application/octet-stream");
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64) {
        if (received > kMaxSignatureBytes)
            fail(QStringLiteral("the update signature is too large"));
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateService::onSignatureReply);
}

void UpdateService::onSignatureReply() {
    QNetworkReply *reply = m_reply;
    if (!reply || sender() != reply)
        return;
    m_reply = nullptr;
    reply->deleteLater();
    if (m_state != QLatin1String("checking"))
        return;
    if (reply->error() != QNetworkReply::NoError) {
        fail(QStringLiteral("Couldn't download the update signature: %1").arg(reply->errorString()));
        return;
    }
    m_signature = reply->readAll();
    evaluateManifest();
}

void UpdateService::evaluateManifest() {
    // Nothing in the description counts until the signature holds.
    const QByteArray signature = decodeSignature(m_signature);
    if (signature.isEmpty() || !verifyEd25519(m_config.publicKey, m_manifest, signature)) {
        log(QStringLiteral("refused %1: the signature does not match Zuuned's release key").arg(m_latestVersion));
        fail(QStringLiteral("Zuuned %1 is not signed with Zuuned's release key, so it wasn't offered.").arg(m_latestVersion));
        return;
    }
    QString error;
    const auto manifest = parseManifest(m_manifest, &error);
    if (!manifest) {
        fail(error);
        return;
    }
    // The signed description must describe exactly this release and file.
    const auto asset = m_assetUrls.constFind(manifest->asset);
    if (manifest->version != m_latestVersion || manifest->arch != m_config.arch
        || asset == m_assetUrls.cend() || asset->size != manifest->size || !urlAllowed(asset->url)) {
        log(QStringLiteral("refused %1: its signed description names %2 %3 %4")
                .arg(m_latestVersion, manifest->version, manifest->arch, manifest->asset));
        fail(QStringLiteral("Zuuned %1's signed description doesn't match the release, so it wasn't offered.")
                 .arg(m_latestVersion));
        return;
    }
    m_assetName = manifest->asset;
    m_assetUrl = asset->url;
    m_assetSize = manifest->size;
    m_assetSha256 = manifest->sha256;
    m_verified = true;
    m_settings->setValue(QStringLiteral("lastChecked"), QDateTime::currentDateTimeUtc());
    m_lastCheckManual = m_checkManual;
    log(QStringLiteral("Zuuned %1 is available (%2, signature verified)").arg(m_latestVersion, megabytes(m_assetSize)));
    const bool skipped = m_latestVersion == m_settings->value(QStringLiteral("skippedVersion")).toString();
    const bool automatic = m_canInstall && autoInstall() && consent() == QLatin1String("on") && !skipped;
    scheduleAutomaticCheck();
    if (automatic) {
        // Straight from checking to downloading: the offer never shows.
        log(QStringLiteral("installing automatically (chosen in Settings)"));
        emit checkFinished(m_checkManual);
        startDownload();
        return;
    }
    setState(QStringLiteral("available"));
    emit checkFinished(m_checkManual);
}

void UpdateService::install() {
    if (!m_canInstall || !m_verified)
        return;
    if (m_state != QLatin1String("available") && m_state != QLatin1String("failed"))
        return;
    startDownload();
}

void UpdateService::startDownload() {
    m_error.clear();
    const QString target = m_config.appImagePath;
    const QString dir = QFileInfo(target).absolutePath();
    const QStorageInfo storage(dir);
    if (storage.isValid() && storage.bytesAvailable() < m_assetSize + kFreeSpaceMargin) {
        fail(QStringLiteral("Not enough free space in %1: the update needs %2.").arg(dir, megabytes(m_assetSize + kFreeSpaceMargin)));
        return;
    }
    discardDownload();
    // Beside the AppImage, so the final step is one rename on one filesystem.
    m_part = std::make_unique<QTemporaryFile>(dir + QStringLiteral("/.zuuned-update-XXXXXX"));
    m_part->setAutoRemove(true);
    if (!m_part->open()) {
        const QString why = m_part->errorString();
        m_part.reset();
        fail(QStringLiteral("Couldn't write the update to %1: %2").arg(dir, why));
        return;
    }
    m_hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    m_received = 0;
    m_downloadFailed = false;
    log(QStringLiteral("downloading %1 (%2)").arg(m_assetName, megabytes(m_assetSize)));
    setState(QStringLiteral("downloading"));
    emit progressChanged();
    m_reply = get(m_assetUrl, "application/octet-stream");
    m_reply->setReadBufferSize(4 * 1024 * 1024);
    connect(m_reply, &QNetworkReply::readyRead, this, &UpdateService::onDownloadReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &UpdateService::onDownloadFinished);
}

void UpdateService::onDownloadReadyRead() {
    QNetworkReply *reply = m_reply;
    if (!reply || sender() != reply || !m_part || m_downloadFailed)
        return;
    while (reply->bytesAvailable() > 0) {
        const QByteArray chunk = reply->read(1024 * 1024);
        if (chunk.isEmpty())
            break;
        if (m_received + chunk.size() > m_assetSize) {
            m_downloadFailed = true;
            fail(QStringLiteral("The download is larger than its signed size; it was discarded."));
            return;
        }
        if (m_part->write(chunk) != chunk.size()) {
            m_downloadFailed = true;
            fail(QStringLiteral("Couldn't write the update: %1").arg(m_part->errorString()));
            return;
        }
        m_hash->addData(chunk);
        m_received += chunk.size();
    }
    emit progressChanged();
}

void UpdateService::onDownloadFinished() {
    QNetworkReply *reply = m_reply;
    if (!reply || sender() != reply)
        return;
    onDownloadReadyRead(); // anything still buffered
    m_reply = nullptr;
    reply->deleteLater();
    if (m_state != QLatin1String("downloading") || m_downloadFailed)
        return;
    if (reply->error() != QNetworkReply::NoError) {
        fail(QStringLiteral("The download stopped: %1").arg(reply->errorString()));
        return;
    }
    setState(QStringLiteral("verifying"));
    if (m_received != m_assetSize) {
        fail(QStringLiteral("The download ended early (%1 of %2 bytes); it was discarded.")
                 .arg(m_received).arg(m_assetSize));
        return;
    }
    if (m_hash->result() != m_assetSha256) {
        log(QStringLiteral("refused %1: SHA-256 differs from the signed description").arg(m_assetName));
        fail(QStringLiteral("The download doesn't match Zuuned %1's signed checksum; it was discarded.").arg(m_latestVersion));
        return;
    }
    finishInstall();
}

void UpdateService::finishInstall() {
    const QString target = m_config.appImagePath;
    const QString part = m_part->fileName();
    if (!m_part->flush() || ::fsync(m_part->handle()) != 0) {
        fail(QStringLiteral("Couldn't save the update to disk."));
        return;
    }
    m_part->close();
    if (!looksLikeAppImage(part)) {
        fail(QStringLiteral("The download is not an AppImage; it was discarded."));
        return;
    }
    // Same permissions as the AppImage it replaces, executable by its owner.
    QFile::Permissions perms = QFileInfo(target).permissions();
    perms |= QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    if (!QFile::setPermissions(part, perms)) {
        fail(QStringLiteral("Couldn't make the update executable."));
        return;
    }
    // One atomic step: the old file stays whole until the new one replaces
    // it. The running process keeps its own (already open) copy.
    if (::rename(QFile::encodeName(part).constData(), QFile::encodeName(target).constData()) != 0) {
        const int err = errno;
        fail(QStringLiteral("Couldn't replace %1: %2").arg(target, QString::fromLocal8Bit(std::strerror(err))));
        return;
    }
    m_part->setAutoRemove(false);
    m_part.reset();
    m_hash.reset();
    if (const int fd = ::open(QFile::encodeName(QFileInfo(target).absolutePath()).constData(),
                              O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
    m_settings->setValue(QStringLiteral("installedVersion"), m_latestVersion);
    m_settings->sync();
    log(QStringLiteral("installed Zuuned %1 at %2; it runs after a restart").arg(m_latestVersion, target));
    setState(QStringLiteral("ready"));
}

void UpdateService::cancel() {
    if (m_state != QLatin1String("checking") && m_state != QLatin1String("downloading")
        && m_state != QLatin1String("verifying"))
        return;
    const bool downloading = m_state != QLatin1String("checking");
    abortReply();
    discardDownload();
    log(downloading ? QStringLiteral("download cancelled") : QStringLiteral("check cancelled"));
    if (downloading && m_verified)
        setState(QStringLiteral("available"));
    else
        setState(QStringLiteral("idle"));
    scheduleAutomaticCheck();
}

void UpdateService::dismissOffer() {
    if (m_dismissed)
        return;
    m_dismissed = true;
    emit changed();
}

void UpdateService::skipVersion() {
    if (m_latestVersion.isEmpty())
        return;
    m_settings->setValue(QStringLiteral("skippedVersion"), m_latestVersion);
    m_settings->sync();
    log(QStringLiteral("skipping %1").arg(m_latestVersion));
    emit changed();
}

bool UpdateService::requestRestart() {
    if (!restartPending())
        return false;
    setRelaunchTarget(m_config.appImagePath);
    log(QStringLiteral("restart requested"));
    return true;
}

void UpdateService::cancelRestart() {
    if (relaunchTarget().isEmpty())
        return;
    setRelaunchTarget(QString());
    log(QStringLiteral("restart called off"));
}

void UpdateService::acknowledgeJustUpdated() {
    if (m_justUpdatedTo.isEmpty())
        return;
    m_justUpdatedTo.clear();
    emit changed();
}

void UpdateService::fail(const QString &message) {
    abortReply();
    discardDownload();
    m_error = message;
    log(QStringLiteral("failed: %1").arg(message));
    const bool wasChecking = m_state == QLatin1String("checking");
    m_lastCheckManual = m_checkManual;
    setState(QStringLiteral("failed"));
    if (wasChecking) {
        emit checkFinished(m_checkManual);
        if (m_supported && consent() == QLatin1String("on"))
            m_timer.start(int(qMin(kRetryAfterFailureMs, m_config.checkIntervalMs)));
    }
}

void UpdateService::setState(const QString &state) {
    if (m_state == state) {
        emit changed();
        return;
    }
    m_state = state;
    emit changed();
}

void UpdateService::abortReply() {
    if (QNetworkReply *reply = m_reply) {
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void UpdateService::discardDownload() {
    m_part.reset(); // autoRemove deletes the partial file
    m_hash.reset();
}
