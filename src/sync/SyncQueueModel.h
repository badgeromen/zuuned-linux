#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QHash>
#include <QVector>
#include <QtQml/qqmlregistration.h>

// Sync queue — port of SyncQueueService.swift (itself a port of
// src/sync_queue.c). Tracks (Phase 5) + videos (Phase 6); photo and
// playlist types land with their phases.
//
// Statuses: pending → transcoding → syncing → verified | skipped | failed
struct SyncQueueEntry {
    QString entryId;        // uuid
    QString type;           // "track" | "video"
    QString filepath;
    QString title;
    QString artist;
    QString albumartist;    // falls back to artist at add time (mac rule)
    QString album;
    QString genre;
    int trackNumber = 0;
    int discNumber = 0;
    int year = 0;
    int durationMs = 0;
    qint64 libraryId = -1;
    QString status = QStringLiteral("pending");
    double progress = 0.0;
    QString statusNote;

    QVariantMap audiobook;
    QVariantMap podcast;    // feed/GUID/source identity, kept separate from music

    // Video-only (SyncQueueEntry.swift video fields)
    QString videoSeries;
    int videoSeason = 0;
    int videoEpisode = 0;
    QString videoDescription;
    QString videoPosterPath;   // local poster jpeg for device art
    QString videoCategory;     // "tv" | "movie" | "music_video" | "other"

    // Post-transcode size estimate (capacity gate + queue readout).
    qint64 estimatedBytes = 0;
};

class SyncQueueModel : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Sum of post-transcode estimates over entries that will actually
    // sync (pending + failed, the re-arm set). Drives the queue tab's
    // "~X GB queued" readout and the engine's capacity gate.
    Q_PROPERTY(double pendingEstimatedBytes READ pendingEstimatedBytes
                   NOTIFY estimateChanged)

public:
    enum Roles {
        EntryIdRole = Qt::UserRole + 1,
        TypeRole,
        FilepathRole,
        TitleRole,
        ArtistRole,
        AlbumArtistRole,
        AlbumRole,
        GenreRole,
        TrackNumberRole,
        DurationMsRole,
        LibraryIdRole,
        StatusRole,
        ProgressRole,
        StatusNoteRole,
        // Video entries (Phase 6): poster for the queue row art cell,
        // series for the subtitle line.
        PosterPathRole,
        SeriesRole,
        // Collapsible-group support: episodes share a key per
        // series+season, tracks per albumartist+album, singles are
        // their own key.
        GroupKeyRole,
        DiscNumberRole,
        YearRole,
    };

    using QAbstractListModel::QAbstractListModel;

    // While a batch defers its new rows, views see only the rows already
    // announced; endBatch announces the rest in one insert (or one reset).
    int rowCount(const QModelIndex &parent = {}) const override {
        if (parent.isValid()) return 0;
        return m_viewRows >= 0 ? m_viewRows : int(m_entries.size());
    }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return queueRoleNames(); }
    static QHash<int, QByteArray> queueRoleNames();

    int count() const { return m_entries.size(); }
    double pendingEstimatedBytes() const;

    // Mac dedup: libraryId>=0 match OR filepath OR title+artist.
    // Returns the new entry's id, or empty when deduplicated/invalid.
    QString addTrack(const QString &filepath, const QString &title,
                     const QString &artist, const QString &albumartist,
                     const QString &album, const QString &genre,
                     int trackNumber, int durationMs, qint64 libraryId,
                     qint64 estimatedBytes = 0, int discNumber = 0, int year = 0);

    // Photo entry (dedup: filepath). `album` = device album name AND
    // the queue group.
    QString addPhoto(const QString &filepath, const QString &filename,
                     const QString &album, qint64 libraryId = -1,
                     qint64 estimatedBytes = 0);

    // Video entry (dedup: filepath). displayName rides in `title`.
    QString addVideo(const QString &filepath, const QString &displayName,
                     const QString &description, const QString &posterPath,
                     const QString &series, int season, int episode,
                     const QString &category, qint64 libraryId,
                     qint64 estimatedBytes = 0);

    // Playlist forge entry (UX-2 ride-along sync) — the member list
    // lives in the ENGINE keyed by the returned entryId; this row is
    // the queue's visible representation. Dedup: playlist name.
    bool containsAudiobook(const QVariantMap &part) const;
    QString addAudiobook(const QVariantMap &part, qint64 estimatedBytes);
    QString addPodcast(const QVariantMap &episode, qint64 estimatedBytes);
    // Transient display-only actions. Never persisted, re-armed or uploaded.
    QString addPodcastRemoval(const QVariantMap &episode);
    void clearPodcastRemovals();

    QString addPlaylistEntry(const QString &name, int trackCount);

    // A1 queue persistence: re-insert a saved entry verbatim (keeps its
    // entryId so engine-side playlist member lists stay wired).
    void restoreEntry(const SyncQueueEntry &e);

    void removeEntry(const QString &entryId);
    void clearQueue();
    // Post-sync sweep: drop verified/skipped entries, KEEP failed ones
    // visible for retry (pressing sync re-arms them).
    void removeCompleted();
    QVector<SyncQueueEntry> entries() const { return m_entries; }

    void setStatus(const QString &entryId, const QString &status,
                   const QString &note = QString());
    void updateSpokenPayload(const QString &entryId, const QVariantMap &payload, qint64 estimatedBytes);
    void setProgress(const QString &entryId, double frac);
    // Display-only artist completion: uploaded audio stays verified for dedup
    // and recovery. Never persist/re-arm it merely because artwork is pending.
    void setArtistCompletion(const QString &entryId, const QString &note, bool warning = false);
    void settleArtistCompletions(bool success);
    void clearArtistCompletions();
    int pendingArtistCount() const;


    // Collapsible groups for the queue panel: one summary per group in
    // queue order — {key, kind: "series"|"album"|"single", title,
    // subtitle, count, doneCount, failedCount, notSentCount (failed rows
    // left unsent when sending stopped early), firstEntryId, posterPath,
    // artist, album, filepath, entryIds}. Entries insert ADJACENT to
    // their group (see add*), so groups are always contiguous and the
    // first member can render the header.
    Q_INVOKABLE QVariantList groupSummary() const;
    // One group's summary (same fields as groupSummary, without entryIds),
    // read in O(group size). Empty when no entry has that key.
    Q_INVOKABLE QVariantMap groupInfo(const QString &groupKey) const;
    // Remove a whole group (header ✕).
    Q_INVOKABLE void removeGroup(const QString &groupKey);
    static QString groupKeyFor(const SyncQueueEntry &e);

    // Row accessors for the queue panel's display model. Rows are the
    // model's own (announced) rows, 0 <= row < rowCount().
    const SyncQueueEntry &entryAt(int row) const { return m_entries[row]; }
    const QString &groupKeyAt(int row) const { return m_rowKeys[row]; }
    QString statusAt(int row) const { return displayStatus(m_entries[row]); }
    QVariant dataAt(int row, int role) const;
    // Row of an entry, or -1. Hash lookup; rebuilt after rows move.
    int rowOfEntry(const QString &entryId) const { return indexOfEntry(entryId); }

    // Bulk-add batching: countChanged/estimateChanged fire ONCE at
    // endBatch instead of per row. Without this, queueing a 599-episode
    // show rebuilt the QML group summary ~1200 times and froze the UI.
    // Rows added inside a batch reach views together at endBatch: one
    // insert range when they all landed after the existing rows, a few
    // single inserts when some joined earlier groups, and one model reset
    // when many did.
    void beginBatch() { m_batching = true; }
    void endBatch();

    // Restore-time source check. A saved entry is dropped only when its
    // file is gone while the folder that held it is present: an offline
    // network mount (the folder missing, or an empty mount point) keeps
    // its entries, and sync checks every file again anyway. One check per
    // folder; the file itself is only looked at when its folder is there.
    class SourceCheck {
    public:
        bool provenGone(const QString &filepath);
    private:
        QHash<QString, bool> m_folderPresent;
    };

