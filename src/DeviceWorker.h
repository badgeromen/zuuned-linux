#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QString>
#include <QVector>
#include <QVariantList>

#include <atomic>

#include "TrackModel.h"

struct ZuneDevice;

// Everything libzune, on one thread — the C++ equivalent of ZuunedMac's
// `actor MTPService`. The worker OWNS the ZuneDevice handle; the UI-thread
// DeviceService only ever talks to it through queued slots/signals, so
// device operations are serialized by construction: breach, scan, art
// grabs, and (later) the sync queue can never race each other on the USB
// pipe.
class DeviceWorker : public QObject {
    Q_OBJECT

public:
    // libzune's errors for a photo it refused before any device write
    // (photo.c): no object can exist, so the sync goes on without recovery.
    static bool photoRefusedBeforeWrite(const QString &error) {
        return error.startsWith(QLatin1String("Photo is not a JPEG"))
            || error.startsWith(QLatin1String("Cannot read photo:"))
            || error.startsWith(QLatin1String("Could not read the device's photo albums"));
    }

    // How a song send ended (sendDone's outcome). The sync goes on after a
    // refusal that left nothing on the Zune; anything else stops it.
    enum SendOutcome {
        SendSent = 0,
        SendRefused,    // refused, nothing left on the Zune, the connection still answers
        SendStoreFull,  // refused because the Zune is full, nothing left
        SendUncertain,  // an object may be left on the Zune: review before syncing again
        SendAborted,    // cancelled, nothing left
        SendTransport,  // the USB connection failed (nothing left, but stop)
        SendNoDevice,   // no Zune: nothing was attempted
    };
    // Album step progress units of an HD artist's picture session: about as
    // long as sending a dozen songs (October 27 sync: ~50 s per artist).
    static constexpr int kSessionUnits = 12;
    // libzune's error text and the device's answer (zune_autopsy) right
    // after a failed zune_smuggle_track_ex. The uncertain phrases are
    // libzune's (upload.c), as the video path reads them.
    static int classifyFailedSend(const QString &error, quint16 autopsy, bool aborted) {
        if (error.contains(QLatin1String("could not be removed"))
            || error.contains(QLatin1String("may hold an incomplete object")))
            return SendUncertain;
        if (aborted) return SendAborted;
        // Refused before anything reached the Zune (upload.c, track.c).
        if (error.startsWith(QLatin1String("Cannot send "))
            || error.startsWith(QLatin1String("Cannot stat file"))
            || error.startsWith(QLatin1String("File too large for MTP")))
            return SendRefused;
        if (autopsy == 0 || autopsy == 0x02FF || autopsy == 0x2003)   // no answer, transport, session gone
            return SendTransport;
        if (autopsy == 0x2001 || error.isEmpty())   // no refusal to show for it: assume the worst
            return SendUncertain;
        return autopsy == 0x200C ? SendStoreFull : SendRefused;
    }

    struct BreachData {
        bool ok = false;
        QString error;
        // Connected, but the device database could not be read: its lists
        // below are empty because they are unknown, not because the Zune is.
        QString libraryError;
        QString name, model, serial;
        // ZuneDeviceFamily from MTP 0xD21A (0x00=Keel/Zune30, 0x02=Scorpius,
        // 0x03=Draco, 0x06=Pavo/HD, 0xFF=unknown). Drives the video
        // profile auto-detect — the model STRING is just "Zune".
        int family = 0xFF;
        int battery = 0;
        double capacityGB = 0, freeGB = 0;
        QVector<TrackRow> tracks;
        int albumCount = 0, artistCount = 0;
        QVariantList artists, albums, genres;
        QVariantList videos, photos, playlists;
        // Device photo folder-albums: [{itemId, name}] (ZMDB scan)
        QVariantList photoAlbums;
        // Art lives on MTP ALBUM objects, not tracks (the Zune returns
        // "no representative sample" for every track). Map track item →
        // its album object so any art request lands on the right object.
        QHash<quint32, quint32> trackToAlbumArt;
        // Album-object Artist is the best available album owner. Keep it
        // beside the art mapping so imported compilation art uses the same
        // local cache identity as the extracted track metadata when possible.
        QHash<quint32, QString> trackToAlbumArtist;
        // Songs without a real album, by the strict check a sync repairs
        // from (zune_get_orphan_tracks): [{itemId, title}]. The HD files such
        // a song under its own "Unknown Album", which the lenient list above
        // cannot read. Only songs Zuuned recorded sending are repairable.
        QVariantList albumRepairSongs;
    };

