#include "HdArtistArtDiscovery.h"
#include "HdArtistArtStore.h"
#include "library/MusicIdentityClient.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

namespace {
QString artistKey(const QString &name) { return name.trimmed().toCaseFolded(); }
QString digest(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
QVariantMap prepare(const QString &root, const QString &key, const QString &artist,
                    const QVariantMap &context, const HdArtistArtDiscovery::Resolve &resolve,
                    const HdArtistArtDiscovery::Download &download,
                    const std::shared_ptr<std::atomic_bool> &cancelled, bool retryFailure) {
    const auto stopped = [&] { return cancelled->load(); };
    if (stopped()) return {{"status", "cancelled"}};
    // Read and verify the complete immutable cached set before any network IO.
    QVariantMap previous;
    QFile index(root + "/indexes/" + digest(artistKey(artist).toUtf8()) + ".json");
    if (index.open(QIODevice::ReadOnly) && index.size() <= 256 * 1024) {
        const auto saved = QJsonDocument::fromJson(index.readAll()).toVariant().toMap();
        auto manifest = saved.value("manifest").toMap();
        QString error;
        if (!manifest.isEmpty() && !HdArtistArtStore::readSnapshot(manifest, &error).isEmpty()) {
            previous = manifest;
            const auto fallbackSource = manifest.value("fallbackSource").toString();
            // The album cover is not part of the key, so a set from it is
            // redone when the caller names a different cover.
            const auto cover = context.value("_albumCoverRevision").toString();
            const bool staleCover = fallbackSource == "albumCover" && !cover.isEmpty()
                && manifest.value("albumCoverRevision").toString() != cover;
            if (saved.value("key").toString() == key && !staleCover
                && !(retryFailure && (fallbackSource == "libraryArtistImage" || fallbackSource == "albumCover")))
                return {{"status", "ready"}, {"manifest", manifest}};
        }
    }
    if (stopped()) return {{"status", "cancelled"}};
    auto result = resolve(artist, context);
    if (stopped()) return {{"status", "cancelled"}};
    QTemporaryDir sources(root + "/download-XXXXXX");
    if (!sources.isValid()) return {{"status", "providerUnavailable"}};
    QHash<QString, QString> paths;
    QHash<QString, QString> hashes;
    qint64 total = 0;
    int attempts = 0;
    auto storeImage = [&](const QByteArray &bytes) -> QString {
        if (stopped() || bytes.isEmpty() || bytes.size() > 16 * 1024 * 1024
            || total + bytes.size() > 32 * 1024 * 1024) return {};
        QBuffer input; input.setData(bytes); input.open(QIODevice::ReadOnly);
        QImageReader reader(&input);
        const auto size = reader.size();
        if (!size.isValid() || qint64(size.width()) * size.height() > 16000000
            || size.width() > 16384 || size.height() > 16384 || reader.read().isNull()) return {};
        total += bytes.size();
        const auto hash = digest(bytes);
        if (hashes.contains(hash)) return hashes.value(hash);
        QFile file(sources.path() + '/' + hash);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return {};
        file.close(); hashes[hash] = file.fileName();
        return file.fileName();
    };
    auto fetch = [&](const QString &source) -> QString {
        if (stopped()) return {};
        if (paths.contains(source)) return paths.value(source);
        const QUrl url(source);
        if (url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()
            || attempts++ >= 12) return {};
        paths.insert(source, {});
        paths[source] = storeImage(download(url));
        return paths[source];
    };
    // A local image the caller admitted: its bytes, or empty if it is not the
    // file the caller saw. expected is "<size>:<mtime ms>" or "sha256:<hex>".
    auto readPinned = [&](const QString &path, const QString &expected) -> QByteArray {
        if (!QDir::isAbsolutePath(path) || expected.isEmpty()) return {};
        // Bound IO and pin the opened regular file, refusing symlinks and FIFOs.
        // Validate nanosecond mtime/ctime and inode both before and after reading;
        // the coarse UI token is only an admission check, not the integrity guard.
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) return {};
        QFile file;
        if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(fd); return {};
        }
        struct stat before{}, after{}, current{};
        if (::fstat(fd, &before) != 0 || !S_ISREG(before.st_mode)
            || before.st_size < 1 || before.st_size > 16 * 1024 * 1024) return {};
        const bool byContent = expected.startsWith(QLatin1String("sha256:"));
        const auto revision = QString::number(before.st_size) + ':'
            + QString::number(qint64(before.st_mtim.tv_sec) * 1000 + before.st_mtim.tv_nsec / 1000000);
        if (!byContent && revision != expected) return {};
        const auto bytes = file.read(16 * 1024 * 1024 + 1);
        auto sameFile = [](const struct stat &a, const struct stat &b) {
            return S_ISREG(b.st_mode) && a.st_dev == b.st_dev && a.st_ino == b.st_ino
                && a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec
                && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_ctim.tv_sec == b.st_ctim.tv_sec
                && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
        };
        if (bytes.size() != before.st_size || ::fstat(fd, &after) != 0
            || ::lstat(QFile::encodeName(path).constData(), &current) != 0
            || !sameFile(before, after) || !sameFile(before, current) || stopped()) return {};
        if (byContent && "sha256:" + digest(bytes) != expected) return {};
        return bytes;
    };
    // No provider pictures: the user's library portrait, else (user decision,
    // October 27) the cover of the artist's first album, but only for an
    // artist the providers do not know or have no pictures for. An outage
    // waits for the provider instead: a known artist keeps its own pictures.
    auto fallback = [&](const QString &upstreamStatus) -> QVariantMap {
        if (stopped()) return {{"status", "cancelled"}};
        const QVariantMap unavailable{{"status", upstreamStatus}};
        const bool portrait = context.contains("_localArtistPortrait");
        if (!portrait && (upstreamStatus == "providerUnavailable" || !context.contains("_albumCover")))
            return unavailable;
        const auto bytes = portrait
            ? readPinned(context.value("_localArtistPortrait").toString(), context.value("_localArtistPortraitRevision").toString())
            : readPinned(context.value("_albumCover").toString(), context.value("_albumCoverRevision").toString());
        if (bytes.isEmpty() || stopped()) return unavailable;
        const auto source = storeImage(bytes);
        if (source.isEmpty() || stopped()) return unavailable;
        // The previous set's catalog and slot IDs carry over: the HD may
        // already know them, whichever provider or portrait fills them now.
        const auto resolvedIdentity = result.value("identity").toMap();
        QString error;
        auto manifest = HdArtistArtStore::prepare(root + "/sets",
            {{"background", source}, {"expectedRevision", previous.value("revision")}}, previous, &error);
        if (manifest.isEmpty() || stopped()) return unavailable;
        manifest["automatic"] = true;
        manifest["discoveryStatus"] = upstreamStatus;
        // An existing portrait or cover proves neither a provider match nor a biography.
        if (!resolvedIdentity.isEmpty()) manifest["providerIdentity"] = resolvedIdentity;
        if (portrait) {
            manifest["fallbackSource"] = "libraryArtistImage";
            manifest["provenance"] = QVariantList{QVariantMap{{"source", "libraryArtistImage"}, {"sourceHash", digest(bytes)}}};
        } else {
            manifest["fallbackSource"] = "albumCover";
            manifest["albumCoverRevision"] = context.value("_albumCoverRevision");
            manifest["albumCoverAlbum"] = context.value("_albumCoverAlbum");
            manifest["albumCoverFrom"] = context.value("_albumCoverFrom");
            manifest["provenance"] = QVariantList{QVariantMap{{"source", "albumCover"},
                {"album", context.value("_albumCoverAlbum")}, {"from", context.value("_albumCoverFrom")},
                {"sourceHash", digest(bytes)}}};
        }
        manifest["discoveredAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        return {{"status", "ready"}, {"manifest", manifest}};
    };
    if (result.value("status").toString() != "ready")
        return fallback(result.value("status").toString());
    QString background, thumbnail;
    for (const auto &url : result.value("backgroundUrls").toStringList()) {
        background = fetch(url); if (!background.isEmpty()) break;
    }
    if (background.isEmpty()) return fallback("providerUnavailable");
    for (const auto &url : result.value("thumbnailUrls").toStringList()) {
        thumbnail = fetch(url); if (!thumbnail.isEmpty()) break;
    }
    QVariantList gallery;
    QSet<QString> galleryPaths;
    for (const auto &url : result.value("galleryUrls").toStringList()) {
        const auto path = fetch(url);
        if (!path.isEmpty() && !galleryPaths.contains(path)) { gallery.append(path); galleryPaths.insert(path); }
        if (gallery.size() == 6) break;
    }
    if (stopped()) return {{"status", "cancelled"}};
    QString error;
    auto manifest = HdArtistArtStore::prepare(root + "/sets",
        {{"background", background}, {"thumbnail", thumbnail}, {"gallery", gallery},
         {"expectedRevision", previous.value("revision")}}, previous, &error);
    if (manifest.isEmpty()) return {{"status", "providerUnavailable"}};
    manifest["automatic"] = true;
    manifest["providerIdentity"] = result.value("identity");
    manifest["provenance"] = result.value("provenance");
    manifest["discoveredAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    return {{"status", "ready"}, {"manifest", manifest}};
}
}

HdArtistArtDiscovery::HdArtistArtDiscovery(QString root, QObject *parent)
    : HdArtistArtDiscovery(std::move(root), [](const auto &name, const auto &context) {
        return MusicIdentityClient().hdArtistArtwork(name, context);
    }, [](const auto &url) { return ArtworkHttp::getBody(url, false); }, parent) {}

HdArtistArtDiscovery::HdArtistArtDiscovery(QString root, Resolve resolve, Download download, QObject *parent)
    : QObject(parent), m_root(std::move(root)), m_resolve(std::move(resolve)), m_download(std::move(download)) {
    QDir().mkpath(m_root + "/indexes");
    if (auto *app = QCoreApplication::instance())
        connect(app, &QCoreApplication::aboutToQuit, this, &HdArtistArtDiscovery::stop);
}
HdArtistArtDiscovery::~HdArtistArtDiscovery() { stop(); }
void HdArtistArtDiscovery::stop() {
    m_stopping = true;
    for (const auto &cancelled : std::as_const(m_cancelled)) cancelled->store(true);
    m_queue.clear(); m_pending.clear();
}
QString HdArtistArtDiscovery::fingerprint(const QString &artist, const QVariantMap &context) {
    QVariantMap input{{"artist", artistKey(artist)}, {"algorithmVersion", 2}};
    // Artwork output/status never changes identity. A manual match revision does.
    // The album cover (_albumCover*) stays out: it only matters when the
    // providers and the portrait have nothing, and keeping it out leaves every
    // other artist's set (and the HD's receipt for it) as it is.
    for (const auto *field : {"provider", "providerId", "mbid", "artistMbid", "_libraryAlbums", "_artworkChoiceRevision",
                              "_localArtistPortrait", "_localArtistPortraitRevision"})
        if (context.contains(field)) input[field] = context.value(field);
    return digest(QJsonDocument::fromVariant(input).toJson(QJsonDocument::Compact));
}
QVariantMap HdArtistArtDiscovery::cached(const QString &artist) const { return m_ready.value(artistKey(artist)); }
QVariantMap HdArtistArtDiscovery::lastSaved(const QString &artist) const {
    const auto name = artistKey(artist);
    if (m_ready.contains(name)) return m_ready.value(name);
    QFile index(m_root + "/indexes/" + digest(name.toUtf8()) + ".json");
    if (!index.open(QIODevice::ReadOnly) || index.size() > 256 * 1024) return {};
    return QJsonDocument::fromJson(index.readAll()).toVariant().toMap().value("manifest").toMap();
}
QString HdArtistArtDiscovery::status(const QString &artist) const {
    const auto name = artistKey(artist);
    if (m_ready.contains(name)) return QStringLiteral("ready");
    if (m_pending.contains(name)) return QStringLiteral("discovering");
    return m_failureStatus.value(name, QStringLiteral("idle"));
}
void HdArtistArtDiscovery::invalidate(const QString &artist) {
    const auto name = artistKey(artist);
    if (const auto cancelled = m_cancelled.take(name)) cancelled->store(true);
    ++m_generation[name]; m_pending.remove(name); m_ready.remove(name); m_retryAfter.remove(name); m_failureStatus.remove(name);
    m_failureCover.remove(name);
}
void HdArtistArtDiscovery::setPaused(bool paused) {
    m_paused = paused;
    if (!paused) pump();
}
void HdArtistArtDiscovery::request(const QString &artist, const QVariantMap &context, bool prioritize,
                                   bool retryFailure) {
    const auto name = artistKey(artist);
    if (name.isEmpty() || m_stopping) return;
    const auto key = fingerprint(artist, context);
    if (m_keys.value(name) != key) { invalidate(artist); m_keys[name] = key; }
    // Explicit Find pictures retries a completed failure. Valid cached sets
    // and in-flight work stay intact; automatic lookups retain their cooldown.
    const auto currentStatus = status(artist);
    const auto readySource = m_ready.value(name).value("fallbackSource").toString();
    if (retryFailure && (currentStatus == "needsMatch" || currentStatus == "noArtwork"
                        || currentStatus == "providerUnavailable"
                        || readySource == "libraryArtistImage" || readySource == "albumCover"))
        invalidate(artist);
    // The album cover is outside the key: a set made from another cover, or a
    // failure from before the cover was known, is looked at again.
    const auto cover = context.value("_albumCoverRevision").toString();
    if (!cover.isEmpty() && readySource == "albumCover"
        && m_ready.value(name).value("albumCoverRevision").toString() != cover)
        invalidate(artist);
    if (!cover.isEmpty() && m_failureStatus.contains(name) && m_failureCover.value(name) != cover)
        m_retryAfter.remove(name);
    if (m_ready.contains(name)) { emit finished(artist, m_ready.value(name), "ready"); return; }
    if (m_pending.contains(name)) {
        if (prioritize) {
            for (qsizetype i = 0; i < m_queue.size(); ++i) {
                if (artistKey(m_queue.at(i).artist) == name && m_queue.at(i).generation == m_generation.value(name)) {
                    m_queue.prepend(m_queue.takeAt(i)); break;
                }
            }
        }
        return;
    }
    if (m_retryAfter.value(name) > QDateTime::currentMSecsSinceEpoch()) {
        emit finished(artist, {}, m_failureStatus.value(name, "providerUnavailable")); return;
    }
    m_pending[name] = m_generation.value(name);
    const auto cancelled = std::make_shared<std::atomic_bool>(false);
    m_cancelled[name] = cancelled;
    const Request request{artist.trimmed(), key, context, m_generation.value(name), cancelled, retryFailure};
    if (prioritize) m_queue.prepend(request); else m_queue.enqueue(request);
    pump();
}
void HdArtistArtDiscovery::pump() {
    if (m_busy || m_paused || m_stopping) return;
    while (!m_queue.isEmpty()) {
        const auto request = m_queue.dequeue();
        const auto name = artistKey(request.artist);
        if (m_generation.value(name) != request.generation) continue;
        m_busy = true;
        auto *watcher = new QFutureWatcher<QVariantMap>(this);
        connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, request, name] {
            const auto result = watcher->result(); watcher->deleteLater(); m_busy = false;
            if (!m_stopping && !request.cancelled->load() && m_generation.value(name) == request.generation) {
                if (m_paused) { m_queue.prepend(request); pump(); return; }
                m_pending.remove(name);
                auto manifest = result.value("manifest").toMap();
                auto status = result.value("status").toString();
                if (!manifest.isEmpty()) {
                    QSaveFile index(m_root + "/indexes/" + digest(name.toUtf8()) + ".json");
                    const auto bytes = QJsonDocument::fromVariant(QVariantMap{{"key", request.key}, {"manifest", manifest}}).toJson();
                    if (index.open(QIODevice::WriteOnly) && index.write(bytes) == bytes.size() && index.commit())
                        m_ready[name] = manifest;
                    else { manifest.clear(); status = "providerUnavailable"; }
                }
                if (manifest.isEmpty()) {
                    m_retryAfter[name] = QDateTime::currentMSecsSinceEpoch() + 5 * 60 * 1000;
                    m_failureStatus[name] = status;
                    m_failureCover[name] = request.context.value("_albumCoverRevision").toString();
                }
                emit finished(request.artist, manifest, status);
            }
            pump();
        });
        watcher->setFuture(QtConcurrent::run(prepare, m_root, request.key, request.artist, request.context, m_resolve, m_download, request.cancelled, request.retryFailure));
        return;
    }
}