signals:
    void countChanged();
    void estimateChanged();

private:
    int indexOfEntry(const QString &entryId) const;
    void insertGrouped(SyncQueueEntry &&e);
    QString displayStatus(const SyncQueueEntry &entry) const;
    struct ArtistCompletion { QString note; bool warning; };
    QHash<QString, ArtistCompletion> m_artistCompletion;
    QVector<SyncQueueEntry> m_entries;
    QVector<QString> m_rowKeys;     // group key of each row, kept with m_entries
    bool m_batching = false;
    bool m_batchDirty = false;

    // ── Indexes (adds were a full scan per add: quadratic at 5000 rows) ──
    // Groups in row order. While every group is contiguous an add finds its
    // place from the span alone; otherwise it falls back to the scan.
    // Built lazily (also from const readers), so mutable.
    struct GroupSpan { int start = 0; int count = 0; };
    mutable QVector<GroupSpan> m_spans;
    mutable QHash<QString, int> m_spanOf;   // key → index in m_spans
    mutable bool m_contiguous = true;
    // Duplicate checks of addTrack/addVideo/addPhoto, as counts per value.
    struct TrackTuple {
        QString album, title, artist;
        int disc = 0, track = 0;
        friend bool operator==(const TrackTuple &, const TrackTuple &) = default;
        friend size_t qHash(const TrackTuple &t, size_t seed = 0) noexcept {
            return qHashMulti(seed, t.album, t.title, t.artist, t.disc, t.track);
        }
    };
    mutable QHash<QString, int> m_paths;
    mutable QHash<qint64, int> m_trackLibraryIds;
    mutable QHash<TrackTuple, int> m_trackTuples;         // every track entry
    mutable QHash<TrackTuple, int> m_unlinkedTrackTuples; // track entries without a library id
    mutable bool m_indexValid = false;      // groups + duplicate checks
    mutable QHash<QString, int> m_rowById;
    mutable bool m_rowByIdValid = false;
    void ensureIndex() const;
    void indexEntry(const SyncQueueEntry &e) const;
    void invalidateIndex() { m_indexValid = false; m_rowByIdValid = false; }
    bool isDuplicatePath(const QString &filepath);

    // ── Row changes and what views are told ──
    int m_viewRows = -1;            // >= 0 while a batch holds back new rows
    bool m_resetting = false;       // inside a batch's model reset
    int m_batchMiddleInserts = 0;
    void insertRow(int at, SyncQueueEntry &&e, const QString &key);
    void indexInsertedRow(int at, const QString &key, bool tail);
    void removeRowRange(int first, int last);
    void flushHeldRows();
    void notifyRows(int first, int last, const QList<int> &roles);
};
