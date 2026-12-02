#include "SyncQueueModel.h"

#include <QDir>
#include <QFileInfo>
#include <QUuid>
#include <QSet>

#include <algorithm>

namespace {
// A batch that puts more rows than this into earlier groups tells views
// with one reset instead of one insert per row.
constexpr int kBatchMiddleInsertLimit = 64;
}

QVariant SyncQueueModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    return dataAt(index.row(), role);
}

QVariant SyncQueueModel::dataAt(int row, int role) const {
    if (row < 0 || row >= m_entries.size())
        return {};
    const SyncQueueEntry &e = m_entries[row];
    switch (role) {
    case EntryIdRole:     return e.entryId;
    case TypeRole:        return e.type;
    case FilepathRole:    return e.filepath;
    case TitleRole:       return e.title;
    case ArtistRole:      return e.artist;
    case AlbumArtistRole: return e.albumartist;
    case AlbumRole:       return e.album;
    case GenreRole:       return e.genre;
    case TrackNumberRole: return e.trackNumber;
    case DiscNumberRole: return e.discNumber;
    case YearRole: return e.year;
    case DurationMsRole:  return e.durationMs;
    case LibraryIdRole:   return double(e.libraryId);
    case StatusRole:      return displayStatus(e);
    case ProgressRole:    return e.progress;
    case StatusNoteRole:  return m_artistCompletion.contains(e.entryId) ? m_artistCompletion.value(e.entryId).note : e.statusNote;
    case PosterPathRole:  return e.videoPosterPath;
    case SeriesRole:      return e.videoSeries;
    case GroupKeyRole:    return m_rowKeys[row];
    }
    return {};
}

QString SyncQueueModel::displayStatus(const SyncQueueEntry &entry) const {
    if (entry.status == "verified" && m_artistCompletion.contains(entry.entryId))
        return m_artistCompletion.value(entry.entryId).warning ? "artwork-warning" : "artist-pending";
    return entry.status;
}

void SyncQueueModel::setArtistCompletion(const QString &id, const QString &note, bool warning) {
    const int row = indexOfEntry(id);
    if (row < 0) return;
    if (note.isEmpty()) m_artistCompletion.remove(id);
    else m_artistCompletion.insert(id, {note, warning});
    notifyRows(row, row, {StatusRole, StatusNoteRole});
}
void SyncQueueModel::clearArtistCompletions() {
    m_artistCompletion.clear();
    if (!m_entries.isEmpty()) notifyRows(0, int(m_entries.size()) - 1, {StatusRole, StatusNoteRole});
}
void SyncQueueModel::settleArtistCompletions(bool success) {
    const auto ids=m_artistCompletion.keys();
    for (const auto &id : ids) if (!m_artistCompletion.value(id).warning)
        setArtistCompletion(id, success ? QString() : QStringLiteral("Music sent; artist setup incomplete"), !success);
}
int SyncQueueModel::pendingArtistCount() const {
    QSet<QString> artists;
    for (const auto &entry : m_entries) if (displayStatus(entry)=="artist-pending")
        artists.insert((entry.albumartist.isEmpty()?entry.artist:entry.albumartist).toLower());
    return artists.size();
}

QString SyncQueueModel::groupKeyFor(const SyncQueueEntry &e) {
    if (e.type == QLatin1String("podcast-removal"))
        return QStringLiteral("podcast-removal\x01") + e.podcast.value("feedUrl").toString();
    if (e.type == QLatin1String("audiobook"))
        return QStringLiteral("audiobook\x01") + (e.audiobook.value("bookId").toString().isEmpty()
            ? e.audiobook.value("bookKey").toString() : e.audiobook.value("bookId").toString());
    if (e.type == QLatin1String("podcast"))
        return QStringLiteral("podcast\x01") + e.podcast.value("feedUrl").toString();
    if (e.type == QLatin1String("video") && !e.videoSeries.isEmpty()
        && e.videoEpisode > 0)
        return QStringLiteral("s\x01%1\x01%2")
            .arg(e.videoSeries.toLower()).arg(e.videoSeason);
    if (e.type == QLatin1String("track") && !e.album.isEmpty())
        return QStringLiteral("a\x01%1\x01%2")
            .arg(e.albumartist.toLower(), e.album.toLower());
    if (e.type == QLatin1String("photo"))
        return QStringLiteral("p\x01")
            + (e.album.isEmpty() ? QStringLiteral("photos")
                                 : e.album.toLower());
    return QStringLiteral("i\x01") + e.entryId;   // its own group of one
}

