#include "SyncEngine.h"
#include "AlbumRepairJournal.h"
#include "RecoveryIdentity.h"
#include "SleepInhibitor.h"

#include "../DeviceService.h"
#include "../LibraryService.h"
#include "../library/VideoBrowserModel.h"
#include "../library/VideoNaming.h"
#include "../library/VideoIdentity.h"
#include "../library/AudioHeader.h"
#include "../artwork/HdArtworkRecords.h"
#include "../DeviceWorker.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QFile>
#include <QCryptographicHash>
#include <QTemporaryFile>
#include <QFileInfo>
#include <QMetaMethod>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <unistd.h>

extern "C" {
#include "libav_transcode.h"
#include "id3_rewrite.h"
}

// ════════════════════════════════════════════════════════════════════
//  Pure logic (unit-testable, no Qt object state)
// ════════════════════════════════════════════════════════════════════

// Port of SyncManager.normalizeDiscFolder: two-step disc-marker
// normalization so multi-disc albums share one bucket key.
QString SyncEngine::normalizeDiscFolder(const QString &folder) {
    const QString name = QFileInfo(folder).fileName();

    // Pattern A: the folder IS a disc marker ("CD 1", "Disc 2", …)
    static const QRegularExpression discOnly(
        QStringLiteral("^(?:cd|disc|disk|d)\\s*\\d+$"),
        QRegularExpression::CaseInsensitiveOption);
    if (discOnly.match(name).hasMatch())
        return QFileInfo(folder).path();   // grandparent-of-file

    // Pattern B: trailing disc suffix ("Halo 3 (Disc 1)" → "Halo 3")
    static const QRegularExpression trailing(
        QStringLiteral("\\s*[\\(\\[]*(?:cd|disc|disk|d)\\s*\\d+[\\)\\]]*\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    QString stripped = name;
    stripped.remove(trailing);
    stripped = stripped.trimmed();
    if (stripped != name && !stripped.isEmpty())
        return QFileInfo(folder).path() + QLatin1Char('/') + stripped;

    return folder;
}

QVector<QVariantMap> SyncEngine::canonicalizeAlbumArtists(QVector<QVariantMap> entries) {
    // [sync-canon] entry snapshot — raw inputs before bucketing.
    for (const QVariantMap &e : std::as_const(entries)) {
        if (e.value(QStringLiteral("type"), QStringLiteral("track")).toString()
                != QLatin1String("track"))
            continue;
        const QString folder = QFileInfo(e.value(QStringLiteral("filepath"))
                                             .toString()).path();
        fprintf(stderr,
                "[sync-canon] entry title='%s' artist='%s' albumartist='%s' "
                "album='%s' folder='%s'\n",
                qPrintable(e.value(QStringLiteral("title")).toString()),
                qPrintable(e.value(QStringLiteral("artist")).toString()),
                qPrintable(e.value(QStringLiteral("albumartist")).toString()),
                qPrintable(e.value(QStringLiteral("album")).toString()),
                qPrintable(folder));
    }

    // Bucket by (album lowercased+trimmed, disc-normalized parent folder).
    QMap<QString, QVector<int>> buckets;   // "album\nfolder" → indices
    QMap<QString, QString> bucketFolder;   // for the trace line
    for (int idx = 0; idx < entries.size(); idx++) {
        const QVariantMap &e = entries[idx];
        if (e.value(QStringLiteral("type"), QStringLiteral("track")).toString()
                != QLatin1String("track"))
            continue;
        const QString album =
            e.value(QStringLiteral("album")).toString().trimmed().toLower();
        if (album.isEmpty())
            continue;
        const QString rawFolder =
            QFileInfo(e.value(QStringLiteral("filepath")).toString()).path();
        const QString folder = normalizeDiscFolder(rawFolder);
        const QString key = album + QLatin1Char('\n') + folder;
        buckets[key].append(idx);
        bucketFolder[key] = folder;
    }

    for (auto it = buckets.cbegin(); it != buckets.cend(); ++it) {
        const QVector<int> &idxs = it.value();
        if (idxs.size() <= 1)
            continue;   // singles don't need canonicalizing

        // Tally non-empty albumartist (falling back to artist).
        QMap<QString, int> counts;
        for (int i : idxs) {
            const QVariantMap &e = entries[i];
            QString candidate = e.value(QStringLiteral("albumartist")).toString();
            if (candidate.isEmpty())
                candidate = e.value(QStringLiteral("artist")).toString();
            candidate = candidate.trimmed();
            if (!candidate.isEmpty())
                counts[candidate]++;
        }

        QString canonical;
        QString strategy;
        if (counts.isEmpty()) {
            canonical = QStringLiteral("Unknown Artist");
            strategy = QStringLiteral("all-empty");
        } else {
            // Sort by count desc (mac's sorted { $0.value > $1.value }).
            QVector<QPair<QString, int>> sorted;
            for (auto c = counts.cbegin(); c != counts.cend(); ++c)
                sorted.append({c.key(), c.value()});
            std::sort(sorted.begin(), sorted.end(),
                      [](const auto &a, const auto &b) { return a.second > b.second; });
            const int topVotes = sorted[0].second;
            QVector<QString> tiedAtTop;
            for (const auto &p : sorted)
                if (p.second == topVotes)
                    tiedAtTop.append(p.first);

            if (tiedAtTop.size() == 1) {
                canonical = sorted[0].first;
                strategy = QStringLiteral("unique-mode");
            } else if (counts.size() >= 3) {
                canonical = QStringLiteral("Various Artists");
                strategy = QStringLiteral("3+-distinct-various");
            } else {
                // Tie → shortest (strips "feat. X" in practice); equal
                // lengths break lexicographically for determinism.
                canonical = *std::min_element(
                    tiedAtTop.cbegin(), tiedAtTop.cend(),
                    [](const QString &a, const QString &b) {
                        if (a.size() != b.size()) return a.size() < b.size();
                        return a < b;
                    });
                strategy = QStringLiteral("tie-shortest");
            }
        }

        const QString originalAlbum =
            entries[idxs.first()].value(QStringLiteral("album")).toString();
        fprintf(stderr, "[sync-canon] bucket '%s' @ '%s' : %d tracks\n",
                qPrintable(originalAlbum), qPrintable(bucketFolder[it.key()]),
                int(idxs.size()));
        QStringList votes;
        {
            QVector<QPair<QString, int>> sorted;
            for (auto c = counts.cbegin(); c != counts.cend(); ++c)
                sorted.append({c.key(), c.value()});
            std::sort(sorted.begin(), sorted.end(),
                      [](const auto &a, const auto &b) { return a.second > b.second; });
            for (const auto &p : sorted)
                votes << QStringLiteral("'%1'×%2").arg(p.first).arg(p.second);
        }
        fprintf(stderr, "[sync-canon]   votes: %s\n",
                votes.isEmpty() ? "(none)" : qPrintable(votes.join(QStringLiteral(", "))));
        fprintf(stderr, "[sync-canon]   → canonical '%s' (strategy: %s)\n",
                qPrintable(canonical), qPrintable(strategy));

        for (int i : idxs) {
            entries[i][QStringLiteral("albumartist")] = canonical;
            entries[i][QStringLiteral("artist")] = canonical;
        }
        fprintf(stderr,
                "[sync-canon]   applied to %d entries (albumartist + artist overwritten)\n",
                int(idxs.size()));
        fprintf(stderr,
                "[sync] canonicalized album '%s' (folder=%s) → '%s' (%d tracks, %d distinct sources)\n",
                qPrintable(originalAlbum), qPrintable(bucketFolder[it.key()]),
                qPrintable(canonical), int(idxs.size()), int(counts.size()));
    }

    return entries;
}

QString SyncEngine::videoDisplayTitle(const QString &title, const QString &series,
                                      int season, int episode) {
    return VideoIdentity::displayTitle(title, series, season, episode);
}

QString SyncEngine::videoWireName(const QString &displayName, const QString &series,
                                  int season, int episode, int profile) {
    QString raw;
    if (!series.isEmpty() && episode > 0) {
        raw = QStringLiteral("%1 - S%2E%3")
                  .arg(series)
                  .arg(season, 2, 10, QLatin1Char('0'))
                  .arg(episode, 2, 10, QLatin1Char('0'));
        // Skip a redundant title: untitled episodes carry "SxxEyy" as
        // their display fallback — "Series - S04E12 - S04E12" is noise.
        static const QRegularExpression epLabel(
            QStringLiteral("^S\\d{1,2}E\\d{1,3}$"),
            QRegularExpression::CaseInsensitiveOption);
        if (!displayName.isEmpty() && !epLabel.match(displayName).hasMatch())
            raw += QStringLiteral(" - ") + displayName;
    } else {
        raw = displayName;
    }
    // FAT32-illegal characters (mac sanitize rules)
    raw.replace(QLatin1Char(':'), QStringLiteral(" -"));
    raw.remove(QLatin1Char('?'));
    raw.remove(QLatin1Char('"'));
    raw.remove(QLatin1Char('*'));
    raw.remove(QLatin1Char('/'));
    raw.remove(QLatin1Char('\\'));
    raw.remove(QRegularExpression(QStringLiteral("[<>|\\x{0000}-\\x{001f}]")));
    raw = raw.trimmed();
    while (raw.endsWith(QLatin1Char('.'))) raw.chop(1);
    if (raw.isEmpty()) raw = QStringLiteral("video");
    // The Zune needs the extension to identify playable content.
    return raw + (profile == 0 ? QStringLiteral(".wmv") : QStringLiteral(".mp4"));
}

int SyncEngine::videoMetagenre(const QString &category, const QString &series,
                               int episode) {
    if (episode > 0 && !series.isEmpty())
        return 0x26;   // TV episode (vendor-prop path in doSendVideo)
    if (category == QLatin1String("tv"))
        return 0x26;
    if (category == QLatin1String("music_video"))
        return 0x23;
    if (category == QLatin1String("other"))
        return 0x21;
    if (category == QLatin1String("movie"))
        return 0x25;
    return series.isEmpty() ? 0x25 : 0x26;
}

qint64 SyncEngine::estimateVideoBytes(int profile, int durationMs,
                                      qint64 sourceBytes) {
    if (durationMs <= 0)
        return sourceBytes > 0 ? sourceBytes : qint64(300) * 1000 * 1000;
    // video+audio kbps per profile (libav_transcode.h)
    int kbps;
    switch (profile) {
    case 0:  kbps = 800 + 128;  break;   // Zune 30: WMV2 + WMA
    case 2:  kbps = 2500 + 192; break;   // HD 480x272
    case 3:  kbps = 8000 + 192; break;   // HD 720p
    default: kbps = 768 + 128;  break;   // classic H.264
    }
    const double secs = durationMs / 1000.0;
    return qint64(secs * kbps * 1000.0 / 8.0 * 1.05);   // +5% mux overhead
}

qint64 SyncEngine::estimateTrackBytes(int durationMs, qint64 sourceBytes) {
    if (durationMs <= 0)
        return sourceBytes > 0 ? sourceBytes : qint64(10) * 1000 * 1000;
    // 320kbps CBR MP3 + ~1MB tag/art headroom. MPEG passthrough keeps
    // the source size, but 320kbps is the ceiling either way.
    return qint64(durationMs / 1000.0 * 40000.0) + 1000 * 1000;
}

qint64 SyncEngine::estimateMusicBytes(int durationMs, qint64 sourceBytes,
                                      const QString &filepath) {
    // The retagged ID3v2.3 tag, or the transcode's text-only tag. Cover art
    // already in an MP3 is part of its size.
    constexpr qint64 tagRoom = 64 * 1024;
    // The sync sniffs the bytes (a WMA named .mp3 is transcoded); the queue
    // goes by the name. Running out of room stops the sync cleanly.
    if (sourceBytes > 0 && filepath.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive))
        return sourceBytes + tagRoom;
    if (durationMs > 0)
        return qint64(durationMs / 1000.0 * 40000.0) + tagRoom;   // 320 kbps CBR
    return sourceBytes > 0 ? sourceBytes + tagRoom : qint64(10) * 1000 * 1000;
}

int SyncEngine::sweepStaleTemps(const QString &directory) {
    QString dir = directory;
    if (dir.isEmpty()) {
        const QByteArray env = qgetenv("TMPDIR");
        dir = env.startsWith('/') ? QString::fromLocal8Bit(env) : QStringLiteral("/tmp");
    }
    // libav_transcode.c / id3_rewrite.c: zuuned_<audio|retag>_<name>_<pid>_<n>.<ext>
    static const QRegularExpression pattern(QStringLiteral("^zuuned_(?:audio|retag)_.*_(\\d+)_\\d+\\.[A-Za-z0-9]+$"));
    int removed = 0;
    const auto files = QDir(dir).entryInfoList({QStringLiteral("zuuned_audio_*"), QStringLiteral("zuuned_retag_*")},
                                               QDir::Files | QDir::NoSymLinks | QDir::Hidden);
    for (const QFileInfo &info : files) {
        if (info.ownerId() != uint(::getuid())) continue;
        const auto match = pattern.match(info.fileName());
        if (!match.hasMatch()) continue;
        bool numeric = false;
        const qint64 pid = match.captured(1).toLongLong(&numeric);
        if (!numeric || pid <= 0 || pid > INT_MAX || pid == qint64(::getpid())) continue;
        // Still running (or not ours to ask about): keep it.
        if (::kill(pid_t(pid), 0) == 0 || errno == EPERM) continue;
        if (QFile::remove(info.absoluteFilePath())) ++removed;
    }
    return removed;
}

namespace {
// After any ID3v2 tags (synchsafe size, plus a footer when flagged) and the
// zero padding that may follow them, the audio must start with an MPEG frame
// header: 11 sync bits, a valid version, layer, bitrate and sample rate.
// ADTS AAC, FLAC and others can carry ID3 tags too, so the tag alone proves
// nothing. Untagged audio must start with the frame: scanning arbitrary data
// (PCM, FLAC) would find false syncs.
bool sniffMpegFrame(const QString &path, bool layer3Only) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    qint64 offset = 0;
    for (int tags = 0; tags < 4; ++tags) {
        if (!f.seek(offset))
            return false;
        const QByteArray h = f.read(10);
        if (h.size() < 10 || !h.startsWith("ID3"))
            break;
        offset += 10 + ((qint64(uchar(h[6]) & 0x7F) << 21) | ((uchar(h[7]) & 0x7F) << 14)
                        | ((uchar(h[8]) & 0x7F) << 7) | (uchar(h[9]) & 0x7F));
        if (uchar(h[5]) & 0x10)
            offset += 10;
    }
    if (!f.seek(offset))
        return false;
    const QByteArray w = f.read(64 * 1024);
    int i = 0;
    if (offset > 0)
        while (i < w.size() && w[i] == '\0')
            ++i;
    if (i + 3 > w.size())
        return false;
    const uchar b1 = uchar(w[i + 1]), b2 = uchar(w[i + 2]);
    if (uchar(w[i]) != 0xFF || (b1 & 0xE0) != 0xE0)
        return false;
    // Layer bits 01 = Layer III, 10/11 = Layer II/I, 00 = ADTS AAC (or a FLAC
    // frame). Reject reserved version, bitrate and sample-rate fields.
    const int layer = (b1 >> 1) & 3;
    return (layer3Only ? layer == 1 : layer != 0) && ((b1 >> 3) & 3) != 1
        && (b2 >> 4) != 0xF && (b2 >> 4) != 0 && ((b2 >> 2) & 3) != 3;
}
} // namespace

bool SyncEngine::sniffIsMpeg(const QString &path) {
    return sniffMpegFrame(path, false);
}

bool SyncEngine::sniffIsMp3(const QString &path) {
    return sniffMpegFrame(path, true);
}

// ════════════════════════════════════════════════════════════════════
//  Engine
// ════════════════════════════════════════════════════════════════════

SyncEngine::~SyncEngine() {
    m_bookPreparationCancel->store(true);
    cleanupCurrentTemp(QString());
    releaseSleep();
}

SyncEngine::SyncEngine(QObject *parent) : QObject(parent) {
    // Finalize and the sync session's close normally end with the worker's
    // sever; never keep the computer awake longer than this after a sync.
    m_sleepFallback.setSingleShot(true);
    m_sleepFallback.setInterval(10 * 60 * 1000);
    connect(&m_sleepFallback, &QTimer::timeout, this, [this] { if (!m_isSyncing) releaseSleep(); });
    m_spacing.setSingleShot(true);
    m_spacing.setInterval(200);   // Zune firmware breathing room (mac)
    connect(&m_spacing, &QTimer::timeout, this, [this] {
        if (m_inVideoPhase)
            pumpVideoPipeline();
        else
            advance();
    });

    // A1: the queue survives restarts — debounced JSON snapshot on any
    // queue mutation, restored (and re-verified) at launch.
    m_persistTimer.setSingleShot(true);
    m_persistTimer.setInterval(800);
    connect(&m_persistTimer, &QTimer::timeout, this,
            [this] { persistQueue(); });
    restoreQueue();
    {
        QFile f(queueStorePath() + QStringLiteral(".lastsync"));
        if (f.exists() && f.open(QIODevice::ReadOnly))
            m_lastSync = QJsonDocument::fromJson(f.readAll())
                             .object().toVariantMap();
    }
    connect(&m_queue, &SyncQueueModel::countChanged, this, [this] {
        schedulePersist();
        // B3: the queue belongs to the device it was built against;
        // an emptied queue belongs to nobody.
        if (m_queue.count() == 0) {
            if (!m_queueDevice.isEmpty()) {
                m_queueDevice.clear();
                emit queueDeviceChanged();
            }
        } else {
            stampQueueDevice();
        }
    });
    connect(&m_queue, &SyncQueueModel::estimateChanged, this,
            [this] { schedulePersist(); });
    connect(&m_queue, &QAbstractItemModel::dataChanged, this,
            [this] { schedulePersist(); });

    // B2: a marker file left behind means the app died mid-send — the
    // device may hold a truncated object (firmware-crash hazard).
    QFile inf(inflightPath());
    if (inf.exists() && inf.open(QIODevice::ReadOnly)) {
        const QByteArray marker = inf.readAll();
        const QJsonObject object = QJsonDocument::fromJson(marker).object();
        if (object.value(QStringLiteral("type")).toString() == QLatin1String("video")) {
            m_interruptedVideoFile = object.value(QStringLiteral("filename")).toString();
            m_interruptedSend = object.value(QStringLiteral("title")).toString();
            if (m_interruptedSend.isEmpty()) m_interruptedSend = m_interruptedVideoFile;
        } else if (object.value(QStringLiteral("type")).toString() == QLatin1String("music")
                   || object.value(QStringLiteral("type")).toString() == QLatin1String("photo")
                   || object.value(QStringLiteral("type")).toString() == QLatin1String("podcast")
                   || object.value(QStringLiteral("type")).toString() == QLatin1String("audiobook")) {
            m_recoveryRecord = object.toVariantMap();
            m_interruptedSend = m_recoveryRecord.value("identity").toMap().value("title").toString();
            if (m_interruptedSend.isEmpty()) m_interruptedSend = QStringLiteral("interrupted media transfer");
        } else {
            m_interruptedSend = QString::fromUtf8(marker).trimmed();
            // Previous builds stored video filenames as plain text.
            if (VideoIdentity::fileStem(m_interruptedSend) != m_interruptedSend)
                m_interruptedVideoFile = m_interruptedSend;
        }
        inf.close();
        if (!m_interruptedSend.isEmpty())
            fprintf(stderr, "[sync] WARNING: previous run died mid-send: "
                    "'%s' may be truncated on the device\n",
                    qPrintable(m_interruptedSend));
    }
}

