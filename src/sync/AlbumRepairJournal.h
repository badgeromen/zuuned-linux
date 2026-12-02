#pragma once

#include <QHash>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// What Zuuned sent to each Zune, per song, until an album holds the song.
// The Zune HD files a song that has no album object under its own "Unknown
// Album" as soon as it arrives, and the song then reports "Unknown Album" and
// "Unknown Artist" (hardware, 2026-10-23), so a sync that stops before its
// album step loses those names on the device. This record is the only source
// the repair trusts: a song is rebuilt only from its own entry, matched by
// item ID and exact title.
//
// One owner-only JSON line per sent song in
// <AppData>/album-repair/<sha256(serial)>.jsonl: itemId, title, albumartist,
// artist, album, genre, trackNumber, discNumber. Later lines win.
namespace AlbumRepairJournal {
QString path(const QString &serial);
// Append one sent song. Returns false when it could not be written.
bool record(const QString &serial, const QVariantMap &song);
QHash<quint32, QVariantMap> load(const QString &serial);
// Keep only these entries (rewrites the file; an empty map removes it).
bool replace(const QString &serial, const QHash<quint32, QVariantMap> &entries);
// The entry for a device song without an album when its item ID and title
// both match what was sent; an empty map otherwise.
QVariantMap entryFor(const QHash<quint32, QVariantMap> &journal, const QVariantMap &deviceSong);
// How many of these device songs without an album the journal can rebuild.
int repairable(const QString &serial, const QVariantList &deviceSongs);
}
