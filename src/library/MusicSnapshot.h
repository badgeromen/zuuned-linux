#pragma once

#include "LibraryDb.h"
#include "LibraryTypes.h"
#include "LocalMusicCopies.h"
#include "MusicOrder.h"
#include "TrackIdentityIndex.h"

#include <QHash>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariant>

// Everything the music browser shows, built in one pass from the database
// (2026-11-15, library scale). LibraryService builds it on a worker thread
// with that thread's own connection while a scan or matcher runs, and on
// the window's thread after a user's own edit; it then swaps the result in.
// Nothing here touches QObject state, so it is safe off the window's thread.
//
// The `previous*` inputs are the state the window shows now: the snapshot
// records which albums' sources or matching evidence changed against them
// (their artwork status is reconsidered) and whether the set of track
// identities changed.
struct MusicSnapshot {
    bool ok = false;
    QVector<LibTrack> rows;
    LocalMusicCopies::GroupedTracks grouped;   // displayed songs + copy representatives
    MusicOrders orders;                        // the Songs list's sort orders
    TrackIdentityIndex identities;
    bool identitiesChanged = false;
    QHash<QString, QStringList> artSources;    // artKey(owner, album) → every source path
    QHash<QString, QVariantMap> evidence;      // artKey → {_libraryTracks, _libraryYear}
    QStringList changedArtKeys;                // previous albums whose sources or evidence changed
    QVariantList artists, albums, genres;
    int photoCount = 0;
};

namespace MusicSnapshots {

inline QString artKey(const QString &artist, const QString &album) {
    return artist.toLower() + QLatin1Char('\n') + album.toLower();
}

inline MusicSnapshot build(LibraryDb &db, const TrackIdentityIndex &previousIdentities,
                           const QHash<QString, QStringList> &previousSources,
                           const QHash<QString, QVariantMap> &previousEvidence) {
    MusicSnapshot s;
    if (!db.isOpen()) return s;
    s.rows = db.allTracks();
    s.identities = previousIdentities;   // implicitly shared until replaceRows detaches it
    s.identitiesChanged = s.identities.replaceRows(s.rows);
    s.grouped = LocalMusicCopies::groupRows(s.rows);
    s.orders = MusicOrders::build(s.grouped.rows);

    QHash<qint64, const LibTrack *> visibleTracks;
    visibleTracks.reserve(s.grouped.rows.size());
    for (const auto &track : s.grouped.rows) visibleTracks.insert(track.id, &track);

    // Grouped lists: the same shapes DeviceWorker produces, with the local
    // album identity COALESCE(albumartist, artist).
    QMap<QString, int> artistCounts, genreCounts;
    struct AlbumAgg { QString name, albumartist, firstTrackPath; int count = 0; };
    QMap<QString, AlbumAgg> albumAgg;
    // Matching evidence per album, gathered in row order: each distinct
    // track once, and the first year seen. A set per album keeps this
    // linear even for an album of thousands of songs.
    QHash<QString, QVariantList> evidenceTracks;
    QHash<QString, QSet<QString>> evidenceSeen;
    QHash<QString, int> evidenceYear;

    for (const LibTrack &t : std::as_const(s.rows)) {
        const LibTrack &logical = *visibleTracks.value(s.grouped.representatives.value(t.id, t.id), &t);
        const QString artist = logical.artist.isEmpty() ? QStringLiteral("Unknown Artist") : logical.artist;
        const QString albumArtist = logical.albumartist.isEmpty() ? artist : logical.albumartist;
        // Artists group by album artist, the album's owner: featured
        // artists on single tracks do not become library artists.
        const bool visible = visibleTracks.contains(t.id);
        if (visible) artistCounts[albumArtist]++;
        if (!logical.album.isEmpty()) {
            const QString key = artKey(albumArtist, logical.album);
            s.artSources[key].append(t.filepath);
            if (visible) {
                const QString seenKey = t.title + QChar(0x1f) + QString::number(t.trackNumber) + QChar(0x1f)
                    + QString::number(t.discNumber) + QChar(0x1f) + QString::number(t.durationMs);
                auto &seen = evidenceSeen[key];
                if (!seen.contains(seenKey)) {
                    seen.insert(seenKey);
                    evidenceTracks[key].append(QVariantMap{{"title", t.title}, {"track", t.trackNumber},
                                                           {"disc", t.discNumber}, {"duration", t.durationMs}});
                }
                if (t.year > 0 && !evidenceYear.contains(key)) evidenceYear.insert(key, t.year);
                AlbumAgg &agg = albumAgg[key];
                if (agg.count == 0) {
                    agg.name = t.album;
                    agg.albumartist = albumArtist;
                    agg.firstTrackPath = t.filepath;
                }
                agg.count++;
            }
        }
        if (visible && !t.genre.isEmpty()) genreCounts[t.genre]++;
    }
    for (auto it = evidenceTracks.cbegin(); it != evidenceTracks.cend(); ++it) {
        QVariantMap evidence{{"_libraryTracks", it.value()}};
        if (evidenceYear.contains(it.key())) evidence.insert("_libraryYear", evidenceYear.value(it.key()));
        s.evidence.insert(it.key(), evidence);
    }
    for (auto it = previousSources.cbegin(); it != previousSources.cend(); ++it) {
        if (s.artSources.value(it.key()) == it.value()
            && s.evidence.value(it.key()) == previousEvidence.value(it.key())) continue;
        s.changedArtKeys.append(it.key());
    }

    s.artists.reserve(artistCounts.size());
    for (auto it = artistCounts.cbegin(); it != artistCounts.cend(); ++it)
        s.artists.append(QVariantMap{{"name", it.key()}, {"count", it.value()}});
    s.albums.reserve(albumAgg.size());
    for (auto it = albumAgg.cbegin(); it != albumAgg.cend(); ++it)
        s.albums.append(QVariantMap{{"name", it->name}, {"subtitle", it->albumartist}, {"count", it->count},
                                    {"artArtist", it->albumartist}, {"artAlbum", it->name},
                                    {"firstTrackPath", it->firstTrackPath}});
    s.genres.reserve(genreCounts.size());
    for (auto it = genreCounts.cbegin(); it != genreCounts.cend(); ++it)
        s.genres.append(QVariantMap{{"name", it.key()}, {"count", it.value()}});

    s.photoCount = db.photoCount();
    s.ok = true;
    return s;
}

} // namespace MusicSnapshots
