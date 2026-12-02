#include "DeviceWorker.h"
#include "artwork/HdArtistRepairRecords.h"
#include "artwork/HdArtworkRecords.h"

#include <QBuffer>
#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QImageReader>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <climits>
#include <vector>

extern "C" {
#include "zune.h"
}

// Pictures for artists already on a Zune HD. The HD asks for an artist's
// pictures only for an artist entry created with its catalog ID, so libzune
// gives each chosen artist a new entry and moves its albums and songs to it
// (zune_hd_art_replace_*). The user confirms each artist; the plans are saved
// before the first write; every run decides from what the HD holds, so a run
// after a crash or disconnect finishes the repair.

namespace {
// The HD asks for each new entry in the sessions that follow, and a session
// that answers one "not found" loses it for good. Every session answers every
// waiting artist (up to 63 others), so a sync repairs at most this many.
constexpr int kRepairBatch = 24;

bool deviceCurrent(ZuneDevice *dev, quint64 generation, quint64 current, const QString &serial) {
    return dev && !zune_is_aborted(dev) && generation == current
        && !serial.isEmpty() && serial == QString::fromUtf8(zune_get_serial(dev));
}
// libzune's artist name rule (HdArtistRepairRecords::sameArtist) as a key:
// outer spaces ignored, ASCII letters without case.
QByteArray nameKey(QByteArray name) {
    qsizetype s = 0, e = name.size();
    while (s < e && uchar(name[s]) <= 32) ++s;
    while (e > s && uchar(name[e - 1]) <= 32) --e;
    name = name.mid(s, e - s);
    for (auto &c : name) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    return name;
}
QString libzuneError(const char *fallback) {
    const char *why = zune_get_error();
    return why && *why ? QString::fromUtf8(why) : QString::fromUtf8(fallback);
}
}

void DeviceWorker::doListHdArtists(const QString &serial, quint64 generation) {
    if (!deviceCurrent(m_dev, generation, m_spokenGeneration.load(), serial)) {
        emit hdArtistsListed(serial, generation, {}, QStringLiteral("The Zune changed before its artists could be read."));
        return;
    }
    if (zune_get_family(m_dev) != ZUNE_FAMILY_PAVO) { emit hdArtistsListed(serial, generation, {}, {}); return; }
    ZuneHDArtistEntry *entries = nullptr;
    size_t count = 0;
    if (zune_hd_art_list_artists(m_dev, &entries, &count) != ZUNE_HD_ART_OK) {
        const auto error = libzuneError("Could not read the Zune's artists.");
        fprintf(stderr, "[hd-artwork] artist list unreadable: %s\n", qPrintable(error));
        emit hdArtistsListed(serial, generation, {}, error);
        return;
    }
    QVariantList rows;
    for (size_t i = 0; i < count; ++i)
        rows.append(QVariantMap{{"name", QString::fromUtf8(entries[i].name)}, {"handle", entries[i].snapshot.handle},
            {"catalogGuid", HdArtistRepairRecords::guidText(entries[i].snapshot.original_da97)}});
    zune_hd_art_free_artists(entries);
    emit hdArtistsListed(serial, generation, rows, {});
}

