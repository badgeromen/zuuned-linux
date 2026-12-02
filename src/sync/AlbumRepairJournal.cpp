#include "AlbumRepairJournal.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
constexpr qint64 journalLimit = 16 * 1024 * 1024;
const QFileDevice::Permissions ownerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
}

QString AlbumRepairJournal::path(const QString &serial) {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/album-repair/"
        + QString::fromLatin1(QCryptographicHash::hash(serial.toUtf8(), QCryptographicHash::Sha256).toHex())
        + ".jsonl";
}

bool AlbumRepairJournal::record(const QString &serial, const QVariantMap &song) {
    if (serial.isEmpty() || !song.value("itemId").toUInt()) return false;
    const auto file = path(serial);
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return false;
    QFile out(file);
    const bool created = !out.exists();
    if (!out.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    if (created) out.setPermissions(ownerOnly);
    const auto line = QJsonDocument::fromVariant(song).toJson(QJsonDocument::Compact) + '\n';
    return out.write(line) == line.size() && out.flush();
}

QHash<quint32, QVariantMap> AlbumRepairJournal::load(const QString &serial) {
    QHash<quint32, QVariantMap> entries;
    QFile in(path(serial));
    if (serial.isEmpty() || in.size() > journalLimit || !in.open(QIODevice::ReadOnly)) return entries;
    while (!in.atEnd()) {
        const auto song = QJsonDocument::fromJson(in.readLine()).toVariant().toMap();
        if (const quint32 id = song.value("itemId").toUInt()) entries.insert(id, song);
    }
    return entries;
}

bool AlbumRepairJournal::replace(const QString &serial, const QHash<quint32, QVariantMap> &entries) {
    const auto file = path(serial);
    if (entries.isEmpty()) return !QFile::exists(file) || QFile::remove(file);
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) return false;
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly) || !out.setPermissions(ownerOnly)) return false;
    for (const auto &song : entries) {
        const auto line = QJsonDocument::fromVariant(song).toJson(QJsonDocument::Compact) + '\n';
        if (out.write(line) != line.size()) return false;
    }
    return out.commit();
}

QVariantMap AlbumRepairJournal::entryFor(const QHash<quint32, QVariantMap> &journal, const QVariantMap &deviceSong) {
    const auto entry = journal.value(deviceSong.value("itemId").toUInt());
    // Item IDs can be reused after a deletion: the title must match too.
    if (entry.isEmpty() || entry.value("title").toString().trimmed()
                               != deviceSong.value("title").toString().trimmed()) return {};
    return entry;
}

int AlbumRepairJournal::repairable(const QString &serial, const QVariantList &deviceSongs) {
    if (deviceSongs.isEmpty()) return 0;
    const auto journal = load(serial);
    int count = 0;
    for (const auto &song : deviceSongs) count += !entryFor(journal, song.toMap()).isEmpty();
    return count;
}
