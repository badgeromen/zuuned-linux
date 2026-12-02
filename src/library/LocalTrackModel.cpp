#include "LocalTrackModel.h"
#include "LocalMusicCopies.h"

#include <QSet>

#include <algorithm>
#include <iterator>

QVariant LocalTrackModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displayRows.size())
        return {};
    const LibTrack &t = m_displayRows[index.row()];
    switch (role) {
    case LibraryIdRole:   return t.id;
    case FilepathRole:    return t.filepath;
    case TitleRole:       return t.title;
    case ArtistRole:      return t.artist;
    case AlbumArtistRole: return t.albumartist;
    case AlbumRole:       return t.album;
    case GenreRole:       return t.genre;
    case DurationMsRole:  return t.durationMs;
    case TrackNumberRole: return t.trackNumber;
    case YearRole:        return t.year;
    case DiscNumberRole:  return t.discNumber;
    }
    return {};
}

QHash<int, QByteArray> LocalTrackModel::roleNames() const {
    return {
        {LibraryIdRole, "libraryId"},
        {FilepathRole, "filepath"},
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {AlbumArtistRole, "albumartist"},
        {AlbumRole, "album"},
        {GenreRole, "genre"},
        {DurationMsRole, "durationMs"},
        {TrackNumberRole, "trackNumber"},
        {YearRole, "year"},
        {DiscNumberRole, "discNumber"},
    };
}

void LocalTrackModel::setRows(QVector<LibTrack> rows) {
    auto grouped = LocalMusicCopies::groupRows(rows);
    auto orders = MusicOrders::build(grouped.rows);
    setGroupedRows(std::move(rows), std::move(grouped.rows), std::move(grouped.representatives),
                   std::move(orders));
}

void LocalTrackModel::setGroupedRows(QVector<LibTrack> rows, QVector<LibTrack> displayRows,
                                     QHash<qint64, qint64> representatives, MusicOrders orders) {
    beginResetModel();
    m_rows = std::move(rows);
    m_displayRows = std::move(displayRows);
    m_representatives = std::move(representatives);
    m_orders = std::move(orders);
    m_index.reset();
    ++m_revision;
    endResetModel();
    emit revisionChanged();
}

QVariantMap LocalTrackModel::rowMap(const LibTrack &t) {
    QVariantMap m;
    m.insert(QStringLiteral("title"), t.title);
    m.insert(QStringLiteral("artist"), t.artist);
    m.insert(QStringLiteral("albumartist"), t.albumartist);
    m.insert(QStringLiteral("album"), t.album);
    m.insert(QStringLiteral("genre"), t.genre);
    m.insert(QStringLiteral("durationMs"), t.durationMs);
    // The indexed size: queueing estimates from it without a stat.
    m.insert(QStringLiteral("filesize"), t.filesize);
    m.insert(QStringLiteral("trackNumber"), t.trackNumber);
    m.insert(QStringLiteral("year"), t.year);
    m.insert(QStringLiteral("discNumber"), t.discNumber);
    m.insert(QStringLiteral("itemId"), 0);
    m.insert(QStringLiteral("libraryId"), t.id);
    m.insert(QStringLiteral("filepath"), t.filepath);
    return m;
}

QVariantList LocalTrackModel::rowsSnapshot() const {
    QVariantList out;
    out.reserve(m_displayRows.size());
    for (const LibTrack &t : m_displayRows) out.append(rowMap(t));
    return out;
}

namespace {
QString ownerOf(const LibTrack &t) {
    if (!t.albumartist.isEmpty()) return t.albumartist;
    return t.artist.isEmpty() ? QStringLiteral("Unknown Artist") : t.artist;
}
QString albumKey(const QString &artist, const QString &album) {
    return artist.toLower() + QChar(0x1f) + album.toLower();
}
}

const LocalTrackModel::Index &LocalTrackModel::lookup() const {
    if (m_index) return *m_index;
    auto index = std::make_unique<Index>();
    index->byId.reserve(m_displayRows.size());
    for (int i = 0; i < m_displayRows.size(); ++i) {
        const LibTrack &t = m_displayRows.at(i);
        const QString owner = ownerOf(t);
        index->byId.insert(t.id, i);
        index->byOwner[owner].append(i);
        if (t.artist != owner) index->byArtist[t.artist].append(i);
        index->byGenre[t.genre].append(i);
        index->byAlbum[albumKey(owner, t.album.isEmpty() ? QStringLiteral("Unknown Album") : t.album)].append(i);
    }
    m_index = std::move(index);
    return *m_index;
}

QVariantList LocalTrackModel::rowsAt(QVector<int> positions) const {
    QVariantList out;
    out.reserve(positions.size());
    for (int i : positions) out.append(rowMap(m_displayRows.at(i)));
    return out;
}

QVariantList LocalTrackModel::artistRows(const QString &name) const {
    // Owner matches, plus rows whose own artist matches under another owner
    // (a featured artist's songs on someone else's album), in library order.
    QVector<int> positions = lookup().byOwner.value(name);
    const QVector<int> byArtist = lookup().byArtist.value(name);
    if (!byArtist.isEmpty()) {
        QVector<int> merged;
        merged.reserve(positions.size() + byArtist.size());
        std::merge(positions.cbegin(), positions.cend(), byArtist.cbegin(), byArtist.cend(),
                   std::back_inserter(merged));
        positions = std::move(merged);
    }
    return rowsAt(positions);
}

QVariantList LocalTrackModel::genreRows(const QString &name) const {
    return rowsAt(lookup().byGenre.value(name));
}

QVariantList LocalTrackModel::albumRows(const QString &name, const QString &artist) const {
    return rowsAt(lookup().byAlbum.value(albumKey(artist, name)));
}

QVariantList LocalTrackModel::genreAlbumRefs(const QString &genre, int limit) const {
    QVariantList out;
    QSet<QString> seen;
    for (int i : lookup().byGenre.value(genre)) {
        const LibTrack &t = m_displayRows.at(i);
        if (t.album.isEmpty()) continue;
        const QString artist = t.albumartist.isEmpty() ? t.artist : t.albumartist;
        if (seen.contains(albumKey(artist, t.album))) continue;
        seen.insert(albumKey(artist, t.album));
        out.append(QVariantMap{{"artist", artist}, {"album", t.album}, {"filepath", t.filepath}, {"itemId", 0}});
        if (out.size() >= limit) break;
    }
    return out;
}

QVariant LocalTrackModel::rowById(double id) const {
    const int i = lookup().byId.value(qint64(id), -1);
    return i < 0 ? QVariant() : QVariant(rowMap(m_displayRows.at(i)));
}

QVariantList LocalTrackModel::rowsByIds(const QVariantList &ids) const {
    QVariantList out;
    for (const QVariant &id : ids) {
        const int i = lookup().byId.value(qint64(id.toDouble()), -1);
        if (i >= 0) out.append(rowMap(m_displayRows.at(i)));
    }
    return out;
}
