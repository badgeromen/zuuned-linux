#pragma once
#include <QObject>
#include <QHash>
#include <QQueue>
#include <QVariantMap>
#include <QUrl>
#include <functional>
#include <atomic>
#include <memory>

// UI-thread coordinator, serialized worker IO. Owns automatic sets only;
// manual customization and USB remain the caller's responsibility.
class HdArtistArtDiscovery : public QObject {
    Q_OBJECT
public:
    using Resolve = std::function<QVariantMap(const QString &, const QVariantMap &)>;
    using Download = std::function<QByteArray(const QUrl &)>;
    explicit HdArtistArtDiscovery(QString root, QObject *parent = nullptr);
    HdArtistArtDiscovery(QString root, Resolve resolve, Download download, QObject *parent = nullptr);
    ~HdArtistArtDiscovery() override;
    void stop();
    void request(const QString &artist, const QVariantMap &identity, bool prioritize = true,
                 bool retryFailure = false);
    void invalidate(const QString &artist);
    void setPaused(bool paused);
    QVariantMap cached(const QString &artist) const;
    // The last automatic set saved for the artist (in memory, else on disk),
    // whatever its fingerprint: the identity a manual edit carries over.
    QVariantMap lastSaved(const QString &artist) const;
    QString status(const QString &artist) const;
    static QString fingerprint(const QString &artist, const QVariantMap &context);
signals:
    void finished(const QString &artist, const QVariantMap &manifest, const QString &status);
private:
    struct Request {
        QString artist, key; QVariantMap context; quint64 generation;
        std::shared_ptr<std::atomic_bool> cancelled;
        bool retryFailure = false;
    };
    void pump();
    QString m_root;
    Resolve m_resolve;
    Download m_download;
    QQueue<Request> m_queue;
    QHash<QString, quint64> m_generation;
    QHash<QString, std::shared_ptr<std::atomic_bool>> m_cancelled;
    QHash<QString, QString> m_keys;
    QHash<QString, QVariantMap> m_ready;
    QHash<QString, qint64> m_retryAfter;
    QHash<QString, QString> m_failureStatus;
    QHash<QString, QString> m_failureCover;   // album cover a failure was decided with
    QHash<QString, quint64> m_pending;
    bool m_busy = false, m_paused = false, m_stopping = false;
};