void DeviceWorker::doPlanHdArtistRepairs(const QString &token, const QString &serial, quint64 generation,
                                         const QVariantList &requests) {
    if (!deviceCurrent(m_dev, generation, m_spokenGeneration.load(), serial)) {
        emit hdArtistRepairsPlanned(token, serial, generation, {}, QStringLiteral("The Zune changed; reconnect it and review again."));
        return;
    }
    if (requests.isEmpty() || requests.size() > 4096) {
        emit hdArtistRepairsPlanned(token, serial, generation, {}, QStringLiteral("No artists to review."));
        return;
    }
    std::vector<QByteArray> names, guids;
    for (const auto &value : requests) {
        names.push_back(value.toMap().value("artist").toString().toUtf8());
        guids.push_back(value.toMap().value("catalogGuid").toString().toLower().toUtf8());
    }
    std::vector<const char *> namePointers, guidPointers;
    for (size_t i = 0; i < names.size(); ++i) { namePointers.push_back(names[i].constData()); guidPointers.push_back(guids[i].constData()); }
    std::vector<ZuneHDArtistPlanOutcome> outcomes(names.size());
    const auto status = zune_hd_art_replace_plan_many(m_dev, namePointers.data(), guidPointers.data(),
                                                      names.size(), outcomes.data());
    const auto overall = status == ZUNE_HD_ART_OK || status == ZUNE_HD_ART_PARTIAL ? QString()
        : libzuneError("Could not read the whole Zune; nothing was changed.");
    QVariantList rows;
    for (size_t i = 0; i < outcomes.size(); ++i) {
        const auto &o = outcomes[i];
        QVariantMap row{{"artist", requests[int(i)].toMap().value("artist")}, {"catalogGuid", QString::fromUtf8(guids[i])},
            {"status", int(o.status)}, {"message", QString::fromUtf8(o.message)},
            {"albums", o.summary.albums}, {"songs", o.summary.songs}, {"oldHandle", o.summary.artist_handle}};
        if (o.status == ZUNE_HD_ART_OK && o.plan)
            row.insert("plan", QByteArray(reinterpret_cast<const char *>(o.plan), qsizetype(o.plan_size)));
        zune_hd_art_free_plan(o.plan);
        rows.append(row);
    }
    fprintf(stderr, "[hd-artwork] repair review: %d artist%s planned (status %d)\n",
            int(rows.size()), rows.size() == 1 ? "" : "s", int(status));
    emit hdArtistRepairsPlanned(token, serial, generation, rows, overall);
}

void DeviceWorker::doReadHdAlbumCovers(const QString &serial, quint64 generation, const QStringList &artists) {
    const auto current = [&] { return deviceCurrent(m_dev, generation, m_spokenGeneration.load(), serial); };
    if (!current()) {
        emit hdAlbumCoversRead(serial, generation, {}, QStringLiteral("The Zune changed before its album covers could be read."));
        return;
    }
    if (zune_get_family(m_dev) != ZUNE_FAMILY_PAVO || artists.isEmpty() || artists.size() > 4096) {
        emit hdAlbumCoversRead(serial, generation, {}, {});
        return;
    }
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/hd-art-device-covers/"
        + HdArtworkRecords::serialKey(serial);
    if (!QDir().mkpath(dir)) {
        emit hdAlbumCoversRead(serial, generation, {}, QStringLiteral("Zuuned could not save the Zune's album covers."));
        return;
    }
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    ZuneDBLibrary *lib = nullptr;
    if (zune_infiltrate(m_dev, &lib) != 0 || !lib) {
        const auto error = libzuneError("Could not read the Zune's albums.");
        fprintf(stderr, "[hd-artwork] album covers unreadable: %s\n", qPrintable(error));
        emit hdAlbumCoversRead(serial, generation, {}, error);
        return;
    }
    // Each artist's albums on the HD, first album first: earliest year, then
    // title; albums without a year after those with one.
    struct Album { int year; QString title; quint32 id; };
    std::vector<QList<Album>> wanted(size_t(artists.size()));
    QHash<QByteArray, QList<qsizetype>> requested;
    for (qsizetype a = 0; a < artists.size(); ++a) requested[nameKey(artists.at(a).toUtf8())].append(a);
    for (int i = 0; i < lib->album_count; ++i) {
        const auto &album = lib->albums[i];
        const auto it = requested.constFind(nameKey(QByteArray(album.artist ? album.artist : "")));
        if (it == requested.cend()) continue;
        for (const auto a : it.value())
            wanted[size_t(a)].append({album.year, QString::fromUtf8(album.title ? album.title : ""), album.album_id});
    }
    zune_free_scan(lib);
    QVariantList covers;
    for (qsizetype a = 0; a < artists.size() && current(); ++a) {
        auto &albums = wanted[size_t(a)];
        std::sort(albums.begin(), albums.end(), [](const Album &x, const Album &y) {
            const int p = x.year > 0 ? x.year : INT_MAX, q = y.year > 0 ? y.year : INT_MAX;
            if (p != q) return p < q;
            return x.title.compare(y.title, Qt::CaseInsensitive) < 0;
        });
        for (const auto &album : std::as_const(albums)) {
            // zune_grab_thumb keeps an existing file, so read into a new name.
            const auto temporary = dir + "/.read-" + QUuid::createUuid().toString(QUuid::Id128) + ".jpg";
            const bool read = zune_grab_thumb(m_dev, album.id, QFile::encodeName(temporary).constData()) == 0;
            QFile file(temporary);
            QByteArray bytes;
            if (read && file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 16 * 1024 * 1024)
                bytes = file.readAll();
            file.close();
            QFile::remove(temporary);
            if (bytes.isEmpty()) continue;
            QBuffer input(&bytes);
            input.open(QIODevice::ReadOnly);
            QImageReader reader(&input);
            const auto size = reader.size();
            if (!size.isValid() || qint64(size.width()) * size.height() > 16000000 || reader.read().isNull()) continue;
            const auto hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            const auto path = dir + "/" + QString::fromLatin1(QCryptographicHash::hash(
                artists.at(a).trimmed().toLower().toUtf8(), QCryptographicHash::Sha256).toHex()) + ".jpg";
            // The same cover keeps its file, so nothing downstream sees a change.
            QFile saved(path);
            const bool same = saved.open(QIODevice::ReadOnly) && saved.size() == bytes.size() && saved.readAll() == bytes;
            saved.close();
            if (!same) {
                QSaveFile out(path);
                if (!out.open(QIODevice::WriteOnly) || !out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                    || out.write(bytes) != bytes.size() || !out.commit())
                    break;
            }
            covers.append(QVariantMap{{"artist", artists.at(a)}, {"path", path}, {"revision", "sha256:" + hash},
                                      {"album", album.title}});
            break;
        }
    }
    fprintf(stderr, "[hd-artwork] album covers read from the Zune for %d of %d artist%s\n",
            int(covers.size()), int(artists.size()), artists.size() == 1 ? "" : "s");
    emit hdAlbumCoversRead(serial, generation, covers, current() ? QString() : QStringLiteral("The Zune changed while its album covers were read."));
}