// D1: autopsy codes for humans. The raw name still lands in the log;
// the queue row gets a sentence a stranger can act on.
static QString humanAutopsy(const QString &a) {
    if (a.contains(QLatin1String("StoreFull")))
        return QStringLiteral("the zune is full");
    if (a.contains(QLatin1String("OperationNotSupported")))
        return QStringLiteral("the zune refused this operation — don't retry");
    if (a.contains(QLatin1String("InvalidObjectFormatCode")))
        return QStringLiteral("the zune doesn't accept this file format");
    if (a.contains(QLatin1String("IncompleteTransfer")))
        return QStringLiteral("the transfer broke off — check the cable and retry");
    if (a.contains(QLatin1String("DeviceBusy")))
        return QStringLiteral("the zune is busy — wait a moment and retry");
    if (a.contains(QLatin1String("AccessDenied")))
        return QStringLiteral("the zune denied access to this item");
    if (a.contains(QLatin1String("NoResponse"))
        || a.contains(QLatin1String("Transport")))
        return QStringLiteral("the USB connection faltered — replug and retry");
    if (a.contains(QLatin1String("SessionNotOpen")))
        return QStringLiteral("the connection dropped — reconnect the zune");
    return a.isEmpty() ? QStringLiteral("failed — see the log") : a;
}

void SyncEngine::attachLibrary(LibraryService *library) {
    if (m_library) disconnect(m_library, nullptr, this, nullptr);
    m_library = library;
    if (!library) return;
    connect(library, &LibraryService::hdArtistArtworkReady, this,
        [this](const QString &artist, const QVariantMap &manifest, const QString &status) {
            // Discovery only prepares local content. Never start USB work or
            // mutate a pinned run from this asynchronous callback.
            if (!m_isSyncing && !m_hdArtists.isEmpty() && !m_hdRepairRefreshQueued) {
                m_hdRepairRefreshQueued = true;
                QTimer::singleShot(500, this, [this] { m_hdRepairRefreshQueued = false; if (!m_isSyncing) refreshHdRepairs(); });
            }
            if (m_isSyncing) {
                if (!m_hdArtworkWaiting) return;
                bool matched = false;
                const auto pending = m_hdArtworkPending;
                for (const auto &name : pending) {
                    if (name.compare(artist, Qt::CaseInsensitive) != 0) continue;
                    matched = true; m_hdArtworkPending.remove(name);
                    if (!manifest.isEmpty() && status == "ready") m_hdArtworkSnapshots.insert(name, manifest);
                    else m_hdArtworkPreparationErrors.insert(name,
                        status == "needsMatch" ? "Artist needs a match" : status == "providerUnavailable"
                            ? "Artwork provider unavailable; retry later" : "No automatic artwork available; choose images in Customize");
                }
                if (!matched) return;
                if (m_hdArtworkPending.isEmpty()) {
                    const auto token = m_forgeRunToken;
                    QTimer::singleShot(0, this, [this, token] {
                        if (!m_isSyncing || !m_hdArtworkWaiting || token != m_forgeRunToken) return;
                        m_hdArtworkWaiting = false;
                        beginForge();
                    });
                }
                return;
            }
        });
}

void SyncEngine::attachDevice(DeviceService *device, DeviceWorker *worker) {
    m_device = device;
    m_worker = worker;
    connect(device, &DeviceService::spokenMediaChanged, this,
            &SyncEngine::refreshPodcastCleanupPreview, Qt::QueuedConnection);
    connect(device, &DeviceService::stateChanged, this,
            &SyncEngine::refreshPodcastCleanupPreview, Qt::QueuedConnection);
    device->setSyncActive(m_isSyncing);
    connect(this, &SyncEngine::syncStateChanged, device,
            [this, device] { device->setSyncActive(m_isSyncing); });
    // B3: mismatch is relative to the LIVE device — recompute on every
    // device state change.
    connect(device, &DeviceService::stateChanged, this,
            [this] { if (!m_device->connected()) m_podcastChecks.clear(); emit queueDeviceChanged(); });
    connect(device, &DeviceService::interruptedVideoPurged, this,
            [this](const QString &filename, bool ok) {
        if (ok && filename == m_interruptedVideoFile) dismissInterruptedSend();
    });
    connect(device, &DeviceService::interruptedObjectPurged, this,
            &SyncEngine::onInterruptedObjectPurged);
    // The worker severs after finalize and the sync session's close: the
    // sync's last USB work is done, so the computer may sleep again.
    if (worker)
        connect(worker, &DeviceWorker::severDone, this, [this] {
            if (m_sleepUntilSever && !m_isSyncing) releaseSleep();
        }, Qt::QueuedConnection);
    // The HD's artist list (read-only) after each connection: the picture
    // repair hint and review start from it.
    connect(device, &DeviceService::stateChanged, this, [this] {
        if (!m_isSyncing) requestHdArtistList();
    }, Qt::QueuedConnection);
}

void SyncEngine::onInterruptedObjectPurged(const QString &token, bool ok) {
    if (token.isEmpty() || token != m_pendingRecoveryToken
        || token != m_recoveryRecord.value("token").toString()) return;
    m_pendingRecoveryToken.clear();
    if (ok) dismissInterruptedSend();
    else {
        m_interruptedRecoveryStatus = QStringLiteral("The exact object could not be verified or deleted. Recovery is retained; review the device library.");
        emit interruptedSendChanged();
    }
}

QString SyncEngine::currentDeviceIdent() const {
    if (!m_device || !m_device->connected())
        return QString();
    const QString n = m_device->name();
    return (n.isEmpty() ? m_device->model() : n)
        + QLatin1Char('|') + m_device->model();
}

void SyncEngine::stampQueueDevice() {
    if (!m_queueDevice.isEmpty())
        return;
    const QString ident = currentDeviceIdent();
    if (ident.isEmpty())
        return;
    m_queueDevice = ident;
    emit queueDeviceChanged();
    schedulePersist();
}

bool SyncEngine::queueDeviceMismatch() const {
    if (m_queueDevice.isEmpty() || !m_device || !m_device->connected())
        return false;
    return m_queueDevice != currentDeviceIdent();
}

// ── A1 queue persistence ──

QString SyncEngine::queueStorePath() const {
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/syncqueue.json");
}

void SyncEngine::schedulePersist() { m_persistTimer.start(); }

void SyncEngine::persistQueue() {
    QJsonArray entries;
    for (const SyncQueueEntry &e : m_queue.entries()) {
        if (e.type == QLatin1String("podcast-removal")) continue;
        // Persist the re-arm set only — verified/skipped rows are done.
        if (e.status != QLatin1String("pending")
            && e.status != QLatin1String("failed")
            && e.status != QLatin1String("sent"))
            continue;
        QJsonObject o;
        o["entryId"] = e.entryId;
        o["status"] = e.status;
        o["statusNote"] = e.statusNote;
        o["type"] = e.type;
        o["audiobook"] = QJsonObject::fromVariantMap(e.audiobook);
        o["podcast"] = QJsonObject::fromVariantMap(e.podcast);
        o["filepath"] = e.filepath;
        o["title"] = e.title;
        o["artist"] = e.artist;
        o["albumartist"] = e.albumartist;
        o["album"] = e.album;
        o["genre"] = e.genre;
        o["trackNumber"] = e.trackNumber;
        o["discNumber"] = e.discNumber;
        o["year"] = e.year;
        o["durationMs"] = e.durationMs;
        o["libraryId"] = double(e.libraryId);
        o["videoSeries"] = e.videoSeries;
        o["videoSeason"] = e.videoSeason;
        o["videoEpisode"] = e.videoEpisode;
        o["videoDescription"] = e.videoDescription;
        o["videoPosterPath"] = e.videoPosterPath;
        o["videoCategory"] = e.videoCategory;
        o["estimatedBytes"] = double(e.estimatedBytes);
        entries.append(o);
    }
    QJsonArray playlists;
    for (const PendingPlaylist &p : m_pendingPlaylists) {
        QJsonObject o;
        o["entryId"] = p.entryId;
        o["name"] = p.name;
        o["members"] = QJsonArray::fromVariantList(p.members);
        playlists.append(o);
    }
    QJsonObject root;
    root["entries"] = entries;
    root["playlists"] = playlists;
    root["device"] = m_queueDevice;
    root["identityVersion"] = 2;
    QSaveFile f(queueStorePath());
    if (f.open(QIODevice::WriteOnly)) {
        const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
        if (f.write(bytes) == bytes.size()) f.commit();
    }
}

void SyncEngine::restoreQueue() {
    QFile f(queueStorePath());
    if (!f.exists() || !f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    const QJsonArray entries = root["entries"].toArray();
    if (entries.isEmpty())
        return;
    m_queueDevice = root["device"].toString();

    QSet<QString> restoredIds;
    int restored = 0, dropped = 0;
    m_queue.beginBatch();
    // Drop an entry only when its file is proven gone: an offline library
    // mount keeps the queue (the sync checks every file again anyway).
    SyncQueueModel::SourceCheck sources;
    for (const QJsonValue &v : entries) {
        const QJsonObject o = v.toObject();
        SyncQueueEntry e;
        e.entryId = o["entryId"].toString();
        e.type = o["type"].toString();
        // Retire artwork rows saved by the private candidate. Artwork now
        // travels only with ordinary music sync, never as a replayable job.
        if (e.type == QLatin1String("podcast-removal") || e.type == QLatin1String("hd-artwork")) { ++dropped; continue; }
        e.audiobook = o["audiobook"].toObject().toVariantMap();
        e.podcast = o["podcast"].toObject().toVariantMap();
        e.filepath = o["filepath"].toString();
        // Spoken drafts may intentionally have no local file yet. Keep their
        // saved identities; preparation reports missing sources during sync.
        const bool spokenDraft = (e.type=="podcast" && e.podcast.value("needsPreparation").toBool()) ||
                                 (e.type=="audiobook" && e.audiobook.value("needsPreparation").toBool());
        if (!spokenDraft && o["status"].toString() != QLatin1String("sent")
            && e.type != QLatin1String("playlist")
            && sources.provenGone(e.filepath)) {
            dropped++;
            continue;
        }
        e.title = o["title"].toString();
        e.artist = o["artist"].toString();
        e.albumartist = o["albumartist"].toString();
        e.album = o["album"].toString();
        e.genre = o["genre"].toString();
        e.trackNumber = o["trackNumber"].toInt();
        e.discNumber = o["discNumber"].toInt();
        e.year = o["year"].toInt();
        e.durationMs = o["durationMs"].toInt();
        e.libraryId = qint64(o["libraryId"].toDouble(-1));
        e.videoSeries = o["videoSeries"].toString();
        e.videoSeason = o["videoSeason"].toInt();
        e.videoEpisode = o["videoEpisode"].toInt();
        e.videoDescription = o["videoDescription"].toString();
        e.videoPosterPath = o["videoPosterPath"].toString();
        e.videoCategory = o["videoCategory"].toString();
        e.estimatedBytes = qint64(o["estimatedBytes"].toDouble(0));
        e.status = o["status"].toString() == QLatin1String("sent")
            ? QStringLiteral("sent") : QStringLiteral("pending");
        if (e.status == QLatin1String("sent")) e.statusNote = o["statusNote"].toString();
        m_queue.restoreEntry(e);
        restoredIds.insert(e.entryId);
        restored++;
    }
    m_queue.endBatch();

    for (const QJsonValue &v : root["playlists"].toArray()) {
        const QJsonObject o = v.toObject();
        if (!restoredIds.contains(o["entryId"].toString()))
            continue;
        PendingPlaylist p;
        p.entryId = o["entryId"].toString();
        p.name = o["name"].toString();
        if (o.contains("members")) {
            p.members = o["members"].toArray().toVariantList();
        } else {
            // Legacy queues lack disc/track. Preserve unknown identity rather
            // than guessing disc 1 or using an artist-free fallback.
            for (const QJsonValue &key : o["fullKeys"].toArray()) {
                const QStringList fields = key.toString().split(QLatin1Char('\t'));
                QVariantMap member;
                if (fields.size() == 3) {
                    member = {{"artist", fields[0]}, {"album", fields[1]},
                              {"title", fields[2]}};
                }
                p.members.append(member); // Invalid rows remain unresolved.
            }
        }
        m_pendingPlaylists.append(p);
    }
    if (restored || dropped)
        fprintf(stderr, "[sync] queue restored: %d entries (%d dropped — "
                "files no longer exist)\n", restored, dropped);
}

// ── B2 in-flight send marker ──

QString SyncEngine::inflightPath() const {
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/inflight-send");
}

bool SyncEngine::markInflight(const QString &type, const QVariantMap &identity) {
    if (!m_interruptedSend.isEmpty() || !m_device) return false;
    QVariantList baseline;
    for (const auto &row : m_device->deviceTrackRows()) {
        const auto id = row.toMap().value("itemId");
        if (RecoveryIdentity::objectId(id)) baseline.append(id);
    }
    for (const auto &row : m_device->photosList()) {
        const auto id = row.toMap().value("itemId");
        if (RecoveryIdentity::objectId(id)) baseline.append(id);
    }
    for (const auto &row : m_device->videosList()) {
        const auto id = row.toMap().value("itemId");
        if (RecoveryIdentity::objectId(id)) baseline.append(id);
    }
    m_activeRecoveryRecord = {{"version", 1}, {"type", type}, {"identity", identity},
        {"serial", m_device->deviceSerial()}, {"baselineIds", baseline},
        {"token", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"itemId", 0}};
    QSaveFile file(inflightPath());
    const auto bytes = QJsonDocument::fromVariant(m_activeRecoveryRecord).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

void SyncEngine::clearInflight() {
    if (!m_interruptedSend.isEmpty()) return;
    QFile::remove(inflightPath());
    m_activeRecoveryRecord.clear();
}

void SyncEngine::retainFailedInflight(quint32 itemId) {
    if (m_activeRecoveryRecord.isEmpty()) return;
    m_activeRecoveryRecord.insert("itemId", itemId);
    m_recoveryRecord = m_activeRecoveryRecord;
    m_interruptedSend = m_recoveryRecord.value("identity").toMap().value("title").toString();
    if (m_interruptedSend.isEmpty()) m_interruptedSend = QStringLiteral("interrupted media transfer");
    QSaveFile file(inflightPath());
    const auto bytes = QJsonDocument::fromVariant(m_recoveryRecord).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        m_recoveryRecord.insert("itemId", 0); // Original durable marker still safely refuses automatic deletion.
    m_interruptedRecoveryStatus = QStringLiteral("Transfer failed. Review recovery before sending more media.");
    emit interruptedSendChanged();
}

void SyncEngine::adoptInflightVideo() {
    QFile marker(inflightPath());
    if (!marker.open(QIODevice::ReadOnly)) return;
    const QJsonObject object = QJsonDocument::fromJson(marker.readAll()).object();
    if (object.value(QStringLiteral("type")).toString() != QLatin1String("video")) return;
    m_interruptedVideoFile = object.value(QStringLiteral("filename")).toString();
    m_interruptedSend = object.value(QStringLiteral("title")).toString();
    if (m_interruptedSend.isEmpty()) m_interruptedSend = m_interruptedVideoFile;
    m_interruptedRecoveryStatus = QStringLiteral("Transfer failed. Review recovery before sending more media.");
    emit interruptedSendChanged();
}

void SyncEngine::markInflightVideo(const QString &filename, const QString &title) {
    QSaveFile file(inflightPath());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{{"type", "video"},
                                            {"filename", filename}, {"title", title}})
                       .toJson(QJsonDocument::Compact));
        file.commit();
    }
}

int SyncEngine::purgeInterruptedSend() {
    if (m_interruptedSend.isEmpty())
        return 0;
    if (!m_device || !m_device->connected()) {
        m_interruptedRecoveryStatus = QStringLiteral("Connect the original Zune to review recovery. Nothing was deleted.");
        emit interruptedSendChanged();
        return 0;
    }
    if (!m_interruptedVideoFile.isEmpty()) {
        if (m_isSyncing) return 0;
        // Completion clears the marker only after one exact object was
        // actually deleted. A failed/ambiguous search stays recoverable.
        return m_device->purgeInterruptedVideo(m_interruptedVideoFile) ? 1 : 0;
    }
    if (m_isSyncing || !m_pendingRecoveryToken.isEmpty()) return 0;
    m_interruptedRecoveryStatus = RecoveryIdentity::refusal(m_recoveryRecord, m_device->deviceSerial());
    if (m_interruptedRecoveryStatus.isEmpty()) {
        if (m_device->purgeInterruptedObject(m_recoveryRecord)) {
            m_pendingRecoveryToken = m_recoveryRecord.value("token").toString();
            m_interruptedRecoveryStatus = QStringLiteral("Verifying and deleting the exact interrupted object…");
            emit interruptedSendChanged();
            return 1;
        }
        m_interruptedRecoveryStatus = QStringLiteral("The Zune is busy. Recovery is retained; try again when it is idle.");
    }
    emit interruptedSendChanged();
    return 0;
}

void SyncEngine::dismissInterruptedSend() {
    if (m_isSyncing || !m_pendingRecoveryToken.isEmpty()) return;
    m_interruptedSend.clear();
    m_interruptedVideoFile.clear();
    m_recoveryRecord.clear();
    m_interruptedRecoveryStatus.clear();
    clearInflight();
    emit interruptedSendChanged();
}

double SyncEngine::overallProgress() const {
    if (m_syncCompleted)
        return m_totalCount > 0 ? 1.0 : 0.0;
    if (m_totalCount == 0)
        return 0;
    // The album step weighs as many songs as it takes about as long as
    // (m_albumWeight, set at the start). Its own progress counts albums,
    // artists and HD picture sessions, which settle only when each session
    // ends; it stays short of done until the worker reports the step over.
    const double denom = m_totalCount + m_albumWeight;
    const double album = m_forgeBanked ? 1.0 : m_forging ? qMin(m_forgeFraction, 0.99) : 0.0;
    const double done = m_completedCount + m_currentFraction + album * m_albumWeight;
    return qMin(done / denom, 0.999);
}

namespace {
MusicIdentity::Index musicIndex(const QVariantList &rows) {
    MusicIdentity::Index result;
    qint64 id = 0;
    for (const auto &value : rows) result.add(MusicIdentity::fromMap(value.toMap()), ++id);
    return result;
}
QVariantMap disconnectedQueueResult(qsizetype count) {
    return {{"added", 0}, {"rejected", count}, {"duplicates", 0},
            {"onDevice", 0}, {"playlistQueued", false},
            {"error", QStringLiteral("Connect a Zune to queue transfers.")}};
}
}

// Transfer queues belong to a connected Zune. Stored queues survive
// disconnects, but no entry may be added until a device reconnects.
// Capacity is the remaining device space minus the queue and safety margin.
qint64 SyncEngine::capacityBudget() const {
    if (!m_device || !m_device->connected())
        return 0;
    const qint64 freeBytes = qint64(m_device->freeGB() * 1e9);
    const qint64 margin = qint64(256) * 1000 * 1000;
    return freeBytes - margin - qint64(m_queue.pendingEstimatedBytes());
}