QHash<int, QByteArray> SyncQueueModel::queueRoleNames() {
    return {
        {EntryIdRole, "entryId"},
        {TypeRole, "type"},
        {FilepathRole, "filepath"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {AlbumArtistRole, "albumartist"},
        {AlbumRole, "album"},
        {GenreRole, "genre"},
        {TrackNumberRole, "trackNumber"},
        {DiscNumberRole, "discNumber"},
        {YearRole, "year"},
        {DurationMsRole, "durationMs"},
        {LibraryIdRole, "libraryId"},
        {StatusRole, "status"},
        {ProgressRole, "progress"},
        {StatusNoteRole, "statusNote"},
        {PosterPathRole, "posterPath"},
        {SeriesRole, "series"},
        {GroupKeyRole, "groupKey"},
    };
}

// Insert keeping groups CONTIGUOUS: after the last entry sharing the
// group key, else at the end. Contiguity is what lets the first member
// render the collapsible header (and makes syncs run show-by-show).
// Album tracks go before the first group member they sort ahead of.
void SyncQueueModel::insertGrouped(SyncQueueEntry &&e) {
    ensureIndex();
    const QString key = groupKeyFor(e);
    const bool sortedTrack = e.type == QLatin1String("track") && !e.album.isEmpty();
    int at = m_entries.size();
    int first = 0;
    if (m_contiguous) {
        // Every member of a group lies inside its span.
        const auto span = m_spanOf.constFind(key);
        if (span != m_spanOf.constEnd()) {
            first = m_spans[span.value()].start;
            at = first + m_spans[span.value()].count;
        }
    } else {
        for (int i = m_entries.size() - 1; i >= 0; i--) {
            if (m_rowKeys[i] == key) {
                at = i + 1;
                break;
            }
        }
    }
    if (sortedTrack) {
        const int disc = e.discNumber > 0 ? e.discNumber : 1;
        for (int i = first; i < at; ++i) {
            if (m_rowKeys[i] != key) continue;
            const auto &other = m_entries[i];
            const int otherDisc = other.discNumber > 0 ? other.discNumber : 1;
            if (disc < otherDisc || (disc == otherDisc && e.trackNumber > 0
                && other.trackNumber > 0 && e.trackNumber < other.trackNumber)) {
                at = i;
                break;
            }
        }
    }
    insertRow(at, std::move(e), key);
    if (m_batching) {
        m_batchDirty = true;
        return;
    }
    emit countChanged();
    emit estimateChanged();
}

// Puts one entry at `at`, keeps the indexes current and tells views (or,
// inside a batch, holds the news for endBatch). Rows and indexes change
// together before any view hears of it: views read groupInfo() from their
// notification handlers.
void SyncQueueModel::insertRow(int at, SyncQueueEntry &&e, const QString &key) {
    const bool tail = at == m_entries.size();
    const auto apply = [&] {
        m_entries.insert(at, std::move(e));
        m_rowKeys.insert(at, key);
        indexInsertedRow(at, key, tail);
    };
    if (!m_batching) {
        beginInsertRows({}, at, at);
        apply();
        endInsertRows();
    } else if (m_resetting) {
        apply();
    } else {
        if (m_viewRows < 0)
            m_viewRows = m_entries.size();
        if (at >= m_viewRows) {
            apply();                  // after every announced row: endBatch tells
        } else if (++m_batchMiddleInserts > kBatchMiddleInsertLimit) {
            beginResetModel();
            m_resetting = true;
            m_viewRows = -1;
            apply();
        } else {
            beginInsertRows({}, at, at);
            apply();
            ++m_viewRows;
            endInsertRows();
        }
    }
}

void SyncQueueModel::indexInsertedRow(int at, const QString &key, bool tail) {
    if (m_rowByIdValid) {
        if (tail) m_rowById.insert(m_entries[at].entryId, at);
        else m_rowByIdValid = false;
    }
    if (!m_indexValid)
        return;
    indexEntry(m_entries[at]);
    if (!m_contiguous)
        return;
    const auto span = m_spanOf.constFind(key);
    if (span == m_spanOf.constEnd()) {
        if (!tail) { m_indexValid = false; return; }
        m_spanOf.insert(key, m_spans.size());
        m_spans.append({at, 1});
        return;
    }
    GroupSpan &group = m_spans[span.value()];
    if (at < group.start || at > group.start + group.count) {
        m_indexValid = false;         // cannot happen while groups are contiguous
        return;
    }
    ++group.count;
    for (int i = span.value() + 1; i < m_spans.size(); ++i)
        ++m_spans[i].start;
}

// Removes rows [first, last] in one step. Indexes rebuild on the next add.
void SyncQueueModel::removeRowRange(int first, int last) {
    flushHeldRows();
    beginRemoveRows({}, first, last);
    for (int i = first; i <= last; ++i)
        m_artistCompletion.remove(m_entries[i].entryId);
    m_entries.remove(first, last - first + 1);
    m_rowKeys.remove(first, last - first + 1);
    invalidateIndex();                // before views read the queue again
    endRemoveRows();
}

// A batch's held rows reach views now (before any removal, and at endBatch).
void SyncQueueModel::flushHeldRows() {
    if (m_resetting) {
        m_resetting = false;
        m_viewRows = -1;
        endResetModel();
    } else if (m_viewRows >= 0) {
        const int first = m_viewRows;
        const int last = int(m_entries.size()) - 1;
        if (first <= last) {
            beginInsertRows({}, first, last);
            m_viewRows = -1;
            endInsertRows();
        }
    }
    m_viewRows = -1;
    m_batchMiddleInserts = 0;
}

// dataChanged for announced rows only: held rows arrive with fresh data.
void SyncQueueModel::notifyRows(int first, int last, const QList<int> &roles) {
    if (m_resetting)
        return;
    last = std::min(last, rowCount() - 1);
    if (first > last)
        return;
    emit dataChanged(index(first), index(last), roles);
}

void SyncQueueModel::ensureIndex() const {
    if (m_indexValid)
        return;
    m_spans.clear();
    m_spanOf.clear();
    m_contiguous = true;
    m_paths.clear();
    m_trackLibraryIds.clear();
    m_trackTuples.clear();
    m_unlinkedTrackTuples.clear();
    for (int i = 0; i < m_entries.size(); ++i) {
        const QString &key = m_rowKeys[i];
        if (!m_contiguous) {
            // spans are not used once a group is split
        } else if (i > 0 && m_rowKeys[i - 1] == key) {
            ++m_spans.last().count;
        } else if (m_spanOf.contains(key)) {
            m_contiguous = false;     // a group split in two: scan instead
        } else {
            m_spanOf.insert(key, m_spans.size());
            m_spans.append({i, 1});
        }
        indexEntry(m_entries[i]);
    }
    m_indexValid = true;
}

void SyncQueueModel::indexEntry(const SyncQueueEntry &e) const {
    if (!e.filepath.isEmpty())
        ++m_paths[e.filepath];
    if (e.type != QLatin1String("track"))
        return;
    ++m_trackLibraryIds[e.libraryId];
    const TrackTuple tuple{e.album, e.title, e.artist, e.discNumber, e.trackNumber};
    ++m_trackTuples[tuple];
    if (e.libraryId < 0)
        ++m_unlinkedTrackTuples[tuple];
}

bool SyncQueueModel::isDuplicatePath(const QString &filepath) {
    ensureIndex();
    return m_paths.contains(filepath);
}

void SyncQueueModel::endBatch() {
    if (!m_batching)
        return;
    m_batching = false;
    flushHeldRows();
    if (m_batchDirty) {
        m_batchDirty = false;
        emit countChanged();
        emit estimateChanged();
    }
}

namespace {
// One group's running totals. The map is built once from them (rebuilding
// it per entry copied the growing id list each time: quadratic per group).
struct GroupTally {
    int first = -1;
    int count = 0, done = 0, pending = 0, warning = 0, failed = 0, notSent = 0;
};
}

QVariantMap SyncQueueModel::groupInfo(const QString &groupKey) const {
    GroupTally tally;
    const auto add = [&](int i) {
        const SyncQueueEntry &e = m_entries[i];
        const auto status = displayStatus(e);
        if (tally.first < 0) tally.first = i;
        ++tally.count;
        if (status == QLatin1String("artist-pending")) ++tally.pending;
        if (status == QLatin1String("artwork-warning")) ++tally.warning;
        if (status == QLatin1String("verified") || e.status == QLatin1String("sent")
            || e.status == QLatin1String("skipped") || e.status == QLatin1String("removed"))
            ++tally.done;
        if (e.status == QLatin1String("failed") || e.status == QLatin1String("removal-unconfirmed"))
            ++tally.failed;
        // Left unsent when sending stopped early (still failed, re-armed).
        if (e.status == QLatin1String("failed") && e.statusNote.startsWith(QLatin1String("not sent:")))
            ++tally.notSent;
    };
    ensureIndex();
    const auto span = m_contiguous ? m_spanOf.constFind(groupKey) : m_spanOf.constEnd();
    if (span != m_spanOf.constEnd()) {
        const GroupSpan &group = m_spans[span.value()];
        for (int i = group.start; i < group.start + group.count; ++i) add(i);
    } else {
        for (int i = 0; i < m_entries.size(); ++i)
            if (m_rowKeys[i] == groupKey) add(i);
    }
    if (tally.first < 0)
        return {};
    const SyncQueueEntry &e = m_entries[tally.first];
    QString kind = QStringLiteral("single");
    QString title = e.title;
    QString subtitle;
    if (e.type == "podcast-removal") {
        kind = "podcast-removals";
        title = e.album.isEmpty() ? QStringLiteral("Played podcasts") : e.album;
        subtitle = "remove from Zune";
    } else if (e.type == "audiobook") {
        kind = "audiobooks"; title = e.album; subtitle = "audiobook";
    } else if (e.type == "podcast") {
        kind = "podcasts"; title = e.album; subtitle = "podcast";
    } else if (groupKey.startsWith(QLatin1String("s\x01"))) {
        kind = QStringLiteral("series");
        // Keep the season at the start of the second line. Narrow
        // panels can elide a long show name without hiding its season.
        title = e.videoSeries;
        subtitle = e.videoSeason > 0
            ? QStringLiteral("Season %1").arg(e.videoSeason)
            : QStringLiteral("Specials");
    } else if (groupKey.startsWith(QLatin1String("a\x01"))) {
        kind = QStringLiteral("album");
        title = e.album;
        subtitle = e.albumartist;
    } else if (groupKey.startsWith(QLatin1String("p\x01"))) {
        kind = QStringLiteral("photos");
        title = e.album.isEmpty() ? QStringLiteral("photos") : e.album;
        subtitle = QStringLiteral("photo album");
    }
    return QVariantMap{
        {"key", groupKey},
        {"kind", kind},
        {"title", title},
        {"subtitle", subtitle},
        {"count", tally.count},
        {"doneCount", tally.done},
        {"artistPendingCount", tally.pending},
        {"artworkWarningCount", tally.warning},
        {"failedCount", tally.failed},
        {"notSentCount", tally.notSent},
        {"firstEntryId", e.entryId},
        {"posterPath", e.videoPosterPath},
        {"artist", e.albumartist.isEmpty() ? e.artist : e.albumartist},
        {"album", e.album},
        {"filepath", e.filepath},
    };
}

QVariantList SyncQueueModel::groupSummary() const {
    // Groups in order of their first entry, each summarized once.
    QVector<QString> order;
    QHash<QString, QVariantList> ids;
    for (int i = 0; i < m_entries.size(); ++i) {
        auto it = ids.find(m_rowKeys[i]);
        if (it == ids.end()) {
            order.append(m_rowKeys[i]);
            it = ids.insert(m_rowKeys[i], {});
        }
        it->append(m_entries[i].entryId);
    }
    QVariantList out;
    out.reserve(order.size());
    for (const QString &key : order) {
        QVariantMap group = groupInfo(key);
        group.insert(QStringLiteral("entryIds"), ids.value(key));
        out.append(group);
    }
    return out;
}

void SyncQueueModel::removeCompleted() {
    bool removed = false;
    const auto done = [this](int i) {
        const QString &st = m_entries[i].status;
        return !m_artistCompletion.contains(m_entries[i].entryId)
            && (st == QLatin1String("verified") || st == QLatin1String("skipped"));
    };
    // Each run of finished rows leaves in one step (a whole sync: one).
    for (int i = m_entries.size() - 1; i >= 0; i--) {
        if (!done(i)) continue;
        int first = i;
        while (first > 0 && done(first - 1)) --first;
        removeRowRange(first, i);
        removed = true;
        i = first;
    }
    if (removed) {
        emit countChanged();
        emit estimateChanged();
    }
}

void SyncQueueModel::removeGroup(const QString &groupKey) {
    bool removed = false;
    for (int i = m_entries.size() - 1; i >= 0; i--) {
        if (m_rowKeys[i] != groupKey) continue;
        int first = i;
        while (first > 0 && m_rowKeys[first - 1] == groupKey) --first;
        removeRowRange(first, i);
        removed = true;
        i = first;
    }
    if (removed) {
        emit countChanged();
        emit estimateChanged();
    }
}

double SyncQueueModel::pendingEstimatedBytes() const {
    qint64 sum = 0;
    for (const SyncQueueEntry &e : m_entries)
        if (e.type != QLatin1String("podcast-removal") &&
            (e.status == QLatin1String("pending")
            || e.status == QLatin1String("failed")))
            sum += e.estimatedBytes;
    return double(sum);
}

QString SyncQueueModel::addTrack(const QString &filepath, const QString &title,
                                 const QString &artist, const QString &albumartist,
                                 const QString &album, const QString &genre,
                                 int trackNumber, int durationMs, qint64 libraryId,
                                 qint64 estimatedBytes, int discNumber, int year) {
    if (filepath.isEmpty())
        return {};

    // Mac dedup rules (SyncQueueService.isDuplicate): same library id,
    // same file, or the same album/disc/track/title/artist when either
    // side has no library id.
    ensureIndex();
    if (libraryId >= 0 && m_trackLibraryIds.contains(libraryId))
        return {};
    if (m_paths.contains(filepath))
        return {};
    if (!title.isEmpty() && !artist.isEmpty()) {
        const TrackTuple tuple{album, title, artist, discNumber, trackNumber};
        if ((libraryId < 0 ? m_trackTuples : m_unlinkedTrackTuples).contains(tuple))
            return {};
    }

    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = QStringLiteral("track");
    e.filepath = filepath;
    e.title = title;
    e.artist = artist;
    e.albumartist = albumartist.isEmpty() ? artist : albumartist; // mac rule
    e.album = album;
    e.genre = genre;
    e.trackNumber = trackNumber;
    e.discNumber = qMax(0, discNumber);
    e.year = qMax(0, year);
    e.durationMs = durationMs;
    e.libraryId = libraryId;
    e.estimatedBytes = estimatedBytes;

    const QString id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}

QString SyncQueueModel::addVideo(const QString &filepath, const QString &displayName,
                                 const QString &description, const QString &posterPath,
                                 const QString &series, int season, int episode,
                                 const QString &category, qint64 libraryId,
                                 qint64 estimatedBytes) {
    if (filepath.isEmpty())
        return {};

    // Mac dedup rule for videos: filepath only.
    if (isDuplicatePath(filepath))
        return {};

    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = QStringLiteral("video");
    e.filepath = filepath;
    // Untitled episode → "S04E12" (row-legible); untitled movie → file
    // name. Never the show's title on every row.
    if (!displayName.isEmpty())
        e.title = displayName;
    else if (!series.isEmpty() && episode > 0)
        e.title = QStringLiteral("S%1E%2")
                      .arg(season, 2, 10, QLatin1Char('0'))
                      .arg(episode, 2, 10, QLatin1Char('0'));
    else
        e.title = filepath.section(QLatin1Char('/'), -1);
    e.libraryId = libraryId;
    e.videoSeries = series;
    e.videoSeason = season;
    e.videoEpisode = episode;
    e.videoDescription = description;
    e.videoPosterPath = posterPath;
    e.videoCategory = category;
    e.estimatedBytes = estimatedBytes;

    const QString id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}

QString SyncQueueModel::addPhoto(const QString &filepath, const QString &filename,
                                 const QString &album, qint64 libraryId,
                                 qint64 estimatedBytes) {
    if (filepath.isEmpty())
        return {};
    // Photo dedup: filepath only (same rule as videos).
    if (isDuplicatePath(filepath))
        return {};

    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = QStringLiteral("photo");
    e.filepath = filepath;
    e.title = filename.isEmpty()
        ? filepath.section(QLatin1Char('/'), -1) : filename;
    e.album = album;   // device album name — also the queue group
    e.libraryId = libraryId;
    e.estimatedBytes = estimatedBytes;

    const QString id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}

void SyncQueueModel::restoreEntry(const SyncQueueEntry &e) {
    if (e.type == QLatin1String("podcast-removal") || e.type == QLatin1String("hd-artwork")) return;
    if (e.entryId.isEmpty())
        return;
    // No dedup here — the saved queue IS the truth being restored.
    SyncQueueEntry copy = e;
    insertGrouped(std::move(copy));
}

QString SyncQueueModel::addPlaylistEntry(const QString &name, int trackCount) {
    if (name.isEmpty())
        return {};
    // Dedup: one queued forge per playlist name.
    for (const SyncQueueEntry &e : std::as_const(m_entries))
        if (e.type == QLatin1String("playlist") && e.title == name)
            return {};

    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = QStringLiteral("playlist");
    e.title = name;
    // The queue row's subtitle slot — membership count, not an artist.
    e.artist = QStringLiteral("playlist · %1 tracks").arg(trackCount);

    const QString id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}

void SyncQueueModel::removeEntry(const QString &entryId) {
    const int i = indexOfEntry(entryId);
    if (i < 0)
        return;
    removeRowRange(i, i);
    emit countChanged();
    emit estimateChanged();
}

void SyncQueueModel::clearQueue() {
    m_artistCompletion.clear();
    if (m_entries.isEmpty())
        return;
    flushHeldRows();
    beginResetModel();
    m_entries.clear();
    m_rowKeys.clear();
    invalidateIndex();
    endResetModel();
    emit countChanged();
    emit estimateChanged();
}

void SyncQueueModel::setStatus(const QString &entryId, const QString &status,
                               const QString &note) {
    const int i = indexOfEntry(entryId);
    if (i < 0)
        return;
    m_entries[i].status = status;
    m_entries[i].statusNote = note;
    notifyRows(i, i, {StatusRole, StatusNoteRole});
    // Status moves entries in/out of the pending+failed estimate scope.
    emit estimateChanged();
}

void SyncQueueModel::setProgress(const QString &entryId, double frac) {
    const int i = indexOfEntry(entryId);
    if (i < 0)
        return;
    m_entries[i].progress = std::clamp(frac, 0.0, 1.0);
    notifyRows(i, i, {ProgressRole});
}

int SyncQueueModel::indexOfEntry(const QString &entryId) const {
    if (!m_rowByIdValid) {
        m_rowById.clear();
        m_rowById.reserve(m_entries.size());
        for (int i = 0; i < m_entries.size(); i++)
            m_rowById.insert(m_entries[i].entryId, i);
        m_rowByIdValid = true;
    }
    return m_rowById.value(entryId, -1);
}

QString SyncQueueModel::addPodcast(const QVariantMap &episode, qint64 bytes) {
    const auto feed = episode.value("feedUrl").toString();
    const auto identity = episode.value("identity").toString();
    if (feed.isEmpty() || identity.isEmpty() || (episode.value("filepath").toString().isEmpty() && !episode.value("needsPreparation").toBool())) return {};
    for (const auto &e : std::as_const(m_entries))
        if (e.type == "podcast" && e.podcast.value("feedUrl") == feed &&
            (e.podcast.value("identity") == identity || e.podcast.value("sourceUrl") == episode.value("sourceUrl"))) return {};
    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = "podcast"; e.podcast = episode;
    e.filepath = episode.value("filepath").toString();
    e.title = episode.value("title").toString();
    e.artist = episode.value("artist").toString();
    e.album = episode.value("album").toString();
    e.durationMs = episode.value("durationMs").toInt();
    e.videoPosterPath = episode.value("posterPath").toString();
    e.estimatedBytes = bytes;
    const auto id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}

QString SyncQueueModel::addAudiobook(const QVariantMap &episode, qint64 bytes) {
    const auto feed = episode.value("bookKey").toString();
    const auto identity = episode.value("identity").toString();
    if (feed.isEmpty() || identity.isEmpty() || (episode.value("filepath").toString().isEmpty() && !episode.value("needsPreparation").toBool())) return {};
    if (containsAudiobook(episode)) return {};
    SyncQueueEntry e;
    e.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.type = "audiobook"; e.audiobook = episode;
    e.filepath = episode.value("filepath").toString();
    e.title = episode.value("title").toString();
    e.artist = episode.value("artist").toString();
    e.album = episode.value("album").toString();
    e.durationMs = episode.value("durationMs").toInt();
    e.videoPosterPath = episode.value("posterPath").toString();
    e.estimatedBytes = bytes;
    const auto id = e.entryId;
    insertGrouped(std::move(e));
    return id;
}


void SyncQueueModel::updateSpokenPayload(const QString &entryId, const QVariantMap &payload, qint64 bytes) {
    const int i = indexOfEntry(entryId);
    if (i < 0 || (m_entries[i].type != "podcast" && m_entries[i].type != "audiobook")) return;
    auto &entry = m_entries[i];
    if (entry.type == "audiobook") entry.audiobook = payload;
    else entry.podcast = payload;
    entry.filepath = payload.value("filepath").toString();
    entry.durationMs = payload.value("durationMs").toInt();
    entry.videoPosterPath = payload.value("posterPath").toString();
    entry.estimatedBytes = bytes;
    // The path (and an audiobook's bookId) may change: both feed indexes.
    m_rowKeys[i] = groupKeyFor(entry);
    m_indexValid = false;
    notifyRows(i, i, {});
    emit estimateChanged();
}


bool SyncQueueModel::containsAudiobook(const QVariantMap &part) const {
    for (const auto &entry : m_entries) {
        if (entry.type != "audiobook") continue;
        const auto saved = entry.audiobook;
        const bool sameBook = saved.value("bookKey") == part.value("bookKey") ||
            (!part.value("bookId").toString().isEmpty() && saved.value("bookId") == part.value("bookId"));
        if (sameBook && (saved.value("identity")==part.value("identity") || saved.value("partNumber")==part.value("partNumber"))) return true;
        // Queues saved before immediate admission have content keys but no
        // bookId. Exact source/range and metadata identify those existing rows.
        if (saved.value("bookId").toString().isEmpty() && !part.value("identity").toString().isEmpty() &&
            saved.value("identity")==part.value("identity") && saved.value("album")==part.value("album") &&
            saved.value("artist")==part.value("artist")) return true;
    }
    return false;
}


QString SyncQueueModel::addPodcastRemoval(const QVariantMap &episode) {
    const auto itemId = episode.value("itemId").toUInt();
    if (!itemId || itemId == 0xffffffffu) return {};
    for (const auto &entry : std::as_const(m_entries))
        if (entry.type == "podcast-removal" && entry.podcast.value("itemId").toUInt() == itemId)
            return entry.entryId;
    SyncQueueEntry entry;
    entry.entryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.type = "podcast-removal";
    entry.title = episode.value("deviceTitle", episode.value("title")).toString();
    if (entry.title.isEmpty()) entry.title = "Podcast episode";
    entry.artist = episode.value("deviceAuthor", episode.value("artist")).toString();
    entry.album = episode.value("album", episode.value("showTitle")).toString();
    entry.videoPosterPath = episode.value("posterPath").toString();
    entry.status = "pending-removal";
    entry.statusNote = "Will remove on sync";
    entry.podcast = episode;
    const auto id = entry.entryId;
    insertGrouped(std::move(entry));
    return id;
}

void SyncQueueModel::clearPodcastRemovals() {
    bool removed = false;
    const auto removal = [this](int i) { return m_entries[i].type == QLatin1String("podcast-removal"); };
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (!removal(i)) continue;
        int first = i;
        while (first > 0 && removal(first - 1)) --first;
        removeRowRange(first, i);
        removed = true;
        i = first;
    }
    if (removed) { emit countChanged(); emit estimateChanged(); }
}

bool SyncQueueModel::SourceCheck::provenGone(const QString &filepath) {
    if (filepath.isEmpty())
        return true;
    const QFileInfo file(filepath);
    const QString folder = file.absolutePath();
    auto present = m_folderPresent.constFind(folder);
    if (present == m_folderPresent.constEnd()) {
        // An empty folder may be a mount point whose share is offline.
        const QDir dir(folder);
        present = m_folderPresent.insert(folder, dir.exists()
            && !dir.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System));
    }
    return present.value() && !file.exists();
}