void DeviceWorker::finishHdRepair(const QString &serial, const QString &artist) {
    if (!HdArtistRepairRecords::remove(serial, artist))
        qWarning().noquote() << "[hd-artwork] could not remove the finished repair record for" << artist;
}

DeviceWorker::HdRepairs DeviceWorker::runHdRepairs(const QString &serial, quint64 generation,
                                                   const QString &runToken, const QSet<QString> &withMusic) {
    HdRepairs out;
    if (!m_dev || serial.isEmpty() || zune_get_family(m_dev) != ZUNE_FAMILY_PAVO) return out;
    bool readable = true;
    auto records = HdArtistRepairRecords::load(serial, &readable);
    if (!readable) {
        // Which artists are mid-repair is unknown: no album may be linked.
        out.any = true;
        out.blocked.insert(QStringLiteral("*"));
        out.notices.append(QStringLiteral("Zuuned could not read its picture repair records, so no albums were made this sync. "
                                          "The songs keep their record and get their albums in a later sync."));
        return out;
    }
    if (records.isEmpty()) return out;
    out.any = true;
    const auto current = [&] { return deviceCurrent(m_dev, generation, m_spokenGeneration.load(), serial); };
    const auto report = [&](const QVariantMap &record, const QString &status, const QVariantMap &extra = {}) {
        QVariantMap r{{"runToken", runToken}, {"status", status}, {"message", record.value("message")},
            {"oldPresent", record.value("oldPresent")}};
        for (auto it = extra.cbegin(); it != extra.cend(); ++it) r.insert(it.key(), it.value());
        emit hdArtistRepaired(serial, generation, record.value("artist").toString(), r);
    };

    // Run what was confirmed: unfinished runs first, then artists with music
    // in this sync, then the oldest; no more than the sessions can answer.
    int waiting = 0;
    for (const auto &r : std::as_const(records)) waiting += r.value("state").toString() == "repaired";
    QList<int> batch;
    for (int pass = 0; pass < 3; ++pass)
        for (int i = 0; i < records.size() && waiting + batch.size() < kRepairBatch; ++i) {
            const auto state = records[i].value("state").toString();
            const bool music = withMusic.contains(records[i].value("artist").toString().toLower());
            if (batch.contains(i) || (pass == 0 && state != "running")
                || (pass == 1 && (state != "approved" || !music)) || (pass == 2 && state != "approved")) continue;
            batch.append(i);
        }
    std::vector<QByteArray> plans;
    QList<int> ran;
    for (int i : std::as_const(batch)) {
        auto &record = records[i];
        const auto bytes = HdArtistRepairRecords::plan(record);
        ZuneHDArtistPlanSummary summary{};
        if (zune_hd_art_read_plan(reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size()), &summary) != ZUNE_HD_ART_OK) {
            record.insert("state", "refused");
            record.insert("message", QStringLiteral("The saved repair plan is damaged; review this artist again."));
            HdArtistRepairRecords::save(record);
            report(record, "refused");
            continue;
        }
        // The run's intent is on disk before the Zune sees it.
        record.insert("state", "running");
        if (!HdArtistRepairRecords::save(record)) {
            qWarning().noquote() << "[hd-artwork] could not save the repair record for" << record.value("artist").toString() << "; not run";
            continue;
        }
        plans.push_back(bytes);
        ran.append(i);
    }
    if (!ran.isEmpty() && current()) {
        // The batch reads the whole HD twice; say so while it does.
        emit hdArtworkProgress(serial, generation, runToken,
            ran.size() == 1 ? records[ran.first()].value("artist").toString()
                            : QStringLiteral("%1 artists").arg(ran.size()), 0, 0, QStringLiteral("repairing"));
        std::vector<const uint8_t *> pointers;
        std::vector<size_t> sizes;
        for (const auto &p : plans) { pointers.push_back(reinterpret_cast<const uint8_t *>(p.constData())); sizes.push_back(size_t(p.size())); }
        std::vector<ZuneHDArtistReplaceOutcome> outcomes(ran.size());
        const auto status = zune_hd_art_replace_run_many(m_dev, pointers.data(), sizes.data(), size_t(ran.size()), outcomes.data());
        fprintf(stderr, "[hd-artwork] picture repair of %d artist%s: status %d\n",
                int(ran.size()), ran.size() == 1 ? "" : "s", int(status));
        bool wrote = false;
        for (int k = 0; k < ran.size(); ++k) {
            auto &record = records[ran[k]];
            const auto &o = outcomes[size_t(k)];
            const auto artist = record.value("artist").toString();
            wrote |= o.result.write_attempted;
            out.stop |= bool(o.result.transport_uncertain);
            record.insert("everWrote", record.value("everWrote").toBool() || o.result.write_attempted);
            record.insert("message", QString::fromUtf8(o.message));
            QString state = "running";
            if (o.status == ZUNE_HD_ART_OK && o.result.complete) {
                state = "repaired";
                record.insert("newHandle", o.result.new_handle);
                record.insert("oldPresent", bool(o.result.old_present));
                record.insert("message", QString());
                // Every session from now on answers this artist's catalog.
                if (!HdArtworkRecords::setPending(serial, artist, record.value("catalogGuid").toString()))
                    qWarning().noquote() << "[hd-artwork] could not record" << artist << "as waiting for pictures";
            } else if (o.status == ZUNE_HD_ART_IDENTITY_CONFLICT || o.status == ZUNE_HD_ART_INVALID) {
                state = "refused";
            }
            record.insert("state", state);
            out.ranNow.insert(artist.toLower());
            if (!HdArtistRepairRecords::save(record))
                qWarning().noquote() << "[hd-artwork] could not update the repair record for" << artist;
            qInfo().noquote() << "[hd-artwork]" << artist << "repair:" << state << "moved" << o.result.moved
                              << "already" << o.result.already_moved << "created" << o.result.created
                              << "old entry" << (o.result.old_present ? "present" : "gone") << record.value("message").toString();
            report(record, state == "running" ? "unfinished" : state,
                   {{"moved", o.result.moved}, {"alreadyMoved", o.result.already_moved}, {"created", bool(o.result.created)},
                    {"reconnectRequired", bool(o.result.transport_uncertain)}});
        }
        if (out.stop) return out;
        // As in the hardware tests: index the moved links before any session.
        if (wrote && current()) {
            ZuneHDReindexResult reindex{};
            const auto indexed = zune_hd_art_reindex(m_dev, &reindex);
            if (indexed != ZUNE_HD_ART_OK || !reindex.safe_to_continue) {
                qWarning().noquote() << "[hd-artwork] re-index after the picture repair:" << libzuneError("not accepted");
                if (reindex.transport_uncertain) {
                    out.stop = true;
                    emit hdArtistRepaired(serial, generation, QString(), {{"runToken", runToken}, {"status", "notice"},
                        {"reconnectRequired", true}, {"message", QStringLiteral("The Zune did not confirm re-indexing after the picture repair.")}});
                    return out;
                }
            }
        }
    }
    if (!current()) { out.blocked.insert(QStringLiteral("*")); return out; }

    // Where each repaired artist stands now: its new entry must be there with
    // its name and catalog ID; the old one may still be (until a reconnect).
    ZuneHDArtistEntry *entries = nullptr;
    size_t count = 0;
    const auto listed = zune_hd_art_list_artists(m_dev, &entries, &count);
    if (listed != ZUNE_HD_ART_OK) {
        const auto error = libzuneError("Could not read the Zune's artists.");
        for (const auto &r : std::as_const(records))
            if (HdArtistRepairRecords::open(r) || HdArtistRepairRecords::stuck(r)) out.blocked.insert(r.value("artist").toString().toLower());
        out.notices.append(QStringLiteral("Artists being given pictures were left without albums this sync: %1").arg(error));
        return out;
    }
    for (auto &record : records) {
        const auto artist = record.value("artist").toString();
        const auto key = artist.toLower();
        const auto state = record.value("state").toString();
        if (HdArtistRepairRecords::stuck(record) || state == "running" || state == "approved") {
            // An approved artist not run yet keeps its albums off the old
            // entry, or the next run would find them outside its plan.
            out.blocked.insert(key);
            continue;
        }
        if (state != "repaired") continue;
        const quint32 newHandle = record.value("newHandle").toUInt(), oldHandle = record.value("oldHandle").toUInt();
        const ZuneHDArtistEntry *replacement = nullptr;
        bool old = false;
        for (size_t i = 0; i < count; ++i) {
            if (entries[i].snapshot.handle == oldHandle) old = true;
            if (entries[i].snapshot.handle == newHandle && HdArtistRepairRecords::sameArtist(QString::fromUtf8(entries[i].name), artist)
                && HdArtistRepairRecords::guidText(entries[i].snapshot.original_da97).compare(record.value("catalogGuid").toString(), Qt::CaseInsensitive) == 0)
                replacement = &entries[i];
        }
        if (!replacement && !old) {
            // Neither entry is on the Zune: the artist was removed from it.
            HdArtworkRecords::clearPending(serial, artist);
            finishHdRepair(serial, artist);
            continue;
        }
        if (!replacement) {
            record.insert("state", "refused");
            record.insert("everWrote", true);
            record.insert("message", QStringLiteral("The artist's new entry is gone from the Zune while the old one is still there."));
            HdArtistRepairRecords::save(record);
            report(record, "refused");
            out.blocked.insert(key);
            continue;
        }
        if (record.value("oldPresent").toBool() != old) {
            record.insert("oldPresent", old);
            HdArtistRepairRecords::save(record);
        }
        out.overrides.insert(key, newHandle);
        if (old) out.oldPresent.insert(key);
        out.snapshots.insert(key, QByteArray(reinterpret_cast<const char *>(&replacement->snapshot), sizeof(replacement->snapshot)));
        out.repaired.append(record);
    }
    zune_hd_art_free_artists(entries);
    return out;
}