QVariantMap SyncEngine::addTracks(const QVariantList &tracks) {
    if (!m_device || !m_device->connected())
        return disconnectedQueueResult(tracks.size());
    qint64 budget = capacityBudget();
    QVariantList rejectedItems;
    int added = 0, duplicates = 0, onDevice = 0, ambiguous = 0;
    // Already on the Zune never enters the queue (same policy as
    // photos) — callers toast "already on the zune" instead of
    // queueing rows that would only be skipped at sync.
    const auto deviceKeys = deviceDedupIndex();
    const auto sourceIdentities = musicIndex(tracks);
    QSet<QString> artworkArtists;
    m_queue.beginBatch();
    for (const QVariant &v : tracks) {
        const QVariantMap t = v.toMap();
        const auto identity = MusicIdentity::fromMap(t);
        const auto match = deviceKeys.resolve(identity, identityPeers(t, sourceIdentities));
        if (match.matched()) {
            onDevice++;
            continue;
        }
        // An MP3 goes as it is: its own size counts. The library's rows
        // carry no size, so read it (one stat) when the caller gave none.
        const QString path = t.value(QStringLiteral("filepath")).toString();
        const int durationMs = t.value(QStringLiteral("durationMs")).toInt();
        qint64 sourceBytes = qint64(t.value(QStringLiteral("filesize")).toLongLong());
        if (sourceBytes <= 0 && !path.isEmpty()
            && (durationMs <= 0 || path.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive)))
            sourceBytes = QFileInfo(path).size();
        const qint64 est = estimateMusicBytes(durationMs, sourceBytes, path);
        if (est > budget) {
            rejectedItems.append(QVariantMap{
                {"title", t.value(QStringLiteral("title")).toString()},
                {"estGB", est / 1e9}});
            continue;
        }
        const QString id = m_queue.addTrack(
            t.value(QStringLiteral("filepath")).toString(),
            t.value(QStringLiteral("title")).toString(),
            t.value(QStringLiteral("artist")).toString(),
            t.value(QStringLiteral("albumartist")).toString(),
            t.value(QStringLiteral("album")).toString(),
            t.value(QStringLiteral("genre")).toString(),
            identity.trackNumber,
            t.value(QStringLiteral("durationMs")).toInt(),
            qint64(t.value(QStringLiteral("libraryId"), -1).toLongLong()),
            est, identity.discNumber,
            t.value(QStringLiteral("year")).toInt());
        if (!id.isEmpty()) {
            budget -= est;
            added++;
            if (match.kind != MusicIdentity::MatchKind::Ambiguous) {
                QString artist = t.value("albumartist").toString();
                if (artist.isEmpty()) artist = t.value("artist").toString();
                if (!artist.isEmpty()) artworkArtists.insert(artist);
            }
            if (match.kind == MusicIdentity::MatchKind::Ambiguous) {
                ++ambiguous;
                m_queue.setStatus(id, QStringLiteral("failed"),
                    QStringLiteral("Device track identity is ambiguous; review matching tracks before syncing."));
            }
        } else {
            duplicates++;
        }
    }
    m_queue.endBatch();
    // Prepare art alongside admitted music. No separate queue item, action,
    // count or dedup exception: the normal artist/album forge delivers it.
    if (m_library && m_device->deviceFamily() == 0x06) {
        for (const auto &artist : artworkArtists)
            if (m_library->hdArtistArtworkEnabled(artist))
                m_library->requestHdArtistArtwork(artist);
    }
    if (added > 0)
        emit queueItemsAdded(added);
    if (!rejectedItems.isEmpty())
        emitCapacityRejected(rejectedItems, added);
    return QVariantMap{{"added", added},
                       {"rejected", rejectedItems.size()},
                       {"duplicates", duplicates},
                       {"onDevice", onDevice}, {"ambiguous", ambiguous}};
}

QVariantMap SyncEngine::addVideos(const QVariantList &videos) {
    if (!m_device || !m_device->connected())
        return disconnectedQueueResult(videos.size());
    const int profile = resolveVideoProfile();
    qint64 budget = capacityBudget();
    QVariantList rejectedItems;
    int added = 0, duplicates = 0;
    m_queue.beginBatch();
    for (const QVariant &v : videos) {
        const QVariantMap m = v.toMap();
        const qint64 est = estimateVideoBytes(
            profile, m.value(QStringLiteral("durationMs")).toInt(),
            qint64(m.value(QStringLiteral("filesize")).toLongLong()));
        if (est > budget) {
            QString title = m.value(QStringLiteral("title")).toString();
            const QString series = m.value(QStringLiteral("series")).toString();
            const int episode = m.value(QStringLiteral("episode")).toInt();
            if (!series.isEmpty() && episode > 0)
                title = QStringLiteral("%1 S%2E%3 — %4")
                    .arg(series)
                    .arg(m.value(QStringLiteral("season")).toInt(),
                         2, 10, QLatin1Char('0'))
                    .arg(episode, 2, 10, QLatin1Char('0'))
                    .arg(title);
            rejectedItems.append(QVariantMap{{"title", title},
                                             {"estGB", est / 1e9}});
            continue;
        }
        const QString id = m_queue.addVideo(
            m.value(QStringLiteral("filepath")).toString(),
            m.value(QStringLiteral("title")).toString(),
            m.value(QStringLiteral("description")).toString(),
            m.value(QStringLiteral("posterPath")).toString(),
            m.value(QStringLiteral("series")).toString(),
            m.value(QStringLiteral("season")).toInt(),
            m.value(QStringLiteral("episode")).toInt(),
            m.value(QStringLiteral("category")).toString(),
            qint64(m.value(QStringLiteral("libraryId"), -1).toLongLong()),
            est);
        if (!id.isEmpty()) {
            budget -= est;
            added++;
        } else {
            duplicates++;
        }
    }
    m_queue.endBatch();
    if (added > 0)
        emit queueItemsAdded(added);
    if (!rejectedItems.isEmpty())
        emitCapacityRejected(rejectedItems, added);
    return QVariantMap{{"added", added},
                       {"rejected", rejectedItems.size()},
                       {"duplicates", duplicates}};
}

QVariantMap SyncEngine::addPhotos(const QVariantList &photos) {
    if (!m_device || !m_device->connected())
        return disconnectedQueueResult(photos.size());
    qint64 budget = capacityBudget();
    QVariantList rejectedItems;
    int added = 0, duplicates = 0, onDevice = 0;
    // Already on the Zune (stem match — device stores the armed .jpg)
    // never even enters the queue.
    QSet<QString> deviceStems;
    if (m_device && m_device->connected())
        for (const QVariant &v : m_device->photosList())
            deviceStems.insert(DeviceService::photoStem(
                v.toMap().value(QStringLiteral("name")).toString()));
    m_queue.beginBatch();
    for (const QVariant &v : photos) {
        const QVariantMap m = v.toMap();
        if (deviceStems.contains(DeviceService::photoStem(
                m.value(QStringLiteral("filename")).toString()))) {
            onDevice++;
            continue;
        }
        // Armed photos are ≤480px baseline JPEGs — call it 400KB each,
        // capped by the source size for tiny files.
        const qint64 est = qMin<qint64>(
            qMax<qint64>(m.value(QStringLiteral("filesize")).toLongLong(), 1),
            400 * 1024);
        if (est > budget) {
            rejectedItems.append(QVariantMap{
                {"title", m.value(QStringLiteral("filename")).toString()},
                {"estGB", est / 1e9}});
            continue;
        }
        const QString id = m_queue.addPhoto(
            m.value(QStringLiteral("filepath")).toString(),
            m.value(QStringLiteral("filename")).toString(),
            m.value(QStringLiteral("album")).toString(),
            qint64(m.value(QStringLiteral("libraryId"), -1).toLongLong()),
            est);
        if (!id.isEmpty()) {
            budget -= est;
            added++;
        } else {
            duplicates++;
        }
    }
    m_queue.endBatch();
    if (added > 0)
        emit queueItemsAdded(added);
    if (!rejectedItems.isEmpty())
        emitCapacityRejected(rejectedItems, added);
    return QVariantMap{{"added", added},
                       {"rejected", rejectedItems.size()},
                       {"duplicates", duplicates},
                       {"onDevice", onDevice}};
}

QVariantMap SyncEngine::addPlaylist(const QString &name,
                                    const QVariantList &tracks) {
    if (!m_device || !m_device->connected())
        return disconnectedQueueResult(tracks.size());
    // Ride-along: the normal track path queues whatever isn't on the
    // device/in the queue yet (its dedup handles both).
    QVariantMap res = addTracks(tracks);

    PendingPlaylist pl;
    pl.name = name.trimmed();
    pl.members = tracks;
    pl.entryId = m_queue.addPlaylistEntry(pl.name, tracks.size());
    const bool queued = !pl.entryId.isEmpty();
    if (queued) {
        // Replace any stale membership for the same name (entry dedup
        // means the queue row is the older one — refresh its members).
        for (int i = m_pendingPlaylists.size() - 1; i >= 0; i--)
            if (m_pendingPlaylists[i].name == pl.name)
                m_pendingPlaylists.removeAt(i);
        m_pendingPlaylists.append(pl);
        emit queueItemsAdded(1);
    } else {
        // Row already queued for this name — update its membership.
        for (PendingPlaylist &old : m_pendingPlaylists)
            if (old.name == pl.name) {
                old.members = pl.members;
            }
    }
    res.insert(QStringLiteral("playlistQueued"), queued);
    return res;
}

void SyncEngine::emitCapacityRejected(const QVariantList &rejectedItems,
                                      int addedCount) {
    const double queuedGB = m_queue.pendingEstimatedBytes() / 1e9;
    const double freeGB = m_device ? m_device->freeGB() : 0;
    fprintf(stderr,
            "[sync] capacity gate: %d entries refused, %d added "
            "(queued ~%.1f GB, %.1f GB free)\n",
            int(rejectedItems.size()), addedCount, queuedGB, freeGB);
    emit capacityRejected(rejectedItems, addedCount, queuedGB, freeGB);
}

void SyncEngine::clearQueue() {
    if (m_isSyncing)
        return;
    emit queueClearedByUser();
    for (const auto &entry : m_queue.entries())
        if (entry.type == "podcast-removal" && entry.status == "pending-removal")
            m_cleanupSkippedEpisodes.insert(entry.podcast.value("spokenId").toString());
    m_queue.clearQueue();
}

void SyncEngine::removeEntry(const QString &entryId) {
    if (m_isSyncing)
        return;
    for (const auto &entry : m_queue.entries())
        if (entry.entryId == entryId && entry.type == "podcast-removal" && entry.status == "pending-removal")
            m_cleanupSkippedEpisodes.insert(entry.podcast.value("spokenId").toString());
    m_queue.removeEntry(entryId);
}

void SyncEngine::removeGroup(const QString &key) {
    if (m_isSyncing) return;
    for (const auto &entry : m_queue.entries())
        if (SyncQueueModel::groupKeyFor(entry) == key) removeEntry(entry.entryId);
}

QVariantList SyncEngine::podcastCleanupCandidatesForSession() const {
    QVariantList result;
    if (!m_cleanupCandidates) return result;
    // Local history matters only for episodes the Zune holds or the queue
    // would send; a library can hold far more episodes than that.
    QStringList sources;
    const bool read = m_device && m_device->podcastInventoryRead();
    if (read) {
        for (const auto &value : m_device->podcastEpisodesList()) {
            const auto row = value.toMap();
            if (row.value("sourceKnown").toBool()) sources.append(row.value("sourceUrl").toString());
        }
        sources += m_device->podcastDeviceSources(QString()); // includes episodes sent since
    }
    for (const auto &entry : m_queue.entries())
        if (entry.type == "podcast") sources.append(entry.podcast.value("sourceUrl").toString());
    for (const auto &entry : m_entries)
        if (entry.value("type") == "podcast") sources.append(entry.value("sourceUrl").toString());
    sources.removeAll(QString());
    sources.removeDuplicates();
    const bool sameSession = m_device && m_cleanupPreviewSerial == m_device->deviceSerial()
        && m_cleanupPreviewGeneration == m_device->spokenGeneration();
    // Before the inventory is read, every episode Zuuned has sent goes too;
    // the worker correlates them with the live inventory either way.
    for (const auto &value : m_cleanupCandidates(sources, !read))
        if (!sameSession || !m_cleanupSkippedEpisodes.contains(value.toMap().value("spokenId").toString()))
            result.append(value);
    return result;
}

void SyncEngine::refreshPodcastCleanupPreview() {
    if (m_isSyncing) return;
    const auto serial = m_device && m_device->connected() ? m_device->deviceSerial() : QString();
    const auto generation = m_device ? m_device->spokenGeneration() : 0;
    if (serial != m_cleanupPreviewSerial || generation != m_cleanupPreviewGeneration) {
        m_queue.clearPodcastRemovals();
        m_cleanupSkippedEpisodes.clear();
        m_cleanupPreviewSerial = serial;
        m_cleanupPreviewGeneration = generation;
    }
    // Only replace previews. Finished actions remain available for review.
    for (const auto &entry : m_queue.entries())
        if (entry.type == "podcast-removal" && entry.status == "pending-removal")
            m_queue.removeEntry(entry.entryId);
    if (serial.isEmpty() || !m_cleanupCandidates || !QSettings().value("podcastAutoCleanup", false).toBool()) return;
    m_device->ensureSpokenMedia();
    if (m_device->spokenMediaLoading() || !m_device->spokenMediaError().isEmpty()) return;

    QHash<QPair<QString, QString>, QVariantMap> sources;
    QSet<quint32> ids;
    for (const auto &value : m_device->podcastEpisodesList()) {
        const auto row = value.toMap();
        const auto id = row.value("itemId").toUInt();
        if (!id || id == 0xffffffffu || ids.contains(id)) return;
        ids.insert(id);
        if (!row.value("sourceKnown").toBool()) continue;
        const auto key = qMakePair(row.value("feedUrl").toString(), row.value("sourceUrl").toString());
        if (key.first.isEmpty() || key.second.isEmpty() || sources.contains(key)) return;
        sources.insert(key, row);
    }
    QVariantList preview;
    QSet<quint32> matched;
    for (const auto &value : podcastCleanupCandidatesForSession()) {
        auto candidate = value.toMap();
        if (candidate.value("keepOnDevice").toBool()) continue;
        const auto key = qMakePair(candidate.value("feedUrl").toString(), candidate.value("sourceUrl").toString());
        if (!sources.contains(key)) continue;
        const auto live = sources.value(key);
        if (!live.value("playedKnown").toBool() || !live.value("played").toBool()) continue;
        const auto id = live.value("itemId").toUInt();
        if (matched.contains(id) || candidate.value("spokenId").toString().isEmpty()) return;
        matched.insert(id);
        candidate["itemId"] = id;
        candidate["deviceTitle"] = live.value("title");
        candidate["deviceAuthor"] = live.value("author");
        preview.append(candidate);
    }
    m_queue.beginBatch();
    for (const auto &row : preview) m_queue.addPodcastRemoval(row.toMap());
    m_queue.endBatch();
}

MusicIdentity::Index SyncEngine::deviceDedupIndex() const {
    MusicIdentity::Index out;
    if (!m_device)
        return out;
    for (const auto &value : m_device->deviceTrackRows()) {
        const auto row = value.toMap();
        out.add(MusicIdentity::fromMap(row), row.value(QStringLiteral("itemId")).toLongLong());
    }
    return out;
}

QVector<MusicIdentity::Track> SyncEngine::identityPeers(const QVariantMap &track,
                                                       const MusicIdentity::Index &batch) const {
    QVector<MusicIdentity::Track> peers;
    if (m_library)
        for (const auto &value : m_library->musicIdentityPeers(track))
            peers.append(MusicIdentity::fromMap(value.toMap()));
    peers += batch.identitiesFor(MusicIdentity::fromMap(track));
    return peers;
}

