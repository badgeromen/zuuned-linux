#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QSettings;
class QTemporaryFile;

// Where updates come from and what they must be signed with. Official
// release builds compile the feed and key in (CMake ZUUNED_UPDATE_FEED and
// ZUUNED_UPDATE_KEY); a build without a feed never checks. Tests construct
// the service with their own loopback feed and throwaway key.
struct UpdateConfig {
    QString feedUrl;           // GitHub releases API URL; empty = this build does not update
    QByteArray publicKey;      // raw 32-byte Ed25519 key the manifest must be signed with
    QString currentVersion;    // "0.3.0"
    QString arch;              // "x86_64" or "aarch64"
    QString appImagePath;      // the running AppImage file ($APPIMAGE), empty when not one
    QString settingsGroup = QStringLiteral("updates");
    int firstCheckDelayMs = 20000;
    qint64 checkIntervalMs = 24LL * 60 * 60 * 1000;

    static UpdateConfig fromBuild(); // the compiled-in feed/key, this process's AppImage
};

// Checks GitHub for a newer signed Zuuned release, and with the user's
// agreement downloads it, verifies it and replaces the running AppImage
// file; the new version runs after a restart. Nothing is checked until the
// user agrees (consent "on"), except a check they start themselves; nothing
// is installed unless they say Install or chose automatic installs.
class UpdateService : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // This build has an update feed and key (official release builds only).
    Q_PROPERTY(bool supported READ supported CONSTANT)
    // It can also replace itself: running as an AppImage in a folder it may
    // write. When false, an update found is offered as a download link.
    Q_PROPERTY(bool canInstall READ canInstall CONSTANT)
    // Why it cannot install itself (empty when it can), user-facing.
    Q_PROPERTY(QString installNote READ installNote CONSTANT)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    // "ask" (never answered), "on" (check once a day), "off".
    Q_PROPERTY(QString consent READ consent WRITE setConsent NOTIFY changed)
    // Download and install found updates without asking (only with consent "on").
    Q_PROPERTY(bool autoInstall READ autoInstall WRITE setAutoInstall NOTIFY changed)
    // "idle" | "checking" | "upToDate" | "available" | "downloading" |
    // "verifying" | "ready" | "failed"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY changed)   // Markdown, bounded
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)       // the release's web page
    Q_PROPERTY(double downloadSize READ downloadSize NOTIFY changed)    // bytes
    Q_PROPERTY(double downloadedBytes READ downloadedBytes NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)   // 0..1
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QDateTime lastChecked READ lastChecked NOTIFY changed)
    // A found update the user has not answered yet (not skipped, not put off
    // this session, not being installed automatically): show the offer.
    Q_PROPERTY(bool offerPending READ offerPending NOTIFY changed)
    // The new version is on disk; it runs after a restart.
    Q_PROPERTY(bool restartPending READ restartPending NOTIFY changed)
    // Set once after the first start of a version this service installed.
    Q_PROPERTY(QString justUpdatedTo READ justUpdatedTo NOTIFY changed)
    // The check that ended last was started by the user (for "up to date" feedback).
    Q_PROPERTY(bool lastCheckManual READ lastCheckManual NOTIFY changed)

public:
    explicit UpdateService(QObject *parent = nullptr);
    UpdateService(const UpdateConfig &config, QObject *parent = nullptr);
    ~UpdateService() override;

    bool supported() const { return m_supported; }
    bool canInstall() const { return m_canInstall; }
    QString installNote() const { return m_installNote; }
    QString currentVersion() const { return m_config.currentVersion; }
    QString consent() const;
    void setConsent(const QString &value);
    bool autoInstall() const;
    void setAutoInstall(bool value);
    QString state() const { return m_state; }
    QString latestVersion() const { return m_latestVersion; }
    QString releaseNotes() const { return m_releaseNotes; }
    QString releaseUrl() const { return m_releaseUrl; }
    double downloadSize() const { return double(m_assetSize); }
    double downloadedBytes() const { return double(m_received); }
    double progress() const;
    QString error() const { return m_error; }
    QDateTime lastChecked() const;
    bool offerPending() const;
    bool restartPending() const { return m_state == QLatin1String("ready"); }
    QString justUpdatedTo() const { return m_justUpdatedTo; }
    bool lastCheckManual() const { return m_lastCheckManual; }

    // Check now, whatever the consent (the user asked). No-op while busy.
    Q_INVOKABLE void checkNow();
    // Download, verify and install the found update. No-op unless "available"
    // (or "failed" after a found update) and canInstall.
    Q_INVOKABLE void install();
    // Stop a check or download; the running AppImage is never touched.
    Q_INVOKABLE void cancel();
    // "Later": hide the offer until the next start or a newer version.
    Q_INVOKABLE void dismissOffer();
    // "Skip this version": never offer this version again (a newer one is offered).
    Q_INVOKABLE void skipVersion();
    // Start the installed version when this process exits. QML closes the
    // window itself afterwards (through the normal close guard). Returns
    // false unless restartPending.
    Q_INVOKABLE bool requestRestart();
    Q_INVOKABLE void cancelRestart();
    Q_INVOKABLE void acknowledgeJustUpdated();

signals:
    void changed();
    void progressChanged();
    // A check ended (state is upToDate, available or failed).
    void checkFinished(bool manual);

private:
    void init();
    void scheduleAutomaticCheck();
    void startCheck(bool manual);
    void onReleasesReply();
    void fetchManifest();
    void onManifestReply();
    void onSignatureReply();
    void evaluateManifest();
    void startDownload();
    void onDownloadReadyRead();
    void onDownloadFinished();
    void finishInstall();
    void fail(const QString &message);
    void setState(const QString &state);
    void abortReply();
    void discardDownload();
    QNetworkReply *get(const QString &url, const QByteArray &accept);
    bool urlAllowed(const QString &url) const;

    UpdateConfig m_config;
    std::unique_ptr<QSettings> m_settings;
    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    QTimer m_timer;
    bool m_supported = false;
    bool m_canInstall = false;
    QString m_installNote;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    bool m_lastCheckManual = false;
    bool m_checkManual = false;
    bool m_dismissed = false;
    QString m_justUpdatedTo;

    // The release being offered.
    QString m_latestVersion;
    QString m_releaseNotes;
    QString m_releaseUrl;
    QString m_manifestUrl;
    QString m_signatureUrl;
    QString m_assetName;
    QString m_assetUrl;
    qint64 m_assetSize = 0;
    QByteArray m_manifest;
    QByteArray m_signature;
    QByteArray m_assetSha256; // raw 32 bytes, from the verified manifest
    bool m_verified = false;
    struct AssetRef {
        QString url;
        qint64 size = 0;
    };
    QHash<QString, AssetRef> m_assetUrls; // the release's assets by name

    // The download in progress.
    std::unique_ptr<QTemporaryFile> m_part;
    std::unique_ptr<QCryptographicHash> m_hash;
    qint64 m_received = 0;
    bool m_downloadFailed = false;
};
