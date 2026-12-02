#pragma once
// Per-Zune HD artwork records, owner-only, keyed by a hash of the serial:
//  - hd-art-advertised/: picture IDs each Zune was offered, per catalog GUID
//    ({"version":1,"catalogs":{guid:{"artist","thumbnail","gallery","offeredAt"}}}).
//  - hd-art-pending/: artists created without their pictures because no
//    artwork session could run for them ({"version":1,"artists":{lower name:
//    {"artist","catalogGuid","since","sessions"}}}). The HD asks for an artist
//    it already has only when it refreshes its artists, so every later session
//    answers these catalogs until a delivery is acknowledged. "sessions"
//    counts sessions of its own in which the HD asked for nothing; after two
//    it gets no more of its own (other sessions still answer it).
// Shared by SyncEngine (which pins the content to answer) and DeviceWorker.

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace HdArtworkRecords {

inline QString serialKey(const QString &serial) {
    return QString::fromLatin1(QCryptographicHash::hash(serial.toUtf8(), QCryptographicHash::Sha256).toHex());
}
inline QString advertisedPath(const QString &serial) {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/hd-art-advertised/"
        + serialKey(serial) + ".json";
}
inline QString pendingPath(const QString &serial) {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/hd-art-pending/"
        + serialKey(serial) + ".json";
}
// Receipt of a fully acknowledged set on this exact device artist
// (DeviceWorkerHdArtwork): {"version","snapshot","revision","fingerprint"}.
inline QString deliveryPath(const QString &serial, const QString &artist) {
    const auto key = QJsonDocument::fromVariant(QVariantList{serial, artist.toLower()}).toJson(QJsonDocument::Compact);
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/hd-art-delivery/" + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex()) + ".json";
}
// A small owner-written JSON map; anything unexpected reads as empty.
inline QVariantMap load(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() > 1024 * 1024) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.read(1024 * 1024 + 1)).toVariant().toMap();
}
inline bool save(const QString &path, const QVariantMap &record) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const auto bytes = QJsonDocument::fromVariant(record).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

// Artist name -> catalog GUID this Zune knows for it, from both records. An
// artist offered under several catalogs (a set made again) keeps the latest
// offer; a waiting record, written when the artist was created, wins.
inline QMap<QString, QString> knownCatalogs(const QString &serial) {
    QMap<QString, QString> out;
    QMap<QString, QString> offeredAt;
    const auto advertised = load(advertisedPath(serial)).value("catalogs").toMap();
    for (auto it = advertised.cbegin(); it != advertised.cend(); ++it) {
        const auto entry = it.value().toMap();
        const auto artist = entry.value("artist").toString();
        const auto when = entry.value("offeredAt").toString();
        if (artist.isEmpty() || (offeredAt.contains(artist) && offeredAt.value(artist) >= when)) continue;
        out.insert(artist, it.key().toLower());
        offeredAt.insert(artist, when);
    }
    const auto pending = load(pendingPath(serial)).value("artists").toMap();
    for (const auto &value : pending) {
        const auto entry = value.toMap();
        const auto artist = entry.value("artist").toString();
        const auto guid = entry.value("catalogGuid").toString().toLower();
        if (!artist.isEmpty() && !guid.isEmpty()) out.insert(artist, guid);
    }
    return out;
}

inline QVariantMap pendingArtists(const QString &serial) {
    return load(pendingPath(serial)).value("artists").toMap();
}
inline bool setPending(const QString &serial, const QString &artist, const QString &catalogGuid) {
    const auto path = pendingPath(serial);
    auto record = load(path);
    auto artists = record.value("artists").toMap();
    artists.insert(artist.toLower(), QVariantMap{{"artist", artist}, {"catalogGuid", catalogGuid.toLower()},
        {"since", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}});
    record.insert("version", 1);
    record.insert("artists", artists);
    return save(path, record);
}
// Sessions of its own a waiting artist may still get.
constexpr int kPendingOwnSessions = 2;
inline bool pendingWantsSession(const QVariantMap &entry) {
    return entry.value("sessions").toInt() < kPendingOwnSessions;
}
// A session of its own in which the HD asked for nothing of it.
inline bool notePendingSession(const QString &serial, const QString &artist) {
    const auto path = pendingPath(serial);
    auto record = load(path);
    auto artists = record.value("artists").toMap();
    const auto key = artist.toLower();
    if (!artists.contains(key)) return true;
    auto entry = artists.value(key).toMap();
    entry.insert("sessions", entry.value("sessions").toInt() + 1);
    artists.insert(key, entry);
    record.insert("version", 1);
    record.insert("artists", artists);
    return save(path, record);
}
inline bool clearPending(const QString &serial, const QString &artist) {
    const auto path = pendingPath(serial);
    auto record = load(path);
    auto artists = record.value("artists").toMap();
    if (!artists.remove(artist.toLower())) return true;
    record.insert("version", 1);
    record.insert("artists", artists);
    return save(path, record);
}

} // namespace HdArtworkRecords