void SyncEngine::startSync() {
    if (!m_interruptedSend.isEmpty()) {
        m_lastError = QStringLiteral("Review or dismiss the interrupted transfer before starting another sync.");
        emit progressChanged();
        return;
    }
    if (!m_isSyncing) m_videoWarningsThisRun.clear();
    if (m_isSyncing)
        return;
    if (!m_device || !m_device->connected() || !m_worker) {
        m_lastError = QStringLiteral("no device connected");
        emit syncStateChanged();
        return;
    }

    if (m_device->busy() || m_device->purging() || m_device->pulling()) {
        m_lastError = QStringLiteral("Wait for the current device operation to finish before syncing.");
        emit syncStateChanged();
        return;
    }
    if (!m_device->libraryError().isEmpty()) {
        // Without the device library every queued item would look absent:
        // duplicates, and albums rewired with only the new tracks.
        m_lastError = QStringLiteral("The Zune's library could not be read, so Zuuned can't tell what is "
                                     "already on it. Reconnect the Zune and try again.");
        emit syncStateChanged();
        return;
    }

    m_queue.clearPodcastRemovals();
    m_cleanupQueueEntries.clear();
    m_cleanupConfirmed.clear();
    // Snapshot pending track entries. Failed/cancelled entries are
    // re-armed — pressing sync again retries them (the mac left them
    // stranded until the queue was cleared).
    const auto eligible = [](const SyncQueueEntry &e) {
        return e.status == QLatin1String("pending")
            || e.status == QLatin1String("failed");
    };
    QVector<QVariantMap> snapshot;
    for (const SyncQueueEntry &e : m_queue.entries()) {
        if (e.type != QLatin1String("track") || !eligible(e))
            continue;
        if (e.status == QLatin1String("failed"))
            m_queue.setStatus(e.entryId, QStringLiteral("pending"));
        QVariantMap m;
        m[QStringLiteral("entryId")] = e.entryId;
        m[QStringLiteral("type")] = e.type;
        m[QStringLiteral("filepath")] = e.filepath;
        m[QStringLiteral("title")] = e.title;
        m[QStringLiteral("artist")] = e.artist;
        m[QStringLiteral("origArtist")] = e.artist;   // pre-canonical, for
                                                      // the legacy art-key
                                                      // fallback (mac rule)
        m[QStringLiteral("albumartist")] = e.albumartist;
        m[QStringLiteral("album")] = e.album;
        m[QStringLiteral("genre")] = e.genre;
        m[QStringLiteral("trackNumber")] = e.trackNumber;
        m[QStringLiteral("discNumber")] = e.discNumber;
        m[QStringLiteral("year")] = e.year;
        m[QStringLiteral("durationMs")] = e.durationMs;
        m[QStringLiteral("libraryId")] = e.libraryId;
        m[QStringLiteral("sourceIdentity")] = MusicIdentity::toMap(MusicIdentity::fromMap(m));
        snapshot.append(m);
    }

    // Video entries — synced AFTER the album forge (mac phase order).
    // B3: re-dedup against the CURRENTLY connected device — the queue
    // may have been built against a different Zune (dedup at queue
    // time checked that one, not this one).
    const QSet<QString> liveVideoKeys =
        (m_device && m_device->connected())
            ? VideoBrowserModel::deviceVideoKeys(m_device->videosList())
            : QSet<QString>();
    m_videoEntries.clear();
    for (const SyncQueueEntry &e : m_queue.entries()) {
        if (e.type != QLatin1String("video") || !eligible(e))
            continue;
        if (!liveVideoKeys.isEmpty()) {
            bool onDev = false;
            if (!e.videoSeries.isEmpty() && e.videoEpisode > 0)
                onDev = liveVideoKeys.contains(VideoBrowserModel::episodeKey(
                    e.videoSeries, e.videoSeason, e.videoEpisode));
            if (!onDev && e.videoSeries.isEmpty() && e.videoCategory != QLatin1String("tv"))
                onDev = liveVideoKeys.contains(
                    VideoNaming::normalizeSeriesName(VideoIdentity::fileStem(e.title)).toLower());
            if (onDev) {
                m_queue.setStatus(e.entryId, QStringLiteral("skipped"),
                                  QStringLiteral("already on device"));
                continue;
            }
        }
        if (e.status == QLatin1String("failed"))
            m_queue.setStatus(e.entryId, QStringLiteral("pending"));
        QVariantMap m;
        m[QStringLiteral("entryId")] = e.entryId;
        m[QStringLiteral("filepath")] = e.filepath;
        m[QStringLiteral("title")] = e.title;
        m[QStringLiteral("series")] = e.videoSeries;
        m[QStringLiteral("season")] = e.videoSeason;
        m[QStringLiteral("episode")] = e.videoEpisode;
        m[QStringLiteral("description")] = e.videoDescription;
        m[QStringLiteral("posterPath")] = e.videoPosterPath;
        m[QStringLiteral("category")] = e.videoCategory;
        m_videoEntries.append(m);
    }

    // Photo entries — synced between the forge and video phases (mac
    // phase 3). Dedup against device photo NAMES at snapshot time.
    m_photoEntries.clear();
    {
        QSet<QString> deviceStems;
        if (m_device)
            for (const QVariant &v : m_device->photosList())
                deviceStems.insert(DeviceService::photoStem(
                    v.toMap().value(QStringLiteral("name")).toString()));
        for (const SyncQueueEntry &e : m_queue.entries()) {
            if (e.type != QLatin1String("photo") || !eligible(e))
                continue;
            if (e.status == QLatin1String("failed"))
                m_queue.setStatus(e.entryId, QStringLiteral("pending"));
            // STEM match — the device stores the armed .jpg, so
            // "foo.png" must dedup against "foo.jpg".
            if (deviceStems.contains(DeviceService::photoStem(e.title))) {
                m_queue.setStatus(e.entryId, QStringLiteral("skipped"),
                                  QStringLiteral("already on device"));
                continue;
            }
            QVariantMap m;
            m[QStringLiteral("entryId")] = e.entryId;
            m[QStringLiteral("filepath")] = e.filepath;
            m[QStringLiteral("title")] = e.title;
            m[QStringLiteral("album")] = e.album;
            m_photoEntries.append(m);
        }
    }

    QVector<QVariantMap> podcasts;
    for (const auto &entry : m_queue.entries()) {
        if ((entry.type != "podcast" && entry.type != "audiobook") || !eligible(entry)) continue;
        auto row = entry.type == "audiobook" ? entry.audiobook : entry.podcast;
        row["entryId"] = entry.entryId;
        row["type"] = entry.type;
        row["filepath"] = entry.filepath;
        if (entry.status == "failed") m_queue.setStatus(entry.entryId, "pending");
        podcasts.append(row);
    }

    // Playlist-only syncs are legit: every member may already live on
    // the device — the forge itself is the whole job. (Without this a
    // queue of bare playlists made "sync now" silently do nothing.)
    bool anyPlaylists = false;
    for (const SyncQueueEntry &e : m_queue.entries())
        if (e.type == QLatin1String("playlist") && eligible(e)) {
            anyPlaylists = true;
            break;
        }

    if (snapshot.isEmpty() && m_videoEntries.isEmpty()
        && m_photoEntries.isEmpty() && podcasts.isEmpty() && !anyPlaylists
        && !(m_cleanupCandidates && QSettings().value("podcastAutoCleanup", false).toBool())
        && m_device->albumRepairHint() == 0 && m_hdRepairWaiting == 0 && m_hdPicturesWaiting == 0)
        return;

    // iTunes-style canonicalization BEFORE anything leaves the queue.
    m_entries = canonicalizeAlbumArtists(snapshot);

    // Device dedup with the CANONICAL artist (mac order).
    const auto existing = deviceDedupIndex();
    m_sentTrackIds.clear();
    m_sentTrackIdentities.clear();
    QVariantList sourceBatch;
    for (const auto &entry : m_entries) sourceBatch.append(entry);
    const auto sourceIdentities = musicIndex(sourceBatch);
    for (QVariantMap &e : m_entries) {
        const auto match = existing.resolve(MusicIdentity::fromMap(e), identityPeers(e, sourceIdentities));
        if (match.matched()) {
            e[QStringLiteral("skip")] = true;
            m_sentTrackIds.insert(e.value(QStringLiteral("filepath")).toString(), quint32(match.itemId));
            m_sentTrackIdentities.insert(e.value(QStringLiteral("filepath")).toString(),
                                        MusicIdentity::fromMap(e.value("sourceIdentity").toMap()));
            m_queue.setStatus(e.value(QStringLiteral("entryId")).toString(),
                              QStringLiteral("skipped"),
                              QStringLiteral("already on device"));
            fprintf(stderr, "[sync] step=dedup-skip title=%s\n",
                    qPrintable(e.value(QStringLiteral("title")).toString()));
        } else if (match.kind == MusicIdentity::MatchKind::Ambiguous) {
            e[QStringLiteral("skip")] = true;
            m_queue.setStatus(e.value(QStringLiteral("entryId")).toString(),
                              QStringLiteral("failed"),
                              QStringLiteral("Device track identity is ambiguous; no transfer attempted."));
        }
    }

    m_sendDeviceSerial = m_device->deviceSerial();
    m_sendDeviceGeneration = m_device->spokenGeneration();
    m_podcastsRemoved = 0;
    m_cleanupWarning.clear();
    m_entries += podcasts; // Never canonicalize/deduplicate podcasts as music.
    m_isSyncing = true;
    m_syncCompleted = false;
    m_cancelled = false;
    m_bookSourceCopies.clear();
    m_bookPreparationCancel = std::make_shared<std::atomic_bool>(false);
    m_syncStartMs = QDateTime::currentMSecsSinceEpoch();
    zuuned_transcode_clear_abort();   // stale cancel must not kill this run
    // GPU decode policy for this run (Settings → Device acceleration
    // pills → libav_transcode mode: 0 sw · 1 auto · 2 NVDEC · 3 VAAPI).
    // Legacy bool hwDecode=false still counts as "cpu".
    {
        QSettings st;
        const QString accel = st.value(
            QStringLiteral("transcodeAccel"),
            st.value(QStringLiteral("hwDecode"), true).toBool()
                ? QStringLiteral("auto") : QStringLiteral("cpu")).toString();
        int mode = 1;
        if (accel == QLatin1String("cpu"))        mode = 0;
        else if (accel == QLatin1String("nvenc")) mode = 2;
        else if (accel == QLatin1String("amd"))   mode = 3;
        zuuned_transcode_set_hw_decode(mode);
    }
    m_totalCount = m_entries.size() + m_videoEntries.size()
                   + m_photoEntries.size();
    // The album step's share of the bar, in songs: one per album and per
    // artist, and on an HD a dozen per artist for its picture session.
    {
        QSet<QString> albums, artists;
        for (const auto &e : std::as_const(m_entries)) {
            if (e.value(QStringLiteral("skip")).toBool()
                || e.value(QStringLiteral("type"), QStringLiteral("track")).toString() != QLatin1String("track"))
                continue;
            QString artist = e.value(QStringLiteral("albumartist")).toString();
            if (artist.isEmpty()) artist = e.value(QStringLiteral("artist")).toString();
            artists.insert(artist.toLower());
            albums.insert((artist + QLatin1Char('\t') + e.value(QStringLiteral("album")).toString()).toLower());
        }
        const int perArtist = m_device->deviceFamily() == 0x06 ? DeviceWorker::kSessionUnits : 1;
        m_albumWeight = qMax(1, int(albums.size() + artists.size() * perArtist));
    }
    m_forgeBanked = false;
    m_stopReason.clear();
    m_sendFailuresInRow = 0;
    m_photoPos = -1;
    m_inPhotoPhase = false;
    m_currentIndex = 0;
    m_completedCount = 0;
    m_currentFraction = 0;
    m_forging = false;
    m_forgeFraction = 0;
    m_inVideoPhase = false;
    m_preparedBuf.clear();
    m_activePrepares = 0;
    m_nextPrepareIdx = 0;
    m_nextSendIdx = 0;
    m_videoSending = false;
    m_currentSendPath.clear();
    m_videoProfile = resolveVideoProfile();
    m_buckets.clear();
    m_forgeRunToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_artworkProgress.clear();
    m_hdArtworkWaiting = false;
    m_hdArtworkPreparationFinished = false;
    m_hdArtworkPending.clear();
    m_hdArtworkPreparationErrors.clear();
    m_hdArtworkSnapshots.clear();
    m_queue.clearArtistCompletions();
    m_hdArtworkResults.clear();
    m_hdArtworkWarnings.clear();
    m_hdRepairResults.clear();
    if (m_hdReviewState == "reading") closeHdArtistRepairReview();
    // Songs an earlier, stopped sync left without an album get theirs at this
    // sync's album step. Read-only and queued ahead of every send, so it
    // never sees this sync's own uploads.
    m_repairBuckets.clear();
    m_repairMerged = false;
    m_repairTracks = 0;
    m_repairUnrecorded = 0;
    m_journalledThisRun.clear();
    m_repairError.clear();
    m_orphanWaiting = false;
    // Windows opens the trusted sync session (0xD217 twice, ZMDB, a fresh
    // 0x9214) before every sync and closes it after the last transfer
    // (DeviceService::onFinalizeDone). Queued ahead of all other sync work.
    emit workerOpenVault();
    // Only a wired worker answers; without one the album step must not wait.
    m_orphanScanPending = isSignalConnected(QMetaMethod::fromSignal(&SyncEngine::workerFindOrphanTracks));
    if (m_orphanScanPending)
        emit workerFindOrphanTracks(m_forgeRunToken, m_sendDeviceSerial, m_sendDeviceGeneration);
    // Pin the saved revision, IDs and expected content hashes now. Immutable
    // files are read/verified by the worker; edits during this sync apply next
    // time and cannot change an in-flight catalog.
    if (m_library && m_device->deviceFamily() == 0x06) for (const auto &entry : std::as_const(m_entries)) {
        if (entry.value("skip").toBool()
            || entry.value("type", "track").toString() != QLatin1String("track")) continue;
        QString artist = entry.value("albumartist").toString();
        if (artist.isEmpty()) artist = entry.value("artist").toString();
        if (artist.isEmpty() || m_hdArtworkSnapshots.contains(artist)) continue;
        m_hdArtworkSnapshots.insert(artist, m_library->hdArtistArtwork(artist));
        // Restored queues also get discovery before the audio transfer phase.
        if (m_hdArtworkSnapshots.value(artist).isEmpty() && m_library->hdArtistArtworkEnabled(artist))
            m_library->requestHdArtistArtwork(artist);
    }
    m_lastError.clear();
    m_entryPos = -1;
    // A sync runs for hours: idle suspend would cut USB in the middle of a send.
    m_sleepFallback.stop();
    m_sleepUntilSever = false;
    if (m_sleep) m_sleep->acquire();
    emit syncStateChanged();
    emit progressChanged();

    beginPodcastCleanup();
}

bool SyncEngine::cleanupDeviceCurrent() const {
    return m_device && m_device->connected() && m_device->deviceSerial() == m_cleanupSerial
        && m_device->spokenGeneration() == m_cleanupGeneration;
}

void SyncEngine::beginPodcastCleanup() {
    if (!m_cleanupCandidates || !QSettings().value("podcastAutoCleanup", false).toBool()) {
        fprintf(stderr, "[sync] podcast cleanup skipped: %s\n", m_cleanupCandidates ? "disabled in settings" : "service unavailable");
        advance();
        return;
    }
    const auto candidates = podcastCleanupCandidatesForSession();
    fprintf(stderr, "[sync] podcast cleanup enabled: %lld local candidates\n", static_cast<long long>(candidates.size()));
    if (candidates.isEmpty()) { advance(); return; }
    // Refresh persisted queue decisions from current local history. A previous
    // run may have removed the device copy before the queue was saved.
    const auto serial = m_device->deviceSerial();
    for (auto &entry : m_entries) {
        if (entry.value("type") != "podcast") continue;
        for (const auto &value : candidates) {
            const auto row = value.toMap();
            if (entry.value("feedUrl") == row.value("feedUrl")
                && entry.value("sourceUrl") == row.value("sourceUrl")
                && row.value("devicePlayedSerials").toMap().value(serial).toBool()) {
                entry["skip"] = true;
                m_queue.setStatus(entry.value("entryId").toString(), "skipped", "played on this Zune");
                break;
            }
        }
    }
    m_cleanupToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_cleanupSerial = m_device->deviceSerial();
    m_cleanupGeneration = m_device->spokenGeneration();
    m_cleanupStage = "inspect";
    m_cleanupRows.clear();
    m_syncPhase = "checking podcasts";
    m_currentName = "Checking played podcasts";
    emit progressChanged();
    emit inspectPodcastCleanup(m_cleanupGeneration, m_cleanupToken, m_cleanupSerial, candidates);
}

void SyncEngine::settlePodcastRemovalRows() {
    for (const auto &entry : m_queue.entries()) {
        if (entry.type != "podcast-removal") continue;
        if (entry.status == "removing")
            m_queue.setStatus(entry.entryId, "removal-unconfirmed", "Removal not confirmed; refresh the Zune");
        else if (entry.status == "pending-removal")
            m_queue.setStatus(entry.entryId, "not-removed", m_cancelled
                ? "Not removed (sync cancelled)" : "Not removed");
    }
}

void SyncEngine::endPodcastCleanup(const QString &error) {
    const bool current = cleanupDeviceCurrent();
    settlePodcastRemovalRows();
    m_cleanupToken.clear();
    m_cleanupStage.clear();
    m_cleanupRows.clear();
    if (!error.isEmpty()) {
        m_cleanupWarning = QStringLiteral("Podcast cleanup: %1").arg(error);
        m_lastError = m_cleanupWarning;
        emit podcastQueueNotice(m_cleanupWarning);
    }
    if (m_cancelled || !current) { finishSync(false); return; }
    m_syncPhase.clear();
    advance();
}

void SyncEngine::onPodcastCleanupInspected(quint64 generation, const QString &token,
        const QString &serial, const QVariantList &rows, const QString &error) {
    if (!m_isSyncing || token.isEmpty() || token != m_cleanupToken || serial != m_cleanupSerial
        || generation != m_cleanupGeneration || m_cleanupStage != "inspect") return;
    if (m_cancelled || !cleanupDeviceCurrent() || !error.isEmpty() || rows.isEmpty()) {
        endPodcastCleanup(error); return;
    }
    QSet<quint32> ids;
    for (const auto &value : rows) {
        const auto id = value.toMap().value("itemId").toUInt();
        if (!id || id == 0xffffffffu || ids.contains(id)) {
            endPodcastCleanup("Invalid cleanup identities. Nothing was removed.");
            return;
        }
        ids.insert(id);
    }
    m_cleanupRows = rows;
    fprintf(stderr, "[sync] podcast cleanup: %lld confirmed completed episodes eligible for removal\n", static_cast<long long>(rows.size()));
    m_queue.beginBatch();
    for (const auto &value : rows) {
        const auto row = value.toMap();
        m_cleanupQueueEntries.insert(row.value("itemId").toUInt(), m_queue.addPodcastRemoval(row));
    }
    m_queue.endBatch();
    m_cleanupStage = "persist";
    m_currentName = "Saving podcast listening history";
    emit progressChanged();
    emit recordDevicePlayed(token, serial, rows);
}

void SyncEngine::onDevicePlayedRecorded(const QString &token, const QString &serial,
        const QVariantList &rows, const QString &error) {
    if (!m_isSyncing || token.isEmpty() || token != m_cleanupToken || serial != m_cleanupSerial
        || m_cleanupStage != "persist") return;
    if (m_cancelled || !cleanupDeviceCurrent() || !error.isEmpty()) { endPodcastCleanup(error); return; }
    if (rows != m_cleanupRows) {
        endPodcastCleanup(QStringLiteral("Listening history acknowledgement changed. Nothing was removed."));
        return;
    }
    // A played episode already in the transfer queue must not be re-created
    // immediately after cleanup. Audiobooks and protected episodes are separate.
    for (auto &entry : m_entries) {
        if (entry.value("type") != "podcast") continue;
        for (const auto &value : rows) {
            const auto row = value.toMap();
            if (entry.value("feedUrl") == row.value("feedUrl")
                && entry.value("sourceUrl") == row.value("sourceUrl")) {
                entry["skip"] = true;
                m_queue.setStatus(entry.value("entryId").toString(), "skipped", "played on this Zune");
                break;
            }
        }
    }
    m_cleanupStage = "purge";
    m_syncPhase = "removing played podcasts";
    m_currentName = "Removing played podcasts from the Zune";
    emit progressChanged();
    emit purgePlayedPodcasts(m_cleanupGeneration, token, serial, rows);
}

void SyncEngine::onPodcastCleanupProgress(quint64 generation, const QString &token,
        const QString &serial, quint32 itemId, bool removed) {
    if (!m_isSyncing || token.isEmpty() || token != m_cleanupToken || serial != m_cleanupSerial
        || generation != m_cleanupGeneration || m_cleanupStage != "purge"
        || !cleanupDeviceCurrent() || !m_cleanupQueueEntries.contains(itemId)) return;
    const auto entry = m_cleanupQueueEntries.value(itemId);
    if (removed) {
        m_cleanupConfirmed.insert(itemId);
        m_queue.setStatus(entry, "removed", "Removed from Zune");
        m_queue.setProgress(entry, 1);
    } else if (!m_cleanupConfirmed.contains(itemId)) {
        m_queue.setStatus(entry, "removing", "Removing from Zune");
    }
}

void SyncEngine::onPlayedPodcastsPurged(quint64 generation, const QString &token,
        const QString &serial, const QVariantList &rows, const QString &error) {
    if (!m_isSyncing || token.isEmpty() || token != m_cleanupToken || serial != m_cleanupSerial
        || generation != m_cleanupGeneration || m_cleanupStage != "purge") return;
    QSet<quint32> seen;
    for (const auto &value : rows) {
        const auto id = value.toMap().value("itemId").toUInt();
        if (!id || seen.contains(id) || !m_cleanupRows.contains(value)) {
            endPodcastCleanup(QStringLiteral("Unexpected cleanup result. Refresh the device before retrying."));
            return;
        }
        seen.insert(id);
    }
    for (const auto &value : rows) {
        const auto id = value.toMap().value("itemId").toUInt();
        m_cleanupConfirmed.insert(id);
        m_queue.setStatus(m_cleanupQueueEntries.value(id), "removed", "Removed from Zune");
        m_queue.setProgress(m_cleanupQueueEntries.value(id), 1);
    }
    if (m_device) m_device->applyPodcastCleanup(generation, serial, rows);
    m_podcastsRemoved += rows.size();
    endPodcastCleanup(error);
}

void SyncEngine::advance() {
    if (m_cancelled) {
        finishSync(false);
        return;
    }

    // Next non-skipped entry.
    while (true) {
        m_entryPos++;
        if (m_entryPos >= m_entries.size()) {
            beginForge();
            return;
        }
        if (m_entries[m_entryPos].value(QStringLiteral("skip")).toBool()) {
            m_completedCount++;
            continue;
        }
        break;
    }
    prepareEntry(m_entryPos);
}

