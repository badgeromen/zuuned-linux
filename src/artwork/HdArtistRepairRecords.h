#pragma once
// Artists the user chose to give pictures on one Zune HD, by replacing their
// artist entry (libzune zune_hd_art_replace_*). One owner-only JSON per
// artist in hd-art-repair/<sha256(serial)>/, written durably (file and
// directory fsync) before the device sees the plan:
//   {"version":1,"serial","artist","catalogGuid" (the new entry's ID),
//    "plan" (base64 libzune plan),"albums","songs","oldHandle",
//    "state": "approved"   the user confirmed; not run yet
//             "running"    a run started; run it again to finish
//             "repaired"   every album and song is on the new entry; the
//                          pictures follow in the next sessions
//             "refused"    the Zune no longer matched the plan,
//    "everWrote" (a run wrote to the Zune: both entries may exist),
//    "newHandle","oldPresent","message","approvedAt","updatedAt",
//    "sessions" (dedicated picture sessions so far),"acknowledged" (most
//    pictures the HD has taken)}
// A record is removed once the HD has taken every picture, or once neither
// entry is on the Zune any more.

#include "HdArtworkRecords.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QList>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <fcntl.h>
#include <unistd.h>

namespace HdArtistRepairRecords {

inline QString directory(const QString &serial) {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/hd-art-repair/"
        + HdArtworkRecords::serialKey(serial);
}
inline QString path(const QString &serial, const QString &artist) {
    return directory(serial) + "/"
        + QString::fromLatin1(QCryptographicHash::hash(artist.toLower().toUtf8(), QCryptographicHash::Sha256).toHex())
        + ".json";
}

inline bool syncDirectory(const QString &dir) {
    const int fd = ::open(QFile::encodeName(dir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

// Durable: the plan must survive a crash before the first device write.
inline bool save(const QVariantMap &record) {
    const auto serial = record.value("serial").toString(), artist = record.value("artist").toString();
    if (serial.isEmpty() || artist.isEmpty()) return false;
    const auto dir = directory(serial);
    const bool created = !QFileInfo::exists(dir);
    if (!QDir().mkpath(dir)) return false;
    if (created) QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    auto stamped = record;
    stamped.insert("version", 1);
    stamped.insert("updatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    QSaveFile file(path(serial, artist));
    file.setDirectWriteFallback(false);
    const auto bytes = QJsonDocument::fromVariant(stamped).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush() || ::fsync(file.handle()) != 0 || !file.commit())
        return false;
    // The rename is durable once its directory is; a new directory's own
    // entry once its parent is.
    return syncDirectory(dir) && (!created || syncDirectory(QFileInfo(dir).absolutePath()));
}

inline bool remove(const QString &serial, const QString &artist) {
    const auto file = path(serial, artist);
    if (QFileInfo::exists(file) && !QFile::remove(file)) return false;
    return syncDirectory(directory(serial));
}

// Every record for this Zune, oldest approval first. An unreadable or foreign
// record makes the whole list unreadable (*ok false): never guess around one.
inline QList<QVariantMap> load(const QString &serial, bool *ok = nullptr) {
    QList<QVariantMap> out;
    if (ok) *ok = true;
    const QDir dir(directory(serial));
    if (!dir.exists()) return out;
    const auto files = dir.entryInfoList({"*.json"}, QDir::Files);
    if (files.size() > 4096) { if (ok) *ok = false; return {}; }
    for (const auto &info : files) {
        QFile file(info.absoluteFilePath());
        if (info.isSymLink() || info.size() > 16 * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) {
            if (ok) *ok = false;
            return {};
        }
        const auto record = QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
        if (record.value("version").toInt() != 1 || record.value("serial").toString() != serial
            || record.value("artist").toString().isEmpty()
            || path(serial, record.value("artist").toString()) != info.absoluteFilePath()) {
            if (ok) *ok = false;
            return {};
        }
        out.append(record);
    }
    std::sort(out.begin(), out.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const auto x = a.value("approvedAt").toString(), y = b.value("approvedAt").toString();
        return x != y ? x < y : a.value("artist").toString().toLower() < b.value("artist").toString().toLower();
    });
    return out;
}

// libzune's artist name rule: outer spaces ignored, ASCII letters without case.
inline bool sameArtist(const QString &a, const QString &b) {
    const auto trim = [](const QByteArray &v) {
        qsizetype s = 0, e = v.size();
        while (s < e && uchar(v[s]) <= 32) ++s;
        while (e > s && uchar(v[e - 1]) <= 32) --e;
        return v.mid(s, e - s);
    };
    const auto x = trim(a.toUtf8()), y = trim(b.toUtf8());
    if (x.size() != y.size()) return false;
    for (qsizetype i = 0; i < x.size(); ++i) {
        uchar p = uchar(x[i]), q = uchar(y[i]);
        if (p >= 'A' && p <= 'Z') p += 'a' - 'A';
        if (q >= 'A' && q <= 'Z') q += 'a' - 'A';
        if (p != q) return false;
    }
    return true;
}
// A catalog ID as the HD stores it (UINT128 wire order) to canonical text;
// empty for zero.
inline QString guidText(const unsigned char wire[16]) {
    static constexpr unsigned order[] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    QByteArray raw(16, '\0');
    bool nonzero = false;
    for (unsigned i = 0; i < 16; ++i) { raw[int(i)] = char(wire[order[i]]); nonzero |= wire[i] != 0; }
    if (!nonzero) return {};
    const auto hex = QString::fromLatin1(raw.toHex());
    return hex.left(8) + '-' + hex.mid(8, 4) + '-' + hex.mid(12, 4) + '-' + hex.mid(16, 4) + '-' + hex.mid(20);
}

inline QByteArray plan(const QVariantMap &record) {
    return QByteArray::fromBase64(record.value("plan").toString().toLatin1());
}

// Still to run, or run and waiting for pictures.
inline bool open(const QVariantMap &record) {
    const auto state = record.value("state").toString();
    return state == "approved" || state == "running" || state == "repaired";
}
// A refused repair after a write: both entries may be on the Zune, so its
// albums are not linked to either until someone looks at it.
inline bool stuck(const QVariantMap &record) {
    return record.value("state").toString() == "refused" && record.value("everWrote").toBool();
}

} // namespace HdArtistRepairRecords