    // Called from the C progress-callback thunk (worker thread) —
    // signals are protected, so the thunk routes through this.
    void notifySendProgress(const QString &entryId, double frac) {
        emit sendProgress(entryId, frac);
    }

    // Cross-thread abort: zune_abort only flips a volatile flag on the
    // device struct, safe to call from ANY thread (SyncEngine/UI) while
    // the worker is mid-transfer. Everything else on this class is
    // queued-slot only.
    void requestAbort();
    // Invalidate queued spoken reads/deletes when the facade loses its device.
    void setSpokenGeneration(quint64 generation) { m_spokenGeneration.store(generation); }

public slots:
    void doBreach();
    void doReadSpokenMedia(quint64 generation, quint64 request, const QString &serial);
    void doPurgeSpokenItems(quint64 generation, quint64 request, const QString &serial,
                            const QString &kind, const QVariantList &rows);
    void doSever();
    // Fetch art for an item into cachePath (skips USB if file exists).
    void doGrabArt(quint32 itemId, const QString &cachePath);
    // Photo thumbnail (representative sample → thumbnail → download+resize).
    void doGrabPhotoThumb(quint32 itemId, const QString &cachePath);

    // ── Sync (Phase 5) ──
    // Send one audio file (already MP3/WMA — transcode happens on the
    // engine's pool BEFORE this). artist arg on the wire = albumartist
    // (mac rule). Emits sendProgress during transfer, then sendDone.
    void doInspectAudiobooks(const QString &token, const QString &serial, const QVariantList &parts);
    void doSendAudiobook(const QString &entryId, const QString &filepath, const QVariantMap &part);
    void doInspectPodcastCleanup(quint64 generation, const QString &token, const QString &serial,
                                 const QVariantList &episodes);
    void doPurgePlayedPodcasts(quint64 generation, const QString &token, const QString &serial,
                               const QVariantList &rows);
    void doInspectPodcasts(const QString &token, const QString &serial, const QVariantList &episodes);
    void doSendPodcast(const QString &entryId, const QString &filepath, const QVariantMap &episode);
    void doSendTrack(const QString &entryId, const QString &filepath,
                     const QString &title, const QString &albumartist,
                     const QString &album, const QString &genre,
                     int trackNumber, int durationMs);
    // ── Sync (Phase 6) ──
    // Send one already-transcoded video. Routing (mac MTPService rule):
    // series+episode → smuggle_episode (vendor props 0xDA9A/0xDAB5/0xDAB6),
    // else metagenre 0x23 → clip, 0x21 → other, default → movie.
    // posterPath: local JPEG sent as representative sample ("" = none).
    void doSendVideo(const QString &entryId, const QString &filepath,
                     const QString &objectFilename, const QString &title, int metagenre,
                     const QString &description, const QString &posterPath,
                     const QString &series, int season, int episode);
    // Mac sync phase 2 — buckets: {albumartist, artist, album, genre,
    // trackIds: QVariantList<uint>, artJpegPath: QString?}. Forges
    // artists, merges/creates album objects, links artist to album AND
    // to each track, brands album art.
    void doForgeAlbums(const QVariantList &buckets);
    // Read-only, at sync start: songs no album object references, left by a
    // sync that stopped between its uploads and its album step. Emits
    // orphanTracksFound with [{itemId, title, artist, album, genre,
    // trackNumber, durationMs}] (artist is the album artist sent as Artist).
    void doFindOrphanTracks(const QString &token, const QString &serial, quint64 generation);
    // Zune HD, read-only: every artist entry and its catalog ID, for the
    // picture-repair hint. Emits hdArtistsListed with [{name, handle,
    // catalogGuid (empty for none)}].
    void doListHdArtists(const QString &serial, quint64 generation);
    // Zune HD, read-only: plan the picture repair of these artists with one
    // read of the HD (zune_hd_art_replace_plan_many). requests: [{artist,
    // catalogGuid}]. Emits hdArtistRepairsPlanned with one row per request:
    // {artist, catalogGuid, status, message, albums, songs, oldHandle,
    // plan (QByteArray)}. Nothing is written; the user confirms the plans.
    void doPlanHdArtistRepairs(const QString &token, const QString &serial, quint64 generation,
                               const QVariantList &requests);
    // Zune HD, read-only: the cover of each artist's first album on the HD
    // (earliest year, then title; the first with a cover), for artists the
    // library has no portrait or album cover for. Saved owner-only in
    // hd-art-device-covers/<sha256(serial)>/. Emits hdAlbumCoversRead with
    // [{artist, path, revision ("sha256:<hex>"), album}] for those found.
    void doReadHdAlbumCovers(const QString &serial, quint64 generation, const QStringList &artists);
    // ── Phase 6: device video browsing ──
    // Download one video off the device (Save to Library). Serialized
    // with everything else on this thread — saves queue behind syncs.
    void doExtractVideo(quint32 itemId, const QString &destPath);
    // ── Phase 8: photos both directions ──
    // Send one photo (arm/resize happens inside libzune) into a named
    // device album ("" = root).
    void doSendPhoto(const QString &entryId, const QString &filepath,
                     const QString &albumName);
    // Download one photo / one track off the device (Save to Library +
    // the gallery's full-res resolver).
    void doExtractPhoto(quint32 itemId, const QString &destPath);
    void doExtractTrack(quint32 itemId, const QString &destPath);
    // ── Phase 9: playlists ──
    // Create a playlist on the device (0x9808 path — survives
    // re-index, Keel+Pavo verified). trackIds are DEVICE item ids.
    void doForgePlaylist(const QString &name, const QVariantList &trackIds);
    // Rename an item's display Name (0xDC44) — Zune HD test feature.
    void doRenameItem(quint32 itemId, const QString &newName);
    // Rename the DEVICE (Friendly Name prop 0xD402) — "rename zune".
    void doRenameDevice(const QString &newName);
    // 0x922A pre-transfer notification: item name + batch progress for
    // the device's own sync display. Queued right before each send on
    // this thread, so ordering is inherent. Best-effort.
    void doSyncNotify(const QString &name, int itemIndex, int totalItems);
    // Re-read capacity/free from the DEVICE (GetStorageInfo) — the
    // ground truth after purges, when local accounting has gone stale.
    void doRefreshStorage();
    // Vendor finalize (CleanDataStore → device re-index).
    void doFinalize();
    // The trusted sync session Windows opens before and closes after every
    // sync (libzune zune_open_vault / zune_seal_vault; Zune HD only).
    void doOpenVault();
    void doSealVault();
    // Delete objects (tracks/albums/photos — MTP DeleteObject) by id.
    void doPurgeItems(const QVariantList &itemIds);
    void doPurgeInterruptedVideo(const QString &filename);
    void doPurgeInterruptedObject(const QVariantMap &record);

signals:
    void breachDone(const DeviceWorker::BreachData &data);
    void spokenMediaRead(quint64 generation, quint64 request, const QString &serial,
                        const QVariantList &podcasts, const QVariantList &books,
                        const QString &error);
    void spokenItemsPurged(quint64 generation, quint64 request, const QString &serial,
                           const QVariantList &purgedIds, int failCount,
                           const QString &error);
    void spokenPurgeProgress(quint64 generation, quint64 request, const QString &serial,
                             int current, int total);
    void severDone();
    void artDone(quint32 itemId, const QString &path, bool ok);
    // Staged connection progress ("MTPZ authentication…", 0.4) for the
    // panel's connection bar — mirrors mac connectionStage/Progress.
    void stage(const QString &label, double progress);