void SyncEngine::prepareEntry(int idx) {
    const QVariantMap e = m_entries[idx];
    m_currentEntryId = e.value(QStringLiteral("entryId")).toString();
    m_currentName = e.value(QStringLiteral("title")).toString();
    m_currentIndex = idx + 1;
    m_currentFraction = 0;
    cleanupCurrentTemp(QString());   // a temp a previous entry left is ours to remove
    m_currentTranscoded = false;
    emit progressChanged();

    if ((e.value("type")=="podcast" || e.value("type")=="audiobook") && e.value("needsPreparation").toBool()) {
        m_spokenPreparationToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_spokenPreparationSerial = m_device ? m_device->deviceSerial() : QString();
        m_syncPhase = e.value("type")=="podcast" && e.value("filepath").toString().isEmpty() ? "downloading" : "preparing";
        m_queue.setStatus(m_currentEntryId, "preparing");
        emit progressChanged();
        emit prepareSpokenTransfer(m_spokenPreparationToken, e);
        return;
    }
    const QString filepath = e.value(QStringLiteral("filepath")).toString();
    QString aartist = e.value(QStringLiteral("albumartist")).toString();
    if (aartist.isEmpty())
        aartist = e.value(QStringLiteral("artist")).toString();

    const QString entryId = m_currentEntryId;
    const bool podcast = e.value("type") == "podcast" || e.value("type") == "audiobook";
    const bool podcastMp3 = e.value("codec") == "mp3";
    const QString bookHash = e.value("type") == "audiobook" ? e.value("sourceHash").toString() : QString();
    const bool chapter = e.value("type") == "audiobook" && e.contains("rangeStartMs");
    const qint64 rangeStart = e.value("rangeStartMs").toLongLong();
    const qint64 rangeEnd = e.value("rangeEndMs").toLongLong();
    if (e.value("type") == "audiobook" &&
        (!QRegularExpression("^[0-9a-f]{64}$").match(bookHash).hasMatch() ||
         e.contains("rangeStartMs") != e.contains("rangeEndMs") ||
         (chapter && (rangeStart < 0 || rangeEnd <= rangeStart ||
                      rangeEnd > e.value("sourceDurationMs").toLongLong() ||
                      rangeEnd-rangeStart != e.value("durationMs").toLongLong())))) {
        onPrepareFinished(entryId, {}, false, "Invalid saved audiobook preparation. Remove it and add the whole book again.");
        return;
    }
    auto sourceCopy = chapter ? m_bookSourceCopies.value(bookHash) : std::shared_ptr<QTemporaryFile>();
    const auto copyCancelled = m_bookPreparationCancel;
    const int discNumber = e.value(QStringLiteral("discNumber")).toInt();
    const qint64 durationMs = e.value(QStringLiteral("durationMs")).toLongLong();
    QPointer<SyncEngine> self(this);

    // Sniff + retag/transcode off the UI thread (file IO can be network).
    auto discard = QtConcurrent::run([self, entryId, filepath, aartist, discNumber, durationMs, podcast, podcastMp3, bookHash, chapter, rangeStart, rangeEnd, sourceCopy, copyCancelled]() mutable {
        QString inputPath = filepath;
        QString snapshot;
        if (!bookHash.isEmpty()) {
            if (!sourceCopy) {
                sourceCopy = std::make_shared<QTemporaryFile>(QDir::tempPath() + "/zuuned-book-XXXXXX.audio");
                QFile source(filepath);
                QCryptographicHash hash(QCryptographicHash::Sha256);
                const QStorageInfo temporaryStorage(QDir::tempPath());
                bool ok = source.size() > 0 && source.open(QIODevice::ReadOnly) && sourceCopy->open();
                if (temporaryStorage.isValid() && temporaryStorage.bytesAvailable() < source.size() + 16LL*1024*1024) ok = false;
                while (ok && !source.atEnd()) {
                    if (copyCancelled->load()) { ok = false; break; }
                    const auto bytes = source.read(1024*1024);
                    ok = source.error()==QFile::NoError && sourceCopy->write(bytes)==bytes.size();
                    hash.addData(bytes);
                }
                ok = ok && !copyCancelled->load() && QString::fromLatin1(hash.result().toHex())==bookHash && sourceCopy->flush();
                if (!ok) {
                    if (self) QMetaObject::invokeMethod(self.data(), [self,entryId] {
                        if(self) self->onPrepareFinished(entryId,QString(),false,"Audiobook preparation stopped: the source changed, copying was cancelled, or temporary storage is unavailable. Add the book again.");
                    },Qt::QueuedConnection);
                    return;
                }
                sourceCopy->close();
            }
            snapshot = sourceCopy->fileName(); inputPath = snapshot;
        }
        // A damaged song never syncs, even from a queue saved before the
        // library knew: FFmpeg would decode it from its first readable frame
        // and the Zune would get a song without its start.
        if (!podcast) {
            const QString damage = AudioHeader::damageReason(filepath, durationMs);
            if (!damage.isEmpty()) {
                if (self) QMetaObject::invokeMethod(self.data(), [self, entryId, damage] {
                    if (self) self->onPrepareFinished(entryId, QString(), false, damage);
                }, Qt::QueuedConnection);
                return;
            }
        }
        const bool mpeg = !chapter && (podcast ? podcastMp3 : sniffIsMp3(filepath));
        // W2: MPEG retag is near-instant ("sending"); anything else
        // transcodes ("transcoding" — the slow, freeze-looking half).
        if (self)
            QMetaObject::invokeMethod(self.data(), [self, mpeg] {
                if (self) { self->m_syncPhase = mpeg
                    ? QStringLiteral("sending") : QStringLiteral("transcoding");
                    emit self->progressChanged(); }
            }, Qt::QueuedConnection);
        QString prepared;
        QString error;
        bool transcoded = false;

        if (mpeg && podcast) {
            prepared = inputPath; // Immutable book snapshot or original podcast download.
        } else if (mpeg) {
            // ID3v2.3 retag; TPE1 ← albumartist. nil → send original
            // with its own tags (mac behavior).
            char *p = zuuned_retag_mp3_with_disc(filepath.toUtf8().constData(),
                                       aartist.isEmpty()
                                           ? nullptr
                                           : aartist.toUtf8().constData(), discNumber);
            if (p) {
                prepared = QString::fromUtf8(p);
                free(p);
                fprintf(stderr, "[sync] retagged to ID3v2.3: %s\n",
                        qPrintable(filepath));
            } else {
                if (discNumber > 0) {
                    error = QStringLiteral("Could not prepare the requested disc tag; original file was not sent.");
                } else {
                    prepared = filepath;
                    fprintf(stderr, "[sync] retag returned nil — sending original tags: %s\n",
                            qPrintable(filepath));
                }
            }
        } else {
            transcoded = true;
            if (self)
                QMetaObject::invokeMethod(self.data(), [self, entryId] {
                    if (self)
                        self->m_queue.setStatus(entryId,
                                                QStringLiteral("transcoding"));
                }, Qt::QueuedConnection);

            struct Ctx {
                QPointer<SyncEngine> engine;
                QString entryId;
                float last = -1;
            } ctx{self, entryId, -1};
            auto cb = [](float fraction, void *userdata) {
                auto *c = static_cast<Ctx *>(userdata);
                if (fraction - c->last < 0.01f)
                    return;   // 1% steps — queued-signal hygiene
                c->last = fraction;
                if (c->engine) {
                    const QString id = c->entryId;
                    const double f = fraction;
                    QMetaObject::invokeMethod(c->engine.data(),
                        [eng = c->engine, id, f] {
                            if (eng)
                                eng->onTranscodeProgress(id, f);
                        }, Qt::QueuedConnection);
                }
            };
            char *p = chapter
                ? zuuned_transcode_audio_range(inputPath.toUtf8().constData(), rangeStart, rangeEnd, cb, &ctx)
                : zuuned_transcode_audio_with_disc(inputPath.toUtf8().constData(),
                                             aartist.isEmpty()
                                                 ? nullptr
                                                 : aartist.toUtf8().constData(),
                                             discNumber, cb, &ctx);
            if (p) {
                prepared = QString::fromUtf8(p);
                free(p);
            } else {
                error = QStringLiteral("transcode failed");
            }
        }

        // Keep generated output owned even if QObject destruction discards the
        // queued completion. Transfer ownership only when the engine accepts it.
        auto preparedOwner = std::shared_ptr<QString>(new QString(prepared != filepath ? prepared : QString()),
            [](QString *path) { if (!path->isEmpty()) QFile::remove(*path); delete path; });
        // Chapter source copies are shared across ranges; an unchaptered MP3
        // snapshot itself becomes the prepared output under the guard above.
        if (!chapter && sourceCopy && prepared == snapshot) sourceCopy->setAutoRemove(false);
        if (self)
            QMetaObject::invokeMethod(self.data(),
                [self, entryId, prepared, transcoded, error, sourceCopy, chapter, bookHash, copyCancelled, preparedOwner] {
                    if (!self || !self->m_isSyncing || self->m_currentEntryId != entryId) return;
                    if (chapter && sourceCopy && error.isEmpty() && !copyCancelled->load())
                        self->m_bookSourceCopies.insert(bookHash, sourceCopy);
                    self->onPrepareFinished(entryId, prepared, transcoded, error);
                    preparedOwner->clear(); // engine now owns output or already removed it
                }, Qt::QueuedConnection);
    });
    Q_UNUSED(discard);
}

void SyncEngine::onSpokenPrepared(const QString &token, const QVariantList &items, const QString &failure) {
    if (token.isEmpty() || token != m_spokenPreparationToken || !m_isSyncing || m_entryPos < 0) return;
    m_spokenPreparationToken.clear();
    const auto current = m_entries[m_entryPos];
    if (m_cancelled || !m_device || !m_device->connected() || m_device->deviceSerial() != m_spokenPreparationSerial) {
        m_cancelled = true;
        onPrepareFinished(m_currentEntryId, {}, false, "Device disconnected during preparation.");
        return;
    }
    const bool book = current.value("type") == "audiobook";
    auto sameGroup = [&](const QVariantMap &row) {
        return book ? row.value("type")=="audiobook" && row.value("bookId")==current.value("bookId")
                    : row.value("entryId")==current.value("entryId");
    };
    QString error = failure;
    QMap<QString,QVariantMap> byIdentity;
    for (const auto &item : items) {
        const auto row = item.toMap();
        const auto identity = row.value("identity").toString();
        if (identity.isEmpty() || byIdentity.contains(identity) || row.value("needsPreparation").toBool()) {
            error = "Prepared spoken identities are incomplete or ambiguous."; break;
        }
        byIdentity.insert(identity,row);
    }
    QMap<int,QVariantMap> replacements;
    qint64 required = 0, reserved = 0;
    const auto queued = m_queue.entries();
    for (int i=m_entryPos;error.isEmpty() && i<m_entries.size();++i) {
        const auto before = m_entries[i];
        if (!sameGroup(before) || !before.value("needsPreparation").toBool()) continue;
        auto row = byIdentity.value(before.value("identity").toString());
        bool matches = !row.isEmpty() && row.value("type")==before.value("type") &&
                       !row.value("filepath").toString().isEmpty();
        const QStringList keys = book
            ? QStringList{"spokenId","bookId","identity","title","album","artist","filepath","sourceBytes","sourceMtime","partNumber","durationMs","rangeStartMs","rangeEndMs","sourceDurationMs"}
            : QStringList{"spokenId","identity","feedUrl","sourceUrl"};
        for (const auto &key : keys) matches = matches && row.value(key)==before.value(key);
        if (book) matches = matches && QRegularExpression("^[0-9a-f]{64}$").match(row.value("bookKey").toString()).hasMatch() &&
                              QRegularExpression("^[0-9a-f]{64}$").match(row.value("sourceHash").toString()).hasMatch();
        if (!matches) { error="The queued book or episode changed. Remove it and add it again."; break; }
        row["entryId"] = before.value("entryId");
        // Podcast display/custom art choices remain the queued choices; download
        // fills only media details, not a silent metadata edit.
        if (!book) for (const auto &key : {"title","album","artist","posterPath"})
            if (!before.value(key).toString().isEmpty()) row[key] = before.value(key);
        required += estimateTrackBytes(row.value("durationMs").toInt(), row.value("sourceBytes").toLongLong());
        for (const auto &entry : queued)
            if (entry.entryId==row.value("entryId").toString() && (entry.status=="pending" || entry.status=="failed")) reserved += entry.estimatedBytes;
        replacements.insert(i,row);
    }
    if (error.isEmpty() && (replacements.isEmpty() || !replacements.contains(m_entryPos)))
        error = "No matching spoken audio was prepared.";
    if (error.isEmpty() && required > capacityBudget() + reserved)
        error = "The complete book or episode no longer fits on the Zune. Free space and retry.";
    if (!error.isEmpty()) {
        for (int i=m_entryPos;i<m_entries.size();++i) if (sameGroup(m_entries[i])) {
            m_entries[i]["skip"] = true;
            m_queue.setStatus(m_entries[i].value("entryId").toString(), "failed", error);
        }
        onPrepareFinished(m_currentEntryId, {}, false, error);
        return;
    }
    for (auto it=replacements.cbegin();it!=replacements.cend();++it) {
        m_entries[it.key()] = it.value();
        m_queue.updateSpokenPayload(it.value().value("entryId").toString(), it.value(),
            estimateTrackBytes(it.value().value("durationMs").toInt(), it.value().value("sourceBytes").toLongLong()));
    }
    prepareEntry(m_entryPos);
}

void SyncEngine::onTranscodeProgress(const QString &entryId, double frac) {
    if (!m_isSyncing)
        return;
    if (m_inVideoPhase) {
        // Pipelined: several transcodes run at once — each updates ITS
        // row only (transcode = first half; send completion = 1.0).
        m_queue.setProgress(entryId, frac * 0.5);
        return;
    }
    if (entryId != m_currentEntryId)
        return;
    m_currentFraction = frac * 0.5;   // transcode occupies the first half
    m_queue.setProgress(entryId, m_currentFraction);
    emit progressChanged();
}

void SyncEngine::onPrepareFinished(const QString &entryId,
                                   const QString &preparedPath,
                                   bool transcoded, const QString &error) {
    if (entryId != m_currentEntryId || !m_isSyncing)
        return;   // stale (cancelled sync restarted, etc.)

    const QVariantMap &e = m_entries[m_entryPos];
    const QString original = e.value(QStringLiteral("filepath")).toString();

    if (m_cancelled) {
        if (!preparedPath.isEmpty() && preparedPath != original)
            QFile::remove(preparedPath);
        markEntryTerminal(entryId, QStringLiteral("failed"),
                          QStringLiteral("cancelled"));
        finishSync(false);
        return;
    }

    if (!error.isEmpty()) {
        markEntryTerminal(entryId, QStringLiteral("failed"), error);
        m_spacing.start();
        return;
    }

    m_currentTranscoded = transcoded;
    m_currentTempPath = (preparedPath != original) ? preparedPath : QString();

    if (e.value("type") == "podcast" || e.value("type") == "audiobook") {
        if (QFileInfo(preparedPath).size() <= 0 || QFileInfo(preparedPath).size() > 512LL * 1024 * 1024) {
            cleanupCurrentTemp(original);
            markEntryTerminal(entryId, "failed", "Prepared spoken audio exceeds the 512 MiB per-part limit.");
            m_spacing.start(); return;
        }
        if (!markInflight(e.value("type").toString(), e)) {
            cleanupCurrentTemp(original);
            markEntryTerminal(entryId, "failed", "Cannot save spoken transfer recovery information.");
            finishSync(false); return;
        }
        m_queue.setStatus(entryId, "syncing");
        m_syncPhase = "sending";
        emit workerSyncNotify(m_currentName, m_entryPos, m_totalCount);
        if (e.value("type") == "audiobook") emit workerSendAudiobook(entryId, preparedPath, e);
        else emit workerSendPodcast(entryId, preparedPath, e);
        return;
    }

    QString aartist = e.value(QStringLiteral("albumartist")).toString();
    if (aartist.isEmpty())
        aartist = e.value(QStringLiteral("artist")).toString();

    // [sync-canon] pre-send snapshot — confirms the canonical artist
    // reaches the MTP layer (mac trace).
    fprintf(stderr, "[sync-canon] sendTrack artist='%s' title='%s' album='%s' file='%s'\n",
            qPrintable(aartist), qPrintable(m_currentName),
            qPrintable(e.value(QStringLiteral("album")).toString()),
            qPrintable(QFileInfo(preparedPath).fileName()));

    m_queue.setStatus(entryId, QStringLiteral("syncing"));
    // Device-side sync display (0x922A) — name + batch position
    emit workerSyncNotify(m_currentName, m_entryPos, m_totalCount);
    m_syncPhase = QStringLiteral("sending");   // W2
    auto recoveryIdentity = e;
    recoveryIdentity.insert(QStringLiteral("artist"), aartist);
    if (!markInflight(QStringLiteral("music"), recoveryIdentity)) {
        m_lastError = QStringLiteral("Could not save transfer recovery information. Nothing was sent.");
        markEntryTerminal(entryId, QStringLiteral("failed"), m_lastError);
        finishSync(false);
        return;
    }
    emit workerSendTrack(entryId, preparedPath, m_currentName, aartist,
                         e.value(QStringLiteral("album")).toString(),
                         e.value(QStringLiteral("genre")).toString(),
                         e.value(QStringLiteral("trackNumber")).toInt(),
                         e.value(QStringLiteral("durationMs")).toInt());
}

void SyncEngine::onSendProgress(const QString &entryId, double frac) {
    if (entryId != m_currentEntryId || !m_isSyncing)
        return;
    m_currentFraction = m_currentTranscoded ? 0.5 + frac * 0.5 : frac;
    m_queue.setProgress(entryId, m_currentFraction);
    emit progressChanged();
}

void SyncEngine::cleanupCurrentTemp(const QString &) {
    if (!m_currentTempPath.isEmpty()) {
        QFile::remove(m_currentTempPath);
        m_currentTempPath.clear();
    }
}

void SyncEngine::onSendDone(const QString &entryId, bool ok, quint32 itemId,
                            const QString &autopsyName, const QString &error, int outcome) {
    if (entryId != m_currentEntryId || !m_isSyncing)
        return;
    if (ok) outcome = DeviceWorker::SendSent;
    else if (outcome < 0) outcome = DeviceWorker::SendUncertain;   // nothing says otherwise
    // Over thousands of songs one refusal is near certain. A song the Zune
    // refused with nothing left behind is marked failed and the sync goes
    // on; the Zune being full, or refusals in a row, stop the sending but
    // the songs already sent still get their albums and the sync ends
    // normally. A possibly incomplete object, a cancel, a dead connection
    // or a missing Zune stop everything, as before. Only a possibly
    // incomplete object keeps the recovery marker (it blocks the next sync
    // until reviewed); libzune reports every other failure with nothing
    // left on the Zune.
    if (outcome == DeviceWorker::SendUncertain) {
        retainFailedInflight(itemId);
        m_cancelled = true;
    } else {
        clearInflight();
        if (outcome == DeviceWorker::SendAborted || outcome == DeviceWorker::SendTransport
            || outcome == DeviceWorker::SendNoDevice)
            m_cancelled = true;
    }

    const QVariantMap &e = m_entries[m_entryPos];
    // Live free-space accounting BEFORE the temp is cleaned up — the
    // device only reports fresh capacity at the next breach.
    if (ok && m_device) {
        const QString sent = m_currentTempPath.isEmpty()
            ? e.value(QStringLiteral("filepath")).toString()
            : m_currentTempPath;
        m_device->noteBytesWritten(QFileInfo(sent).size());
    }
    cleanupCurrentTemp(e.value(QStringLiteral("filepath")).toString());

    // A file that could not be read says nothing about the Zune: it does not
    // count toward the refusals in a row.
    bool localRefusal = false;
    if (ok) {
        // Verify is warning-only inside the worker (mac rule: never
        // delete on readback mismatch) — ok means the file is on device.
        m_queue.setProgress(entryId, 1.0);
        if (m_device && m_device->deviceFamily() == 0x06)
            m_queue.setArtistCompletion(entryId, QStringLiteral("Finishing artist sync"));
        markEntryTerminal(entryId, QStringLiteral("verified"), QString());
        if (itemId != 0) {
            m_sentTrackIds.insert(e.value(QStringLiteral("filepath")).toString(), itemId);
            m_sentTrackIdentities.insert(e.value(QStringLiteral("filepath")).toString(),
                                        MusicIdentity::fromMap(e.value("sourceIdentity").toMap()));
        }

        // Keep the DEVICE model fresh so a second sync in the same
        // session dedups against these tracks (staleness caused a full
        // duplicate re-send on the first hardware gate).
        if (m_device)
            m_device->noteSyncedTrack(
                e.value(QStringLiteral("title")).toString(),
                e.value(QStringLiteral("artist")).toString(),
                e.value(QStringLiteral("album")).toString(), itemId,
                e.value(QStringLiteral("discNumber")).toInt(),
                e.value(QStringLiteral("trackNumber")).toInt(),
                e.value(QStringLiteral("durationMs")).toInt());

        // Bucket for the album/artist forge phase, keyed albumartist\talbum.
        QString art = e.value(QStringLiteral("artist")).toString();
        if (art.isEmpty())
            art = QStringLiteral("Unknown Artist");
        QString alb = e.value(QStringLiteral("album")).toString();
        if (alb.isEmpty())
            alb = QStringLiteral("Unknown Album");
        QString aart = e.value(QStringLiteral("albumartist")).toString();
        if (aart.isEmpty())
            aart = art;

        const QString key = aart + QLatin1Char('\t') + alb;
        QVariantMap &bucket = m_buckets[key];
        if (bucket.isEmpty()) {
            bucket[QStringLiteral("albumartist")] = aart;
            bucket[QStringLiteral("artist")] = art;
            bucket[QStringLiteral("album")] = alb;
            bucket[QStringLiteral("genre")] =
                e.value(QStringLiteral("genre")).toString();
            // Art: canonical (albumartist) cache key first, legacy
            // pre-canonical track-artist key as fallback (mac order).
            QString artPath = m_artCache.cachedArtPath(aart, alb);
            if (artPath.isEmpty())
                artPath = m_artCache.cachedArtPath(
                    e.value(QStringLiteral("origArtist")).toString(), alb);
            bucket[QStringLiteral("artJpegPath")] = artPath;
            bucket[QStringLiteral("trackIds")] = QVariantList{};
        }
        QVariantList ids = bucket[QStringLiteral("trackIds")].toList();
        ids.append(uint(itemId));
        bucket[QStringLiteral("trackIds")] = ids;
        // Until an album holds this song, this record is the only source of
        // its album on an HD (AlbumRepairJournal); a later sync prunes it.
        if (itemId && !AlbumRepairJournal::record(m_sendDeviceSerial, {{"itemId", uint(itemId)},
                {"title", e.value(QStringLiteral("title"))}, {"albumartist", aart}, {"artist", art},
                {"album", alb}, {"genre", e.value(QStringLiteral("genre"))},
                {"trackNumber", e.value(QStringLiteral("trackNumber"))},
                {"discNumber", e.value(QStringLiteral("discNumber"))}}))
            fprintf(stderr, "[sync] could not record song %u for album repair\n", itemId);
        m_journalledThisRun.insert(itemId);
    } else {
        // Refused before anything reached the Zune (missing or changed file):
        // the device's last answer belongs to another command.
        const bool local = outcome == DeviceWorker::SendRefused
            && (error.startsWith(QLatin1String("Cannot ")) || error.startsWith(QLatin1String("File too large")));
        localRefusal = local;
        const QString note = local
            ? QStringLiteral("the file could not be read — it may have moved or changed")
            : outcome == DeviceWorker::SendUncertain
                ? QStringLiteral("may have left a partial song on the Zune; review it before syncing again")
                : humanAutopsy(autopsyName);
        m_lastError = note;
        markEntryTerminal(entryId, QStringLiteral("failed"), note);
    }

    if (m_cancelled) {
        finishSync(false);
        return;
    }
    if (ok) {
        m_sendFailuresInRow = 0;
    } else if (outcome == DeviceWorker::SendStoreFull) {
        stopSendingEarly(QStringLiteral("the zune is full"));
    } else if (!localRefusal && ++m_sendFailuresInRow >= kMaxConsecutiveSendFailures) {
        stopSendingEarly(QStringLiteral("the zune refused %1 songs in a row").arg(m_sendFailuresInRow));
    }
    m_spacing.start();   // 200ms, then advance()
}

void SyncEngine::stopSendingEarly(const QString &reason) {
    m_stopReason = reason;
    fprintf(stderr, "[sync] stopped sending: %s; albums for the songs sent come next\n",
            qPrintable(reason));
    const QString note = QStringLiteral("not sent: %1").arg(reason);
    // Everything after this entry stays queued for the next sync.
    for (int i = m_entryPos + 1; i < m_entries.size(); ++i) {
        if (m_entries[i].value(QStringLiteral("skip")).toBool()) { m_completedCount++; continue; }
        markEntryTerminal(m_entries[i].value(QStringLiteral("entryId")).toString(), QStringLiteral("failed"), note);
    }
    m_entryPos = int(m_entries.size()) - 1;   // advance() goes on to the album step
    // Photos and videos would meet the same Zune: they wait too.
    for (const auto &e : std::as_const(m_photoEntries))
        markEntryTerminal(e.value(QStringLiteral("entryId")).toString(), QStringLiteral("failed"), note);
    for (const auto &e : std::as_const(m_videoEntries))
        markEntryTerminal(e.value(QStringLiteral("entryId")).toString(), QStringLiteral("failed"), note);
    m_photoEntries.clear();
    m_videoEntries.clear();
    m_lastError = QStringLiteral("Sending stopped: %1. The songs sent get their albums; the rest stay in the queue.")
                      .arg(reason);
    emit syncNotice(m_lastError);
    emit progressChanged();
}

void SyncEngine::markEntryTerminal(const QString &entryId,
                                   const QString &status, const QString &note) {
    m_queue.setStatus(entryId, status, note);
    m_completedCount++;
    m_currentFraction = 0;
    emit progressChanged();
}

void SyncEngine::onOrphanTracksFound(const QString &token, const QString &serial, quint64 generation,
                                     const QVariantList &tracks, const QString &error) {
    if (!m_isSyncing || !m_orphanScanPending || token != m_forgeRunToken
        || serial != m_sendDeviceSerial || generation != m_sendDeviceGeneration) return;
    m_orphanScanPending = false;
    m_repairError = error;
    // A device song without an album is rebuilt only from Zuuned's own record
    // of it: on an HD it now reports "Unknown Album" and "Unknown Artist".
    const auto journal = AlbumRepairJournal::load(m_sendDeviceSerial);
    QSet<quint32> needed;
    for (const QVariant &value : tracks) {
        const QVariantMap t = value.toMap();
        const auto entry = AlbumRepairJournal::entryFor(journal, t);
        if (entry.isEmpty()) { ++m_repairUnrecorded; continue; }
        const quint32 id = t.value(QStringLiteral("itemId")).toUInt();
        needed.insert(id);
        QString albumartist = entry.value(QStringLiteral("albumartist")).toString().trimmed();
        if (albumartist.isEmpty()) albumartist = entry.value(QStringLiteral("artist")).toString().trimmed();
        if (albumartist.isEmpty()) albumartist = QStringLiteral("Unknown Artist");
        QString album = entry.value(QStringLiteral("album")).toString().trimmed();
        if (album.isEmpty()) album = QStringLiteral("Unknown Album");
        QVariantMap &bucket = m_repairBuckets[albumartist + QLatin1Char('\t') + album];
        if (bucket.isEmpty()) {
            bucket = {{QStringLiteral("albumartist"), albumartist},
                      {QStringLiteral("artist"), entry.value(QStringLiteral("artist"))},
                      {QStringLiteral("album"), album}, {QStringLiteral("genre"), entry.value(QStringLiteral("genre"))},
                      {QStringLiteral("artJpegPath"), m_artCache.cachedArtPath(albumartist, album)},
                      {QStringLiteral("trackIds"), QVariantList{}}, {QStringLiteral("trackTags"), QVariantList{}}};
        }
        QVariantList ids = bucket.value(QStringLiteral("trackIds")).toList();
        ids.append(id);
        bucket[QStringLiteral("trackIds")] = ids;
        // The HD's re-index also resets genre and track number for such songs.
        const QString genre = entry.value(QStringLiteral("genre")).toString();
        const int trackNumber = entry.value(QStringLiteral("trackNumber")).toInt();
        // The HD stores genres in lower case ("Rock" reads back "rock").
        if ((!genre.isEmpty() && t.value(QStringLiteral("genre")).toString().compare(genre, Qt::CaseInsensitive) != 0)
            || (trackNumber > 0 && t.value(QStringLiteral("trackNumber")).toInt() != trackNumber)) {
            QVariantList tags = bucket.value(QStringLiteral("trackTags")).toList();
            tags.append(QVariantMap{{QStringLiteral("itemId"), id}, {QStringLiteral("genre"), genre},
                                    {QStringLiteral("trackNumber"), trackNumber}});
            bucket[QStringLiteral("trackTags")] = tags;
        }
        ++m_repairTracks;
    }
    // Keep what may still need an album; songs now in a real album, or gone,
    // leave the record. This sync's own sends are always kept.
    QHash<quint32, QVariantMap> keep;
    const auto current = AlbumRepairJournal::load(m_sendDeviceSerial);
    for (auto it = current.cbegin(); it != current.cend(); ++it)
        if (needed.contains(it.key()) || m_journalledThisRun.contains(it.key())) keep.insert(it.key(), it.value());
    if (keep.size() != current.size() && !AlbumRepairJournal::replace(m_sendDeviceSerial, keep))
        fprintf(stderr, "[sync] could not prune the album repair record\n");
    if (m_repairUnrecorded)
        fprintf(stderr, "[sync] album check: %d song%s without an album have no Zuuned record; left as they are\n",
                m_repairUnrecorded, m_repairUnrecorded == 1 ? "" : "s");
    // Rebuilt albums get their artist pictures like any synced album.
    if (m_library && m_device && m_device->deviceFamily() == 0x06) {
        for (const QVariantMap &bucket : std::as_const(m_repairBuckets)) {
            const QString artist = bucket.value(QStringLiteral("albumartist")).toString();
            if (m_hdArtworkSnapshots.contains(artist)) continue;
            m_hdArtworkSnapshots.insert(artist, m_library->hdArtistArtwork(artist));
            if (m_hdArtworkSnapshots.value(artist).isEmpty() && m_library->hdArtistArtworkEnabled(artist))
                m_library->requestHdArtistArtwork(artist);
        }
    }
    if (m_orphanWaiting) {
        m_orphanWaiting = false;
        beginForge();
    }
}

// Albums for songs already on the Zune join this sync's albums. Each list
// is in handle order, which is upload order, so the device keeps the track
// order of the sync that sent them.
void SyncEngine::mergeRepairBuckets() {
    if (m_repairMerged) return;
    m_repairMerged = true;
    if (m_repairBuckets.isEmpty()) return;
    for (auto it = m_repairBuckets.cbegin(); it != m_repairBuckets.cend(); ++it) {
        QList<quint32> orphans;
        for (const QVariant &id : it.value().value(QStringLiteral("trackIds")).toList())
            orphans.append(id.toUInt());
        std::sort(orphans.begin(), orphans.end());
        QVariantMap &bucket = m_buckets[it.key()];
        QVariantList ids;
        for (quint32 id : std::as_const(orphans)) ids.append(id);
        if (bucket.isEmpty()) {
            bucket = it.value();
        } else {
            // This sync also sent songs to the album: earlier songs first.
            for (const QVariant &id : bucket.value(QStringLiteral("trackIds")).toList())
                if (!orphans.contains(id.toUInt())) ids.append(id);
            bucket[QStringLiteral("trackTags")] = it.value().value(QStringLiteral("trackTags"));
        }
        bucket[QStringLiteral("trackIds")] = ids;
    }
    const QString notice = QStringLiteral("Rebuilding %1 album%2 for %3 song%4 already on the Zune.")
        .arg(m_repairBuckets.size()).arg(m_repairBuckets.size() == 1 ? "" : "s")
        .arg(m_repairTracks).arg(m_repairTracks == 1 ? "" : "s");
    fprintf(stderr, "[sync] %s\n", qPrintable(notice));
    emit syncNotice(notice);
}

void SyncEngine::beginForge() {
    if (m_cancelled) { finishSync(false); return; }
    if (m_orphanScanPending) {
        // The start-of-sync album check is still queued behind other work.
        m_orphanWaiting = true;
        m_syncPhase = QStringLiteral("checking albums");
        m_currentName = QStringLiteral("checking albums on the zune");
        emit progressChanged();
        return;
    }
    mergeRepairBuckets();
    // Discovery starts at admission. Give normal in-flight downloads time to
    // finish after the audio phase, before handing immutable bytes to USB.
    // Revisions that were already available at start stay pinned unchanged.
    if (!m_hdArtworkPreparationFinished && m_library && m_device && m_device->deviceFamily() == 0x06) {
        m_hdArtworkPreparationFinished = true;
        for (auto it = m_hdArtworkSnapshots.begin(); it != m_hdArtworkSnapshots.end(); ++it) {
            if (!it.value().isEmpty() || !m_library->hdArtistArtworkEnabled(it.key())) continue;
            it.value() = m_library->hdArtistArtwork(it.key());
            if (it.value().isEmpty()) m_hdArtworkPending.insert(it.key());
        }
        if (!m_hdArtworkPending.isEmpty()) {
            m_forging = true;
            m_hdArtworkWaiting = true;
            m_artworkProgress = {{"stage", "preparing"}};
            m_syncPhase = "preparing artist artwork";
            m_currentName = "finding artist backgrounds";
            emit progressChanged();
            const auto token = m_forgeRunToken;
            QTimer::singleShot(45000, this, [this, token] {
                if (!m_isSyncing || !m_hdArtworkWaiting || token != m_forgeRunToken) return;
                for (const auto &artist : std::as_const(m_hdArtworkPending))
                    m_hdArtworkPreparationErrors.insert(artist, "Artist pictures were not ready in time; music sync continued. Review pictures in Customize before the next music sync.");
                m_hdArtworkPending.clear();
                m_hdArtworkWaiting = false;
                beginForge();
            });
            const auto pending = m_hdArtworkPending;
            for (const auto &artist : pending) m_library->requestHdArtistArtwork(artist);
            return;
        }
    }
    for (auto it = m_hdArtworkPreparationErrors.cbegin(); it != m_hdArtworkPreparationErrors.cend(); ++it) {
        const QString warning = QStringLiteral("%1: %2").arg(it.key(), it.value());
        m_hdArtworkWarnings.append(warning);
        emit syncNotice(warning);
    }
    m_hdArtworkPreparationErrors.clear();
    m_artworkProgress.clear();
    m_syncPhase = QStringLiteral("organizing");   // W2 (album/artist objects)
    emit progressChanged();
    const bool hd = m_device && m_device->deviceFamily() == 0x06 && !m_sendDeviceSerial.isEmpty();
    const QVariantList repairs = hd ? hdRepairManifests() : QVariantList{};
    // Artists waiting for pictures get sessions of their own even without
    // an album in this sync (the marker below carries their catalogs).
    bool waiting = false;
    if (hd)
        for (const auto &entry : HdArtworkRecords::pendingArtists(m_sendDeviceSerial))
            waiting |= HdArtworkRecords::pendingWantsSession(entry.toMap());
    if (m_buckets.isEmpty() && repairs.isEmpty() && !waiting) {
        // Photo phase sits between forge and video — a photos-only
        // sync has no buckets and must NOT skip it.
        m_forgeBanked = true;
        beginPhotoPhase();
        return;
    }
    m_forging = true;
    m_currentName = QStringLiteral("creating artist + album objects…");
    m_forgeFraction = 0;
    emit progressChanged();
    fprintf(stderr, "[sync] creating %d album objects...\n",
            int(m_buckets.size()));
    QVariantList buckets;
    // Artists this Zune already has pictures for, or is waiting for, beyond
    // this sync's own: every artwork session answers their catalogs when the
    // HD refreshes them (HdArtworkRecords). Pinned now, like this sync's sets.
    QVariantList otherCatalogs;
    if (m_library && m_device && m_device->deviceFamily() == 0x06 && !m_sendDeviceSerial.isEmpty()) {
        QSet<QString> inSync;
        for (const QVariantMap &b : std::as_const(m_buckets))
            inSync.insert(b.value("albumartist").toString().toLower());
        const auto known = HdArtworkRecords::knownCatalogs(m_sendDeviceSerial);
        for (auto it = known.cbegin(); it != known.cend(); ++it) {
            if (inSync.contains(it.key().toLower()) || !m_library->hdArtistArtworkEnabled(it.key())) continue;
            const auto manifest = m_library->hdArtistArtwork(it.key());
            if (!manifest.isEmpty())
                otherCatalogs.append(QVariantMap{{"artist", it.key()}, {"manifest", manifest}});
        }
    }
    for (const QVariantMap &b : std::as_const(m_buckets)) {
        QVariantMap pinned = b;
        pinned.insert("_forgeRunToken", m_forgeRunToken);
        pinned.insert("_deviceSerial", m_sendDeviceSerial);
        pinned.insert("_deviceGeneration", QVariant::fromValue(m_sendDeviceGeneration));
        if (m_device && m_device->deviceFamily() == 0x06)
            pinned.insert("hdArtistArt", m_hdArtworkSnapshots.value(b.value("albumartist").toString()));
        if (buckets.isEmpty() && !otherCatalogs.isEmpty()) pinned.insert("_hdOtherCatalogs", otherCatalogs);
        if (buckets.isEmpty() && !repairs.isEmpty()) pinned.insert("_hdRepairs", repairs);
        buckets.append(pinned);
    }
    // No album this sync: one marker carries the picture repairs and the
    // catalogs of artists waiting for pictures.
    if (buckets.isEmpty())
        buckets.append(QVariantMap{{"_hdRepairOnly", true}, {"_forgeRunToken", m_forgeRunToken},
            {"_deviceSerial", m_sendDeviceSerial}, {"_deviceGeneration", QVariant::fromValue(m_sendDeviceGeneration)},
            {"_hdOtherCatalogs", otherCatalogs}, {"_hdRepairs", repairs}});
    emit workerForgeAlbums(buckets);
}

void SyncEngine::onForgeProgress(int current, int total) {
    if (!m_forging)
        return;
    m_forgeFraction = total > 0 ? double(current) / double(total) : 0;
    emit progressChanged();
}

void SyncEngine::onForgeDone(int okCount, int failCount) {
    if (!m_forging)
        return;
    fprintf(stderr, "[sync] forge done: %d ok, %d failed\n", okCount, failCount);
    if (failCount > 0 && m_lastError.isEmpty())
        m_lastError = QStringLiteral("%1 artist or album operations did not complete").arg(failCount);
    m_queue.settleArtistCompletions(failCount == 0 && !m_cancelled);
    m_forging = false;
    m_forgeBanked = true;
    m_artworkProgress.clear();
    emit progressChanged();
    if (m_cancelled) {
        finishSync(false);
        return;
    }
    beginPhotoPhase();
}

void SyncEngine::onForgeBatchDone(const QString &runToken, int okCount, int failCount) {
    if (!m_isSyncing || !m_forging || runToken != m_forgeRunToken) return;
    onForgeDone(okCount, failCount);
}

void SyncEngine::onHdArtworkProgress(const QString &serial, quint64 generation,
                                    const QString &runToken, const QString &artist,
                                    int acknowledged, int total, const QString &stage) {
    if (!m_isSyncing || !m_forging || runToken != m_forgeRunToken
        || serial != m_sendDeviceSerial || generation != m_sendDeviceGeneration) return;
    if (m_cancelled) return;
    m_syncPhase = QStringLiteral("artist artwork");
    m_currentName = artist;
    m_artworkProgress = {{"artist", artist}, {"stage", stage},
        {"received", acknowledged}, {"total", total}};
    emit progressChanged();
}

void SyncEngine::onHdArtworkDone(const QString &serial, quint64 generation,
                                const QString &artist, const QVariantMap &result) {
    if (!m_isSyncing || !m_forging || result.value("runToken").toString() != m_forgeRunToken
        || serial != m_sendDeviceSerial || generation != m_sendDeviceGeneration) return;
    m_artworkProgress.clear();
    m_syncPhase = QStringLiteral("organizing");
    emit progressChanged();
    const bool artistComplete = result.value("delivered").toBool() || result.value("alreadyPresent").toBool();
    for (const auto &entry : std::as_const(m_entries)) {
        const QString owner = entry.value("albumartist").toString().isEmpty()
            ? entry.value("artist").toString() : entry.value("albumartist").toString();
        if (owner.compare(artist, Qt::CaseInsensitive) == 0)
            m_queue.setArtistCompletion(entry.value("entryId").toString(), artistComplete
                ? QString() : QStringLiteral("Music sent; artwork incomplete"), !artistComplete);
    }
    auto row = result;
    row.insert("artist", artist);
    m_hdArtworkResults.append(row);
    const QString message = result.value("message").toString();
    if (!message.isEmpty()) {
        const QString warning = QStringLiteral("%1: %2").arg(artist, message);
        m_hdArtworkWarnings.append(warning);
        emit syncNotice(warning);
    }
    if (result.value("reconnectRequired").toBool()) {
        m_cancelled = true;
        m_lastError = QStringLiteral("HD artwork stopped. Reconnect the Zune before continuing. %1").arg(message);
        emit syncStateChanged();
    }
}

// ════════════════════════════════════════════════════════════════════
//  Photo phase (mac SyncManager phase 3) — serial sends, no prep
// ════════════════════════════════════════════════════════════════════