    // ── Sync (Phase 5) ──
    void sendProgress(const QString &entryId, double frac);
    void audiobooksInspected(const QString &token, const QString &serial, const QVariantList &parts, const QString &error);
    void audiobookSendDone(const QString &entryId, bool ok, quint32 itemId, const QString &error, bool reused);
    void podcastCleanupInspected(quint64 generation, const QString &token, const QString &serial,
                                 const QVariantList &rows, const QString &error);
    void podcastCleanupProgress(quint64 generation, const QString &token, const QString &serial,
                                quint32 itemId, bool removed);
    void playedPodcastsPurged(quint64 generation, const QString &token, const QString &serial,
                              const QVariantList &purgedRows, const QString &error);
    void podcastsInspected(const QString &token, const QString &serial, const QVariantList &episodes, const QString &error);
    // recoveryRequired may be false only after explicit confirmed cleanup.
    void podcastSendDone(const QString &entryId, bool ok, quint32 itemId, const QString &error, bool reused, bool recoveryRequired = true);
    // error: libzune's message for a failed send; outcome: SendOutcome.
    void sendDone(const QString &entryId, bool ok, quint32 itemId,
                  const QString &autopsyName, const QString &error, int outcome);
    void sendVideoDone(const QString &entryId, bool ok, quint32 itemId,
                       const QString &autopsyName);
    void extractVideoDone(quint32 itemId, const QString &destPath, bool ok);
    // refusal: non-empty when libzune refused the photo before anything
    // reached the device (its reason), so no recovery is needed.
    void sendPhotoDone(const QString &entryId, bool ok, quint32 itemId,
                       const QString &autopsyName, const QString &refusal);
    void extractPhotoDone(quint32 itemId, const QString &destPath, bool ok);
    void extractTrackDone(quint32 itemId, const QString &destPath, bool ok);
    void renameItemDone(quint32 itemId, const QString &newName, bool ok);
    void forgePlaylistDone(const QString &name, quint32 playlistId, bool ok);
    void renameDeviceDone(const QString &newName, bool ok);
    void storageRefreshed(double capacityGB, double freeGB);
    void forgeProgress(int current, int total);
    void forgeDone(int okCount, int failCount);
    void forgeBatchDone(const QString &runToken, int okCount, int failCount);
    void orphanTracksFound(const QString &token, const QString &serial, quint64 generation,
                           const QVariantList &tracks, const QString &error);
    void hdArtworkProgress(const QString &serial, quint64 generation,
                           const QString &runToken, const QString &artist,
                           int acknowledged, int total, const QString &stage);
    void hdArtworkDone(const QString &serial, quint64 generation,
                       const QString &artist, const QVariantMap &result);
    void hdArtistsListed(const QString &serial, quint64 generation,
                         const QVariantList &artists, const QString &error);
    void hdArtistRepairsPlanned(const QString &token, const QString &serial, quint64 generation,
                                const QVariantList &rows, const QString &error);
    void hdAlbumCoversRead(const QString &serial, quint64 generation,
                           const QVariantList &covers, const QString &error);
    // One artist's picture repair ran in this sync's album step:
    // {runToken, status ("repaired", "refused", "unfinished"), message,
    // moved, alreadyMoved, created, oldPresent}.
    void hdArtistRepaired(const QString &serial, quint64 generation,
                          const QString &artist, const QVariantMap &result);
    void finalizeDone(bool ok);
    void purgeProgress(int current, int total);
    void purgeDone(int okCount, int failCount, const QVariantList &purgedIds);
    void interruptedVideoPurged(const QString &filename, bool ok);
    void interruptedObjectPurged(const QString &token, bool ok);

private:
    friend struct PodcastCleanupWorkerTestAccess;
    friend struct HdArtworkWorkerTestAccess;
    friend struct SpokenCoverWorkerTestAccess;
    // One album step. The Zune's album list costs about three transactions
    // per album to read, so it is read once and kept current as albums are
    // made and rewired; the step's progress counts albums and artists.
    // Every model: an album matches by artist and title only (hardware: the
    // HD on 2026-11-14, the Zune 30 on 2026-12-01).
    struct ForgeRun {
        bool read = false;        // the album list was read (or failed to read)
        bool unreadable = false;  // strict read failed: no album is made or changed this run
        struct Album { quint32 id = 0; QString artist, name; QVector<quint32> trackIds; };
        QVector<Album> albums;
        QHash<QString, int> byKey;   // lower(artist \t title) -> albums, made this run included
        int units = 0, done = 0;     // progress: albums, artists, artwork sessions
        QSet<QString> artistsCounted;
    };
    void forgeStep(ForgeRun &run, int units);
    QPair<int, int> forgeAlbumsCore(const QVariantList &buckets,
                                   const QHash<QString, quint32> &artistOverrides = {},
                                   ForgeRun *run = nullptr);
    bool readAlbumIndex(ForgeRun &run);
    // Picture repairs for this Zune, at the start of the album step
    // (DeviceWorkerHdRepair.cpp): runs the confirmed ones, then reads every
    // artist entry to see where each repaired artist stands.
    struct HdRepairs {
        bool any = false;                  // this Zune has repair records
        bool stop = false;                 // the connection is uncertain: sever
        QHash<QString, quint32> overrides; // lower artist -> new entry: albums link there
        QSet<QString> blocked;             // lower artist: no album links (unfinished)
        QSet<QString> oldPresent;          // lower artist: old entry still there
        QList<QVariantMap> repaired;       // records waiting for pictures
        QSet<QString> ranNow;              // lower artist: its repair ran this sync
        QHash<QString, QByteArray> snapshots;  // lower artist -> new entry (raw ZuneHDArtistSnapshot)
        QStringList notices;
    };
    HdRepairs runHdRepairs(const QString &serial, quint64 generation, const QString &runToken,
                           const QSet<QString> &withMusic);
    // The HD took every picture of a repaired artist: its record is done.
    static void finishHdRepair(const QString &serial, const QString &artist);
    ZuneDevice *m_dev = nullptr;
    std::atomic<quint64> m_spokenGeneration{1};
    // Mirror of m_dev for the cross-thread requestAbort() read.
    std::atomic<ZuneDevice *> m_devShared{nullptr};
};

Q_DECLARE_METATYPE(DeviceWorker::BreachData)