void SyncEngine::beginPhotoPhase() {
    if (m_photoEntries.isEmpty()) {
        beginVideoPhase();
        return;
    }
    m_inPhotoPhase = true;
    m_photoPos = -1;
    fprintf(stderr, "[sync] photo phase: %d entries\n",
            int(m_photoEntries.size()));
    advancePhoto();
}

void SyncEngine::advancePhoto() {
    if (m_cancelled) {
        finishSync(false);
        return;
    }
    m_photoPos++;
    if (m_photoPos >= m_photoEntries.size()) {
        m_inPhotoPhase = false;
        beginVideoPhase();
        return;
    }
    const QVariantMap &e = m_photoEntries[m_photoPos];
    const QString entryId = e.value(QStringLiteral("entryId")).toString();
    m_currentName = e.value(QStringLiteral("title")).toString();
    m_currentFraction = 0;
    m_queue.setStatus(entryId, QStringLiteral("syncing"));
    emit workerSyncNotify(m_currentName,
                          int(m_entries.size()) + m_photoPos, m_totalCount);
    m_syncPhase = QStringLiteral("sending");   // W2
    auto recoveryIdentity = e;
    recoveryIdentity.insert(QStringLiteral("filename"), QFileInfo(e.value(QStringLiteral("filepath")).toString()).fileName());
    if (!markInflight(QStringLiteral("photo"), recoveryIdentity)) {
        m_lastError = QStringLiteral("Could not save transfer recovery information. Nothing was sent.");
        m_queue.setStatus(entryId, QStringLiteral("failed"), m_lastError);
        finishSync(false);
        return;
    }
    emit workerSendPhoto(entryId,
                         e.value(QStringLiteral("filepath")).toString(),
                         e.value(QStringLiteral("album")).toString());
    emit progressChanged();
}

void SyncEngine::onPhotoSendDone(const QString &entryId, bool ok, quint32 itemId,
                                 const QString &autopsyName, const QString &refusal) {
    if (!m_isSyncing || !m_inPhotoPhase)
        return;
    if (m_photoPos < 0 || m_photoPos >= m_photoEntries.size()
        || m_photoEntries[m_photoPos].value(QStringLiteral("entryId")).toString() != entryId) return;
    // A photo libzune refused before any device write (not a JPEG and not
    // convertible, unreadable source, unreadable album list) left nothing to
    // recover: mark it and go on. Any other failure may have left an object.
    if (ok || !refusal.isEmpty()) clearInflight();
    else { retainFailedInflight(itemId); m_cancelled = true; }
    m_completedCount++;
    if (ok) {
        m_queue.setStatus(entryId, QStringLiteral("verified"));
        // Badge + dedup freshness mid-session (breach truth returns later)
        if (m_device && m_photoPos >= 0 && m_photoPos < m_photoEntries.size())
            m_device->noteSyncedPhoto(
                m_photoEntries[m_photoPos].value(QStringLiteral("title")).toString());
    } else if (!refusal.isEmpty()) {
        m_queue.setStatus(entryId, QStringLiteral("failed"), refusal);
        if (m_lastError.isEmpty())
            m_lastError = QStringLiteral("photo not sent: %1").arg(refusal);
    } else {
        m_queue.setStatus(entryId, QStringLiteral("failed"), humanAutopsy(autopsyName));
        if (m_lastError.isEmpty())
            m_lastError = QStringLiteral("photo send failed (%1)").arg(autopsyName);
    }
    emit progressChanged();
    advancePhoto();
}

// ════════════════════════════════════════════════════════════════════
//  Video phase (mac SyncManager phase 4)
// ════════════════════════════════════════════════════════════════════

int SyncEngine::resolveVideoProfile() const {
    const int setting = QSettings().value(QStringLiteral("videoProfile"), -1).toInt();
    if (setting >= 0 && setting <= 3)
        return setting;
    // Auto: the device FAMILY (MTP 0xD21A) — the model string is just
    // "Zune" on real hardware and can't distinguish generations. Keel
    // (Zune 30) only plays WMV — profile 0 is the whole reason the
    // Linux port exists. Pavo (HD) takes H.264 at 480x272.
    const int family = m_device ? m_device->deviceFamily() : 0xFF;
    switch (family) {
    case 0x00: return 0;   // Keel — Zune 30, WMV2 320x240
    case 0x06: return 2;   // Pavo — Zune HD, H.264 480x272
    case 0x02:             // Scorpius — Zune 4/8/16
    case 0x03: return 1;   // Draco — Zune 80/120
    default:
        fprintf(stderr,
                "[sync] unknown device family 0x%02X — defaulting to WMV "
                "profile 0 (plays on every Zune)\n", family);
        return 0;
    }
}

void SyncEngine::beginVideoPhase() {
    if (m_videoEntries.isEmpty()) {
        if (m_cancelled)
            finishSync(false);
        else
            beginPlaylistPhase();
        return;
    }
    m_inVideoPhase = true;
    fprintf(stderr, "[sync] video phase: %d entries, profile %d (pipelined)\n",
            int(m_videoEntries.size()), m_videoProfile);
    pumpVideoPipeline();
}

// The pipeline pump — called after every completion (prepare done, send
// done, spacing tick). Keeps ≤2 transcodes running ahead and ≤3 prepared
// files buffered; dispatches sends STRICTLY IN ORDER, one at a time.
void SyncEngine::pumpVideoPipeline() {
    if (!m_isSyncing || !m_inVideoPhase)
        return;
    if (m_cancelled) {
        if (m_activePrepares == 0 && !m_videoSending)
            finishSync(false);
        return;   // in-flight completions will re-pump
    }

    // Producer: keep the encoders fed.
    while (m_activePrepares < 2
           && m_nextPrepareIdx < m_videoEntries.size()
           && m_activePrepares + m_preparedBuf.size() < 3) {
        prepareVideoEntry(m_nextPrepareIdx++, /*isRetry=*/false);
    }

    // All entries sent (or skipped)?
    if (m_nextSendIdx >= m_videoEntries.size()) {
        if (m_activePrepares == 0 && !m_videoSending) {
            m_inVideoPhase = false;
            beginPlaylistPhase();
        }
        return;
    }

    // Consumer: next in-order file, if it's ready and the wire is free.
    if (m_videoSending)
        return;
    for (int i = 0; i < m_preparedBuf.size(); i++) {
        if (m_preparedBuf[i].idx != m_nextSendIdx)
            continue;
        const PreparedVideo pv = m_preparedBuf.takeAt(i);
        if (pv.path.isEmpty()) {
            // Terminal transcode failure — already marked; skip past.
            m_nextSendIdx++;
            pumpVideoPipeline();
            return;
        }
        dispatchVideoSend(pv);
        return;
    }
}

void SyncEngine::dispatchVideoSend(const PreparedVideo &pv) {
    const QVariantMap &e = m_videoEntries[pv.idx];
    m_videoSending = true;
    m_currentEntryId = pv.entryId;
    m_currentSendPath = pv.path;
    m_currentName = e.value(QStringLiteral("title")).toString();
    if (m_currentName.isEmpty())
        m_currentName = e.value(QStringLiteral("series")).toString();
    m_currentIndex = m_entries.size() + pv.idx + 1;
    emit progressChanged();

    const QString series = e.value(QStringLiteral("series")).toString();
    const int season = e.value(QStringLiteral("season")).toInt();
    const int episode = e.value(QStringLiteral("episode")).toInt();
    const QString title = videoDisplayTitle(
        e.value(QStringLiteral("title")).toString(), series, season, episode);
    m_currentName = title;
    const QString wireName = videoWireName(
        e.value(QStringLiteral("title")).toString(), series, season, episode,
        m_videoProfile);
    const int metagenre = videoMetagenre(
        e.value(QStringLiteral("category")).toString(), series, episode);

    fprintf(stderr, "[sync] sending video '%s' (metagenre=0x%02X)\n",
            qPrintable(wireName), metagenre);
    m_queue.setStatus(pv.entryId, QStringLiteral("syncing"));
    // Device-side sync display (0x922A) — name + batch position
    emit workerSyncNotify(title, int(m_entries.size()) + pv.idx,
                          m_totalCount);
    m_syncPhase = QStringLiteral("sending");   // W2
    markInflightVideo(wireName, title); // B2: filename survives title changes
    emit workerSendVideo(pv.entryId, pv.path, wireName, title, metagenre,
                         e.value(QStringLiteral("description")).toString(),
                         e.value(QStringLiteral("posterPath")).toString(),
                         series, season, episode);
}

void SyncEngine::prepareVideoEntry(int idx, bool isRetry) {
    m_syncPhase = QStringLiteral("transcoding");   // W2
    emit progressChanged();
    const QVariantMap e = m_videoEntries[idx];
    const QString entryId = e.value(QStringLiteral("entryId")).toString();
    m_activePrepares++;

    m_queue.setStatus(entryId, QStringLiteral("transcoding"),
                      isRetry ? QStringLiteral("retrying") : QString());

    const QString filepath = e.value(QStringLiteral("filepath")).toString();
    const QString series = e.value(QStringLiteral("series")).toString();
    const int season = e.value(QStringLiteral("season")).toInt();
    const int episode = e.value(QStringLiteral("episode")).toInt();
    const int profile = m_videoProfile;
    // Settings → Device: which audio stream a multi-track source keeps
    // on the Zune (the transcoder falls back to the default stream when
    // no track carries this language).
    const QString audioLang = QSettings().value(
        QStringLiteral("preferredAudioLang"), QStringLiteral("eng")).toString();
    QPointer<SyncEngine> self(this);

    auto discard = QtConcurrent::run(
        [self, entryId, filepath, series, season, episode, profile,
         audioLang, isRetry] {
        struct Ctx {
            QPointer<SyncEngine> engine;
            QString entryId;
            float last = -1;
        } ctx{self, entryId, -1};
        auto cb = [](float fraction, void *userdata) {
            auto *c = static_cast<Ctx *>(userdata);
            if (fraction - c->last < 0.01f)
                return;
            c->last = fraction;
            if (c->engine) {
                const QString id = c->entryId;
                const double f = fraction;
                QMetaObject::invokeMethod(c->engine.data(),
                    [eng = c->engine, id, f] {
                        if (eng)
                            eng->onTranscodeProgress(id, f);
                    }, Qt::QueuedConnection);
            }
        };

        char *p = zuuned_transcode_video(
            filepath.toUtf8().constData(), profile,
            series.isEmpty() ? nullptr : series.toUtf8().constData(),
            season, episode,
            audioLang.isEmpty() ? nullptr : audioLang.toUtf8().constData(),
            cb, &ctx);

        QString prepared;
        QString error;
        if (p) {
            prepared = QString::fromUtf8(p);
            free(p);
        } else {
            error = QStringLiteral("video transcode failed");
        }
        if (self)
            QMetaObject::invokeMethod(self.data(),
                [self, entryId, prepared, error, isRetry] {
                    if (self)
                        self->onVideoPrepareFinished(entryId, prepared,
                                                     error, isRetry);
                }, Qt::QueuedConnection);
    });
    Q_UNUSED(discard);
}

void SyncEngine::onVideoPrepareFinished(const QString &entryId,
                                        const QString &path,
                                        const QString &error, bool wasRetry) {
    // Sync torn down while we were encoding — just drop the temp.
    if (!m_isSyncing || !m_inVideoPhase) {
        if (!path.isEmpty())
            QFile::remove(path);
        return;
    }
    m_activePrepares--;

    int idx = -1;
    for (int i = 0; i < m_videoEntries.size(); i++)
        if (m_videoEntries[i].value(QStringLiteral("entryId")).toString()
                == entryId) {
            idx = i;
            break;
        }

    if (m_cancelled) {
        if (!path.isEmpty())
            QFile::remove(path);
        markEntryTerminal(entryId, QStringLiteral("failed"),
                          QStringLiteral("cancelled"));
        pumpVideoPipeline();   // finishes when the pipeline drains
        return;
    }

    if (!error.isEmpty()) {
        if (!wasRetry && idx >= 0) {
            // In-process transcode can fail on edge cases — one retry
            // after a 1s pause (mac behavior).
            fprintf(stderr, "[sync] video transcode failed for entry %d — retrying\n",
                    idx);
            QTimer::singleShot(1000, this, [this, idx] {
                if (m_isSyncing && m_inVideoPhase && !m_cancelled)
                    prepareVideoEntry(idx, /*isRetry=*/true);
                else
                    pumpVideoPipeline();
            });
            return;
        }
        m_lastError = error;
        markEntryTerminal(entryId, QStringLiteral("failed"), error);
        // Failed marker keeps the in-order send cursor moving.
        m_preparedBuf.append(PreparedVideo{idx, entryId, QString()});
        pumpVideoPipeline();
        return;
    }

    m_preparedBuf.append(PreparedVideo{idx, entryId, path});
    pumpVideoPipeline();
}

void SyncEngine::onVideoSendDone(const QString &entryId, bool ok,
                                 quint32 itemId, const QString &autopsyName) {
    // libzune could not remove a partial video, or got no usable answer
    // while creating one (its error says which): the Zune may hold a
    // truncated object, which crashes the firmware on playback. Keep the
    // marker for review, as after a killed send. Otherwise the wire object
    // is complete or gone (B2). The worker passes the error as autopsyName.
    const bool mayRemain = !ok
        && (autopsyName.contains(QLatin1String("could not be removed"))
            || autopsyName.contains(QLatin1String("may hold an incomplete object")));
    if (mayRemain) adoptInflightVideo();
    else clearInflight();
    if (entryId != m_currentEntryId || !m_isSyncing || !m_inVideoPhase
        || !m_videoSending)
        return;

    // Live free-space accounting, then clean the transcoded temp.
    if (ok && m_device && !m_currentSendPath.isEmpty())
        m_device->noteBytesWritten(QFileInfo(m_currentSendPath).size());
    if (!m_currentSendPath.isEmpty()) {
        QFile::remove(m_currentSendPath);
        m_currentSendPath.clear();
    }
    m_videoSending = false;

    const int idx = m_nextSendIdx;
    m_nextSendIdx++;

    if (ok) {
        m_queue.setProgress(entryId, 1.0);
        markEntryTerminal(entryId, autopsyName.isEmpty() ? QStringLiteral("verified")
                                                        : QStringLiteral("sent"), autopsyName);
        if (!autopsyName.isEmpty()) m_videoWarningsThisRun.insert(entryId);
        if (idx >= 0 && idx < m_videoEntries.size() && m_device) {
            const QVariantMap &e = m_videoEntries[idx];
            const QString series = e.value(QStringLiteral("series")).toString();
            const int episode = e.value(QStringLiteral("episode")).toInt();
            const int metagenre = videoMetagenre(
                e.value(QStringLiteral("category")).toString(), series, episode);
            const int season = e.value(QStringLiteral("season")).toInt();
            const QString title = videoDisplayTitle(e.value(QStringLiteral("title")).toString(),
                                                     series, season, episode);
            m_device->noteSyncedVideo({
                {"itemId", itemId}, {"name", title}, {"title", title},
                {"filename", videoWireName(e.value(QStringLiteral("title")).toString(),
                                            series, season, episode, m_videoProfile)},
                {"format", m_videoProfile == 0 ? 0xB981 : 0xB982},
                {"sizeMB", 0}, {"metagenre", metagenre},
                {"kind", metagenre == 0x26 ? QStringLiteral("tv show")
                          : metagenre == 0x23 ? QStringLiteral("music video")
                          : metagenre == 0x21 ? QStringLiteral("video") : QStringLiteral("movie")},
                {"series", series}, {"season", season}, {"episode", episode},
                {"episodeTitle", metagenre == 0x26 ? title : QString()}});
        }
    } else {
        m_lastError = autopsyName;
        if (mayRemain) {
            markEntryTerminal(entryId, QStringLiteral("failed"),
                              QStringLiteral("may have left a partial video on the Zune; review it before syncing again"));
            m_cancelled = true;     // like a failed track: nothing more until it is reviewed
        } else {
            markEntryTerminal(entryId, QStringLiteral("failed"), humanAutopsy(autopsyName));
        }
    }

    if (m_cancelled) {
        if (m_activePrepares == 0)
            finishSync(false);
        return;
    }
    m_spacing.start();   // 200ms breathing room, then pump
}

void SyncEngine::cancelSync() {
    if (!m_isSyncing)
        return;
    fprintf(stderr, "[sync] cancel requested\n");
    m_cancelled = true;
    if (!m_artworkProgress.isEmpty()) {
        m_artworkProgress.insert("stage", "cancelling");
        emit progressChanged();
    }
    if (m_hdArtworkWaiting || m_orphanWaiting) {
        m_hdArtworkWaiting = false;
        m_hdArtworkPending.clear();
        m_orphanWaiting = false;
        finishSync(false);
        return;
    }
    if (!m_spokenPreparationToken.isEmpty()) emit cancelSpokenTransfer(m_spokenPreparationToken);
    m_bookPreparationCancel->store(true);
    if (m_worker)
        m_worker->requestAbort();   // mid-transfer abort (thread-safe)
    // Kill an in-flight retag/transcode too — without this, cancel
    // during a video encode only took effect when the episode finished
    // (minutes later; user-visibly "the cancel button does nothing").
    zuuned_transcode_abort();
    // The in-flight prepare/send completes into onPrepareFinished /
    // onSendDone, which see m_cancelled and finish. A cancel while
    // WAITING in the spacing timer must finish here.
    if (m_spacing.isActive()) {
        m_spacing.stop();
        finishSync(false);
    }
}

// ════════════════════════════════════════════════════════════════════
//  Playlist phase (UX-2) — the last wire work before finalize
// ════════════════════════════════════════════════════════════════════

void SyncEngine::beginPlaylistPhase() {
    if (m_cancelled) {
        finishSync(false);
        return;
    }
    // Which queued playlist rows are still live and eligible?
    m_playlistRound.clear();
    for (const SyncQueueEntry &e : m_queue.entries()) {
        if (e.type != QLatin1String("playlist"))
            continue;
        if (e.status != QLatin1String("pending")
            && e.status != QLatin1String("failed"))
            continue;
        for (int i = 0; i < m_pendingPlaylists.size(); i++)
            if (m_pendingPlaylists[i].entryId == e.entryId) {
                m_playlistRound.append(i);
                if (e.status == QLatin1String("failed"))
                    m_queue.setStatus(e.entryId, QStringLiteral("pending"));
                break;
            }
    }
    if (m_playlistRound.isEmpty()) {
        finishSync(true);
        return;
    }

    // Resolve against the CURRENT device track set — pre-existing rows
    // plus everything noteSyncedTrack just appended this sync.
    m_playlistIdentities = deviceDedupIndex();

    m_inPlaylistPhase = true;
    m_playlistPos = 0;
    fprintf(stderr, "[sync] playlist phase: %d playlists, %d device tracks "
            "indexed\n", int(m_playlistRound.size()), int(m_playlistIdentities.size()));
    advancePlaylist();
}

void SyncEngine::advancePlaylist() {
    if (m_cancelled) {
        finishSync(false);
        return;
    }
    if (m_playlistPos >= m_playlistRound.size()) {
        m_inPlaylistPhase = false;
        m_playlistIdentities = MusicIdentity::Index{};
        finishSync(true);
        return;
    }

    const PendingPlaylist &pl =
        m_pendingPlaylists[m_playlistRound[m_playlistPos]];

    // Exact returned IDs survive artist canonicalization within this sync.
    // Otherwise resolve all candidates without an artist-free fallback.
    QVariantList ids;
    bool unresolved = false;
    const auto sourceIdentities = musicIndex(pl.members);
    for (const auto &value : pl.members) {
        const auto member = value.toMap();
        const QString path = member.value(QStringLiteral("filepath")).toString();
        quint32 id = path.isEmpty() ? 0 : m_sentTrackIds.value(path, 0);
        if (id != 0 && (!m_sentTrackIdentities.contains(path)
            || m_sentTrackIdentities.value(path) != MusicIdentity::fromMap(member))) {
            unresolved = true;
            break; // The file's saved identity changed after it was queued.
        }
        if (id == 0) {
            const auto match = m_playlistIdentities.resolve(MusicIdentity::fromMap(member),
                                                            identityPeers(member, sourceIdentities));
            if (match.matched()) id = quint32(match.itemId);
        }
        if (id == 0) { unresolved = true; break; }
        ids.append(id); // Retain repeated playlist occurrences and order.
    }

    if (unresolved || ids.isEmpty()) {
        markEntryTerminal(pl.entryId, QStringLiteral("failed"),
                          QStringLiteral("Playlist has missing or ambiguous device tracks; no playlist was written."));
        m_playlistPos++;
        advancePlaylist();
        return;
    }

    fprintf(stderr, "[sync] forging playlist '%s': %d members resolved\n",
            pl.name.toUtf8().constData(), int(ids.size()));
    m_currentName = QStringLiteral("playlist: ") + pl.name;
    m_queue.setStatus(pl.entryId, QStringLiteral("syncing"));
    emit progressChanged();
    emit workerForgePlaylist(pl.name, ids);
}

void SyncEngine::onPlaylistForgeDone(const QString &name, quint32 playlistId,
                                     bool ok) {
    Q_UNUSED(playlistId);
    if (!m_isSyncing || !m_inPlaylistPhase)
        return;
    if (m_playlistPos >= m_playlistRound.size())
        return;
    const int pendingIdx = m_playlistRound[m_playlistPos];
    const PendingPlaylist &pl = m_pendingPlaylists[pendingIdx];
    if (pl.name != name)
        return;   // not ours (a QML-side createPlaylist, say)

    if (ok) {
        m_queue.setStatus(pl.entryId, QStringLiteral("verified"));
        m_pendingPlaylists.removeAt(pendingIdx);
        // Indexes after the removed one shift down.
        for (int &idx : m_playlistRound)
            if (idx > pendingIdx)
                idx--;
    } else {
        markEntryTerminal(pl.entryId, QStringLiteral("failed"),
                          QStringLiteral("playlist forge failed"));
    }
    m_playlistPos++;
    advancePlaylist();
}

void SyncEngine::attachSleepInhibitor(SleepInhibitor *inhibitor) { m_sleep = inhibitor; }

void SyncEngine::releaseSleep() {
    m_sleepFallback.stop();
    m_sleepUntilSever = false;
    if (m_sleep) m_sleep->release();
}

void SyncEngine::finishSync(bool completed) {
    // A retag/transcode temp of the entry that was on its way is ours.
    cleanupCurrentTemp(QString());
    m_queue.settleArtistCompletions(completed && !m_cancelled);
    m_artworkProgress.clear();
    m_hdArtworkWaiting = false;
    m_hdArtworkPending.clear();
    m_orphanScanPending = m_orphanWaiting = false;
    settlePodcastRemovalRows();
    m_cleanupToken.clear();
    m_cleanupStage.clear();
    m_cleanupRows.clear();
    if (!m_spokenPreparationToken.isEmpty()) emit cancelSpokenTransfer(m_spokenPreparationToken);
    m_spokenPreparationToken.clear();
    m_spokenPreparationSerial.clear();
    m_bookPreparationCancel->store(true);
    m_bookSourceCopies.clear();
    m_syncPhase.clear();   // W2
    clearInflight();
    schedulePersist();   // A1: statuses settled
    m_isSyncing = false;
    m_forging = false;
    m_inVideoPhase = false;
    m_inPhotoPhase = false;
    m_inPlaylistPhase = false;
    m_spacing.stop();
    // Drain the video pipeline: buffered temps are ours to delete.
    for (const PreparedVideo &pv : std::as_const(m_preparedBuf))
        if (!pv.path.isEmpty())
            QFile::remove(pv.path);
    m_preparedBuf.clear();
    if (!m_currentSendPath.isEmpty()) {
        QFile::remove(m_currentSendPath);
        m_currentSendPath.clear();
    }
    m_videoSending = false;
    normalizeStatuses(m_cancelled ? QStringLiteral("cancelled")
                                  : QStringLiteral("sync ended"));
    if (m_podcastsRemoved > 0)
        emit podcastQueueNotice(QStringLiteral("Removed %1 played podcasts from the Zune.").arg(m_podcastsRemoved));
    if (completed && !m_cancelled) {
        m_syncCompleted = true;
        m_currentName =
            QStringLiteral("sync complete — the zune is re-indexing");
        // Terminal 0x922A: notifies are PRE-transfer, so the device only
        // learns item N finished from item N+1's notify — without this
        // its screen parks at (N-1)/N (user saw a stuck 95%). One extra
        // notify at 100/100 closes the loop.
        emit workerSyncNotify(QStringLiteral("Sync complete"),
                              m_totalCount, m_totalCount);
        // Summary modal counts — tallied BEFORE the queue sweep below.
        int tracksOk = 0, videosOk = 0, photosOk = 0, skipped = 0, failed = 0, podcastsOk = 0, audiobooksOk = 0;
        for (const SyncQueueEntry &e : m_queue.entries()) {
            if (e.status == QLatin1String("verified")
                || (e.status == QLatin1String("sent") && m_videoWarningsThisRun.contains(e.entryId))) {
                if (e.type == QLatin1String("track")) tracksOk++;
                else if (e.type == QLatin1String("video")) videosOk++;
                else if (e.type == QLatin1String("photo")) photosOk++;
                else if (e.type == QLatin1String("podcast")) podcastsOk++;
                else if (e.type == QLatin1String("audiobook")) audiobooksOk++;
            } else if (e.status == QLatin1String("skipped")) {
                skipped++;
            } else if (e.status == QLatin1String("failed")) {
                failed++;
            }
        }
        // D1: persist the outcome — the queue tab shows "last sync"
        // after the queue sweeps itself clean.
        {
            QVariantMap last;
            last.insert(QStringLiteral("when"),
                        QDateTime::currentSecsSinceEpoch());
            last.insert(QStringLiteral("tracks"), tracksOk);
            last.insert(QStringLiteral("videos"), videosOk);
            last.insert(QStringLiteral("photos"), photosOk);
            last.insert(QStringLiteral("podcasts"), podcastsOk);
            last.insert(QStringLiteral("podcastsRemoved"), m_podcastsRemoved);
            last.insert(QStringLiteral("podcastCleanupWarning"), m_cleanupWarning);
            last.insert(QStringLiteral("hdArtworkResults"), m_hdArtworkResults);
            last.insert(QStringLiteral("hdArtworkWarning"), m_hdArtworkWarnings.join(QLatin1Char('\n')));
            int hdDelivered = 0;
            for (const auto &value : std::as_const(m_hdArtworkResults))
                hdDelivered += value.toMap().value("delivered").toBool();
            last.insert(QStringLiteral("hdArtworkDelivered"), hdDelivered);
            int repaired = 0;
            for (const auto &value : std::as_const(m_hdRepairResults))
                repaired += value.toMap().value("status").toString() == "repaired";
            last.insert(QStringLiteral("hdArtistsRepaired"), repaired);
            last.insert(QStringLiteral("audiobooks"), audiobooksOk);
            last.insert(QStringLiteral("albumsRebuilt"), int(m_repairBuckets.size()));
            last.insert(QStringLiteral("songsGivenAlbums"), m_repairTracks);
            last.insert(QStringLiteral("songsWithoutAlbumUnrecorded"), m_repairUnrecorded);
            if (!m_repairError.isEmpty())
                last.insert(QStringLiteral("albumCheckWarning"), m_repairError);
            last.insert(QStringLiteral("skipped"), skipped);
            last.insert(QStringLiteral("failed"), failed);
            // Sending stopped early (the Zune full, refusals in a row).
            if (!m_stopReason.isEmpty())
                last.insert(QStringLiteral("stoppedEarly"), m_stopReason);
            last.insert(QStringLiteral("device"), currentDeviceIdent());
            // Names repeat across Zunes ("Zune"); the panel shows this
            // outcome only while the same Zune is connected.
            last.insert(QStringLiteral("serial"), m_sendDeviceSerial);
            m_lastSync = last;
            emit lastSyncChanged();
            QFile f(queueStorePath() + QStringLiteral(".lastsync"));
            if (f.open(QIODevice::WriteOnly))
                f.write(QJsonDocument(QJsonObject::fromVariantMap(last))
                            .toJson(QJsonDocument::Compact));
        }
        emit syncSummary(
            double(QDateTime::currentMSecsSinceEpoch() - m_syncStartMs),
            tracksOk, videosOk, photosOk, skipped, failed, podcastsOk, audiobooksOk);
        // Auto-clear: successful entries leave the queue; failed ones
        // stay visible for retry.
        m_queue.removeCompleted();
        // Stay awake through finalize and the sync session's close: the
        // worker severs after both (DeviceService::onFinalizeDone).
        if (m_device && m_device->connected()) {
            m_sleepUntilSever = true;
            m_sleepFallback.start();
        } else {
            releaseSleep();
        }
        if (m_device) {
            m_device->setAwaitingDisconnect(true);
            // Swap our running estimate for the device's own numbers,
            // then finalize + close the session: an open session keeps
            // the device parked in sync mode at 100% — closing it is
            // what starts the on-device DB re-index (mac
            // LIBMTP_Release_Device pattern). Worker queue order:
            // terminal notify → storage refresh → finalize → sever.
            m_device->refreshStorage();
            m_device->finalizeAndRelease();
        }
    } else {
        m_syncCompleted = false;
        m_currentName.clear();
        releaseSleep();
        // Retain partial/uncertain artwork evidence even when sync was aborted.
        if (!m_hdArtworkResults.isEmpty()) {
            m_lastSync = {{"when", QDateTime::currentSecsSinceEpoch()}, {"partial", true},
                {"device", currentDeviceIdent()}, {"serial", m_sendDeviceSerial},
                {"hdArtworkResults", m_hdArtworkResults},
                {"hdArtworkWarning", m_hdArtworkWarnings.join(QLatin1Char('\n'))}};
            QSaveFile file(queueStorePath() + QStringLiteral(".lastsync"));
            if (file.open(QIODevice::WriteOnly)) {
                file.write(QJsonDocument(QJsonObject::fromVariantMap(m_lastSync)).toJson(QJsonDocument::Compact));
                file.commit();
            }
            emit lastSyncChanged();
        }
    }
    emit syncStateChanged();
    emit progressChanged();
}

// Fix for the mac known issue: a failed/cancelled sync left entries stuck
// at ".syncing". Any non-terminal status is normalized so items are
// visibly re-queueable.
void SyncEngine::normalizeStatuses(const QString &note) {
    for (const SyncQueueEntry &e : m_queue.entries()) {
        if (e.status == QLatin1String("preparing")
            || e.status == QLatin1String("transcoding")
            || e.status == QLatin1String("syncing"))
            m_queue.setStatus(e.entryId, QStringLiteral("failed"), note);
    }
}

void SyncEngine::addPodcasts(const QVariantList &episodes) { addSpoken(episodes, false); }
void SyncEngine::addAudiobooks(const QVariantList &parts) { addSpoken(parts, true); }
void SyncEngine::addSpoken(const QVariantList &episodes, bool books) {
    if (!m_device || !m_device->connected() || !m_worker || m_isSyncing) {
        emit podcastQueueNotice("Connect a Zune and finish the current sync before adding episodes."); return;
    }
    if (episodes.isEmpty() || episodes.size() > 5000) {
        emit podcastQueueNotice("Choose between 1 and 5,000 spoken items."); return;
    }
    const bool draft = episodes.first().toMap().value("needsPreparation").toBool();
    for (const auto &value : episodes) {
        const auto row = value.toMap();
        const bool rowDraft = row.value("needsPreparation").toBool();
        if (rowDraft != draft ||
            (books ? (!QRegularExpression("^[0-9a-f]{64}$").match(row.value("bookKey").toString()).hasMatch() ||
                       (!draft && !QRegularExpression("^[0-9a-f]{64}$").match(row.value("sourceHash").toString()).hasMatch()) ||
                       (draft && row.value("bookId").toString().isEmpty()) ||
                       row.value("partNumber").toInt() <= 0 || row.value("partNumber").toInt() > 65535 ||
                       row.value("durationMs").toLongLong() <= 0 || row.value("durationMs").toLongLong() > INT_MAX ||
                       row.contains("rangeStartMs") != row.contains("rangeEndMs") ||
                       (row.contains("rangeStartMs") && (row.value("rangeStartMs").toLongLong()<0 ||
                        row.value("rangeEndMs").toLongLong()>row.value("sourceDurationMs").toLongLong() ||
                        row.value("rangeEndMs").toLongLong()-row.value("rangeStartMs").toLongLong()!=row.value("durationMs").toLongLong())))
                    : (row.value("feedUrl").toString().isEmpty() || row.value("sourceUrl").toString().isEmpty())) ||
            row.value("identity").toString().isEmpty() || row.value("title").toString().isEmpty() ||
            (draft && row.value("spokenId").toString().isEmpty()) ||
            (!draft && !QFileInfo(row.value("filepath").toString()).isFile())) {
            emit podcastQueueNotice("Spoken audio or identity is missing. Import or download it again before syncing."); return;
        }
    }
    const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_podcastChecks.insert(token);
    if (draft) { onSpokenInspected(token, m_device->deviceSerial(), episodes, {}, books); return; }
    if (books) emit workerInspectAudiobooks(token, m_device->deviceSerial(), episodes);
    else emit workerInspectPodcasts(token, m_device->deviceSerial(), episodes);
}

void SyncEngine::onPodcastsInspected(const QString &token, const QString &serial,
                                      const QVariantList &episodes, const QString &error) {
    onSpokenInspected(token, serial, episodes, error, false);
}
void SyncEngine::onAudiobooksInspected(const QString &token, const QString &serial,
                                      const QVariantList &parts, const QString &error) {
    onSpokenInspected(token, serial, parts, error, true);
}
void SyncEngine::onSpokenInspected(const QString &token, const QString &serial,
                                   const QVariantList &episodes, const QString &error, bool books) {
    if (!m_podcastChecks.remove(token)) return;
    if (!error.isEmpty()) { emit podcastQueueNotice(error); return; }
    if (!m_device || !m_device->connected() || m_device->deviceSerial() != serial || m_isSyncing) {
        emit podcastQueueNotice("Device state changed; add the episodes again."); return;
    }
    qint64 budget = capacityBudget();
    int added = 0, existing = 0, queued = 0, consumed = 0;
    QVariantList rejected;
    // Admission is whole-book atomic. Never quietly queue just the chapters
    // that fit and leave the ending behind when capacity runs out.
    QSet<QString> booksWithoutSpace;
    if (books) {
        QMap<QString,qint64> costs;
        QMap<QString,QString> titles;
        for (const auto &value : episodes) {
            const auto row = value.toMap();
            if (row.value("onDevice").toBool()) continue;
            const bool present = m_queue.containsAudiobook(row);
            if (present) continue;
            const auto key = row.value("bookKey").toString();
            costs[key] += estimateTrackBytes(row.value("durationMs").toInt(), row.value("needsPreparation").toBool() ? row.value("sourceBytes").toLongLong() : QFileInfo(row.value("filepath").toString()).size());
            titles[key] = row.value("album").toString();
        }
        qint64 remaining = budget;
        for (auto it=costs.cbegin();it!=costs.cend();++it) {
            if (it.value()>remaining) {
                booksWithoutSpace.insert(it.key());
                rejected.append(QVariantMap{{"title",titles.value(it.key())},{"estGB",double(it.value())/(1024*1024*1024)}});
            } else remaining -= it.value();
        }
    }
    m_queue.beginBatch();
    for (const auto &value : episodes) {
        const auto row = value.toMap();
        if (books && booksWithoutSpace.contains(row.value("bookKey").toString())) continue;
        if (!books && QSettings().value("podcastAutoCleanup", false).toBool()
            && !row.value("keepOnDevice").toBool()
            && row.value("devicePlayedSerials").toMap().value(serial).toBool()) { ++consumed; continue; }
        if (row.value("onDevice").toBool()) { ++existing; continue; }
        bool duplicate = books && m_queue.containsAudiobook(row);
        for (const auto &e : m_queue.entries()) {
            if (!books && e.type == "podcast" && e.podcast.value("feedUrl") == row.value("feedUrl") &&
                (e.podcast.value("identity") == row.value("identity") || e.podcast.value("sourceUrl") == row.value("sourceUrl"))) duplicate = true;
        }
        if (duplicate) { ++queued; continue; }
        const auto bytes = estimateTrackBytes(row.value("durationMs").toInt(), row.value("needsPreparation").toBool() ? row.value("sourceBytes").toLongLong() : QFileInfo(row.value("filepath").toString()).size());
        if (bytes > budget) {
            rejected.append(QVariantMap{{"title", row.value("title")}, {"estGB", double(bytes) / (1024*1024*1024)}}); continue;
        }
        if (!(books ? m_queue.addAudiobook(row, bytes) : m_queue.addPodcast(row, bytes)).isEmpty()) { ++added; budget -= bytes; }
    }
    m_queue.endBatch();
    if (added) { stampQueueDevice(); emit queueItemsAdded(added); }
    if (!rejected.isEmpty()) emitCapacityRejected(rejected, added);
    if (existing) emit podcastQueueNotice(QStringLiteral("%1 already on the Zune").arg(existing));
    if (consumed) emit podcastQueueNotice(QStringLiteral("%1 already played on this Zune. Choose Keep on Zune to add again.").arg(consumed));
}

void SyncEngine::onPodcastSendDone(const QString &entryId, bool ok, quint32 id,
                                    const QString &error, bool reused, bool recoveryRequired) {
    onSpokenSendDone(entryId, ok, id, error, reused, false, recoveryRequired);
}
void SyncEngine::onAudiobookSendDone(const QString &entryId, bool ok, quint32 id, const QString &error, bool reused) {
    onSpokenSendDone(entryId, ok, id, error, reused, true);
}
void SyncEngine::onSpokenSendDone(const QString &entryId, bool ok, quint32 id,
                                  const QString &error, bool reused, bool books, bool recoveryRequired) {
    if (!m_isSyncing || entryId != m_currentEntryId || m_entryPos < 0 ||
        m_entries[m_entryPos].value("type") != (books ? "audiobook" : "podcast")) return;
    const auto row = m_entries[m_entryPos];
    if (ok) {
        clearInflight();
        if (!books && m_device && m_device->connected() &&
            m_device->deviceSerial() == m_sendDeviceSerial &&
            m_device->spokenGeneration() == m_sendDeviceGeneration)
            m_device->notePodcastOnDevice(m_sendDeviceGeneration, m_sendDeviceSerial, row, id);
        if (!reused && m_device) m_device->noteBytesWritten(QFileInfo(m_currentTempPath.isEmpty()
            ? row.value("filepath").toString() : m_currentTempPath).size());
        m_queue.setProgress(entryId, 1);
        markEntryTerminal(entryId, reused ? "skipped" : "verified", reused ? "already on the Zune" : error);
        if (!error.isEmpty()) emit podcastQueueNotice(error);
    } else {
        // A zero item ID alone proves nothing: a lost response may conceal an
        // uploaded object. Only the worker's explicit confirmed-cleanup result
        // can retire this marker; unknown/residual writes still require review.
        if (recoveryRequired) retainFailedInflight(id);
        else clearInflight();
        m_cancelled = true; m_lastError = error;
        markEntryTerminal(entryId, "failed", error);
    }
    cleanupCurrentTemp(row.value("filepath").toString());
    if (books) {
        const auto hash = row.value("sourceHash").toString();
        bool needed = false;
        for (int next=m_entryPos+1;next<m_entries.size();++next)
            if (m_entries[next].value("type")=="audiobook" && m_entries[next].value("sourceHash")==hash)
                needed = true;
        if (!needed) m_bookSourceCopies.remove(hash);
    }
    if (m_cancelled) finishSync(false);
    else m_spacing.start();
}
