#include "DeviceWorker.h"
#include "artwork/HdArtistArtStore.h"
#include "artwork/HdArtworkRecords.h"
#include "artwork/HdArtistRepairRecords.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QMap>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <vector>
#include <functional>

extern "C" {
#include "zune.h"
}

namespace {
// Own every byte referenced by the public C config until serve returns. Nothing
// is loaded or edited while the HD is requesting its catalog.
struct Catalog {
    QByteArray artist, guid, biography;
    std::array<QByteArray, ZUNE_HD_ART_ASSET_MAX> ids, images;
    ZuneHDArtConfig config{};

    bool load(const QString &name, const QVariantMap &manifest, QString &error,
              const QString &routingGuid = {}) {
        const auto snapshot = HdArtistArtStore::readSnapshot(manifest, &error);
        if (!error.isEmpty() || snapshot.isEmpty()) return false;
        artist = name.toUtf8();
        guid = (routingGuid.isEmpty() ? snapshot.value("catalogGuid").toString() : routingGuid).toLower().toUtf8();
        biography = snapshot.value("biography").toString().toUtf8();
        config.version = ZUNE_HD_ART_API_VERSION;
        config.artist_name = artist.constData();
        config.catalog_guid = guid.constData();
        config.duration_ms = 240000;
        config.biography = biography.isEmpty() ? nullptr : biography.constData();
        config.biography_size = size_t(biography.size());
        const auto image = [&](int index, const QVariantMap &value) {
            ids[index] = value.value("id").toString().toUtf8();
            images[index] = value.value("jpeg").toByteArray();
            return ZuneHDArtImage{ids[index].constData(),
                reinterpret_cast<const uint8_t *>(images[index].constData()),
                size_t(images[index].size())};
        };
        config.background = image(0, snapshot.value("background").toMap());
        if (!routingGuid.isEmpty()) {
            // Firmware already owns this catalog identity. Route the prepared
            // content through it without mutating saved revisions or DA97.
            ids[0] = guid;
            bool valid = false;
            const int nibble = guid.right(1).toInt(&valid, 16);
            if (!valid || ids[0].isEmpty()) { error = "Invalid existing catalog identity."; return false; }
            ids[0][ids[0].size() - 1] = QByteArray::number(nibble ^ 1, 16).front();
            config.background.guid = ids[0].constData();
        }
        config.thumbnail = image(1, snapshot.value("thumbnail").toMap());
        const auto gallery = snapshot.value("gallery").toList();
        if (gallery.size() > ZUNE_HD_ART_GALLERY_MAX) {
            error = QStringLiteral("Too many HD gallery images."); return false;
        }
        config.gallery_count = size_t(gallery.size());
        for (int i = 0; i < gallery.size(); ++i)
            config.gallery[i] = image(i + 2, gallery[i].toMap());
        if (zune_hd_art_validate(&config) != ZUNE_HD_ART_OK) {
            error = QString::fromUtf8(zune_get_error());
            if (error.isEmpty()) error = QStringLiteral("Invalid HD artist artwork.");
            return false;
        }
        return true;
    }
    // Serve the thumbnail and gallery IDs this Zune was offered before for
    // this catalog: it asks again for IDs it knows, and an ID it cannot get
    // back is a picture it can never update. Unusable entries change nothing.
    void reuseAdvertised(const QVariantMap &entry) {
        if (entry.isEmpty()) return;
        const auto canonical = [](const QString &id) {
            const QUuid parsed(id);
            return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == id;
        };
        auto next = ids;
        const auto thumbnail = entry.value("thumbnail").toString().toLower();
        if (canonical(thumbnail)) next[1] = thumbnail.toUtf8();
        const auto gallery = entry.value("gallery").toStringList();
        for (size_t i = 0; i < config.gallery_count && i < size_t(gallery.size()); ++i) {
            const auto id = gallery.at(qsizetype(i)).toLower();
            if (canonical(id)) next[i + 2] = id.toUtf8();
        }
        QSet<QByteArray> seen{guid, next[0]};
        for (size_t i = 1; i < config.gallery_count + 2; ++i) {
            if (seen.contains(next[i])) return;
            seen.insert(next[i]);
        }
        ids = next;
        config.thumbnail.guid = ids[1].constData();
        for (size_t i = 0; i < config.gallery_count; ++i) config.gallery[i].guid = ids[i + 2].constData();
    }
    // The IDs just offered, keeping earlier gallery slots this set no
    // longer fills so a later picture there gets its old ID back.
    QVariantMap advertisedEntry(const QString &name, const QVariantMap &earlier) const {
        auto gallery = earlier.value("gallery").toStringList();
        for (size_t i = 0; i < config.gallery_count; ++i) {
            const auto id = QString::fromUtf8(ids[i + 2]);
            if (qsizetype(i) < gallery.size()) gallery[qsizetype(i)] = id; else gallery.append(id);
        }
        return {{"artist", name}, {"thumbnail", QString::fromUtf8(ids[1])}, {"gallery", gallery},
                {"offeredAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    }
};

QString catalogGuidText(const uint8_t wire[16]) { return HdArtistRepairRecords::guidText(wire); }

QVariantMap enrollmentSnapshot(const ZuneHDArtistSnapshot &snapshot) {
    const auto bytes = [](const uint8_t *data, int size) {
        return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(data), size).toBase64());
    };
    return {{"version", snapshot.version}, {"handle", snapshot.handle}, {"storageId", snapshot.storage_id},
        {"format", snapshot.format}, {"nameLength", snapshot.name_len}, {"filenameLength", snapshot.filename_len},
        {"nameWire", bytes(snapshot.name_wire, snapshot.name_len)},
        {"filenameWire", bytes(snapshot.filename_wire, snapshot.filename_len)},
        {"persistentId", bytes(snapshot.persistent_id, 16)}, {"da99", bytes(snapshot.da99, 16)},
        {"originalDa97", bytes(snapshot.original_da97, 16)}, {"serial", QString::fromUtf8(snapshot.serial)}};
}

// A receipt proves a previous fully acknowledged set on this exact device
// artist. DA97 alone never proves that firmware has downloaded the images.
QString deliveryPath(const QString &serial, const QString &artist) { return HdArtworkRecords::deliveryPath(serial, artist); }
QString deliveryFingerprint(const Catalog &catalog) {
    QVariantList parts{QString::fromUtf8(catalog.guid), QString::fromUtf8(catalog.biography)};
    for (size_t i=0;i<catalog.config.gallery_count+2;++i) {
        parts.append(QString::fromUtf8(catalog.ids[i]));
        parts.append(QString::fromLatin1(QCryptographicHash::hash(catalog.images[i], QCryptographicHash::Sha256).toHex()));
    }
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(parts).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
bool receiptIdentityValid(const ZuneHDArtistSnapshot &snapshot, const Catalog &catalog, const QString &serial) {
    bool persistent=false;
    for (const auto byte : snapshot.persistent_id) persistent |= byte != 0;
    return snapshot.handle && persistent && !serial.isEmpty()
        && QString::fromUtf8(snapshot.serial)==serial
        && catalogGuidText(snapshot.original_da97).toUtf8()==catalog.guid;
}
QVariantMap deliveryRecord(const ZuneHDArtistSnapshot &snapshot, const Catalog &catalog,
                          const QVariantMap &manifest) {
    return {{"version",1}, {"snapshot",enrollmentSnapshot(snapshot)},
        {"revision",manifest.value("revision")}, {"fingerprint",deliveryFingerprint(catalog)}};
}
// Picture IDs each Zune was offered, per catalog GUID (HdArtworkRecords).
QString advertisedPath(const QString &serial) { return HdArtworkRecords::advertisedPath(serial); }
QVariantMap loadAdvertised(const QString &path) { return HdArtworkRecords::load(path); }

// Another artist answered in a session, loaded once per album step. Heap
// owned: the config points into the catalog's own bytes.
struct OtherCatalog {
    QString artist;
    QVariantMap manifest;
    Catalog catalog;
};
bool alreadyDelivered(const QString &path, const QVariantMap &expected) {
    QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size()>65536) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto bytes=file.read(65537);
    return bytes.size()<=65536 && QJsonDocument::fromJson(bytes).toVariant().toMap()==expected;
}
bool saveDelivery(const QString &path, const QVariantMap &record) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path); file.setDirectWriteFallback(false);
    const auto bytes=QJsonDocument::fromVariant(record).toJson(QJsonDocument::Compact);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
        && file.write(bytes)==bytes.size() && file.commit();
}

// Enrollment is an identity write. Keep its exact preimage durable before
// asking libzune to revalidate/write, independently of queue JSON debounce.
bool saveEnrollmentJournal(const QString &path, const QVariantMap &record, QString &error) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) { error = "Could not create the HD artwork recovery directory."; return false; }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const auto bytes = QJsonDocument::fromVariant(record).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush() || ::fsync(file.handle()) != 0 || !file.commit()) {
        error = "Could not save the HD artwork recovery journal. No further device writes were attempted.";
        return false;
    }
    // Persist both the renamed journal and a newly created journal directory.
    for (const auto &directory : {info.absolutePath(), QFileInfo(info.absolutePath()).absolutePath()}) {
        const int descriptor = ::open(QFile::encodeName(directory).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (descriptor < 0) { error = "Could not verify durable HD artwork recovery storage."; return false; }
        const bool durable = ::fsync(descriptor) == 0;
        ::close(descriptor);
        if (!durable) { error = "Could not verify durable HD artwork recovery storage."; return false; }
    }
    return true;
}

// A crash between enrollment and indexing must resume indexing, never repeat
// enrollment or silently assume it completed. Only exact live identity can
// recover a journal; changed IDs or an unresolved zero GUID require review.
bool pendingEnrollment(const ZuneHDArtistSnapshot &snapshot, const QString &artist,
                       const QString &serial, QString &path, QVariantMap &record, QString &error) {
    const QDir directory(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/hd-art-enrollment");
    const auto files = directory.entryInfoList({"*.json"}, QDir::Files);
    if (files.size() > 4096) { error = "HD artwork recovery has too many records to verify safely."; return false; }
    for (const auto &info : files) {
        if (info.size() > 65536) { error = "An HD artwork recovery record is too large to verify."; return false; }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) { error = "An HD artwork recovery record cannot be read."; return false; }
        const auto saved = QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
        if (saved.isEmpty()) { error = "An HD artwork recovery record is unreadable. Review it before retrying."; return false; }
        if (saved.value("deviceSerial").toString() != serial
            || saved.value("artist").toString().compare(artist, Qt::CaseInsensitive) != 0) continue;
        const auto state = saved.value("state").toString();
        if (state == "reindexed") continue;
        auto expected = saved.value("snapshot").toMap();
        auto current = enrollmentSnapshot(snapshot);
        expected.remove("originalDa97"); current.remove("originalDa97");
        const auto actualGuid = catalogGuidText(snapshot.original_da97);
        if (expected != current || actualGuid.isEmpty()
            || actualGuid.compare(saved.value("catalogGuid").toString(), Qt::CaseInsensitive) != 0) {
            error = "An earlier HD enrollment needs review. Its saved identity does not match the current artist; nothing was changed.";
            return false;
        }
        if (!path.isEmpty()) { error = "Several incomplete HD enrollment records need review before retrying."; return false; }
        path = info.absoluteFilePath(); record = saved;
    }
    return true;
}

struct ServeContext {
    std::function<int(ZuneDevice *)> ready;
    std::function<void(const ZuneHDArtResult *)> progress;
};
int readyCallback(ZuneDevice *dev, void *p) {
    return static_cast<ServeContext *>(p)->ready(dev);
}
void progressCallback(const ZuneHDArtResult *result, void *p) {
    static_cast<ServeContext *>(p)->progress(result);
}
}

void DeviceWorker::doForgeAlbums(const QVariantList &buckets) {
    const auto first = buckets.value(0).toMap();
    const QString runToken = first.value("_forgeRunToken").toString();
    const QString serial = first.value("_deviceSerial").toString();
    const quint64 generation = first.value("_deviceGeneration").toULongLong();
    const auto current = [&] {
        if (!m_dev || zune_is_aborted(m_dev)) return false;
        if (runToken.isEmpty()) return true; // Existing non-sync callers.
        return !serial.isEmpty() && generation == m_spokenGeneration.load()
            && serial == QString::fromUtf8(zune_get_serial(m_dev));
    };
    const auto done = [&](int ok, int failed) {
        emit forgeDone(ok, failed);
        emit forgeBatchDone(runToken, ok, failed);
    };
    // A repair-only sync sends one marker with no album: never counted.
    int albumOps = 0;
    QSet<QString> withMusic;
    for (const auto &value : buckets) {
        const auto bucket = value.toMap();
        if (bucket.value("_hdRepairOnly").toBool()) continue;
        ++albumOps;
        if (!bucket.value("_hdArtworkOnly").toBool()) withMusic.insert(bucket.value("albumartist").toString().toLower());
    }
    if (!current()) { done(0, albumOps); return; }

    // Pictures for artists already on the HD, confirmed by the user: the
    // repair runs before any album is linked, so new albums of a repaired
    // artist link to its new entry, never the old one.
    const bool pavo = zune_get_family(m_dev) == ZUNE_FAMILY_PAVO;
    const auto repairs = pavo && !runToken.isEmpty() ? runHdRepairs(serial, generation, runToken, withMusic) : HdRepairs{};
    for (const auto &notice : repairs.notices)
        emit hdArtistRepaired(serial, generation, QString(), {{"runToken", runToken}, {"status", "notice"}, {"message", notice}});
    if (repairs.stop) { done(0, albumOps); doSever(); return; }
    // The whole album step shares one read of the Zune's albums and one
    // progress count (albums, artists, and on the HD each artist's session).
    ForgeRun run;
    // Albums of a repaired artist link to its new entry. An artist whose
    // repair is unfinished gets no album links until it is: its songs keep
    // their album repair record and get albums in a later sync.
    const auto forge = [&](const QVariantList &music, QHash<QString, quint32> overrides = {}) -> QPair<int, int> {
        QVariantList allowed;
        int held = 0;
        for (const auto &value : music) {
            const auto bucket = value.toMap();
            if (bucket.value("_hdRepairOnly").toBool()) continue;
            const auto key = bucket.value("albumartist").toString().toLower();
            if (repairs.blocked.contains(QStringLiteral("*")) || repairs.blocked.contains(key)) { ++held; continue; }
            if (repairs.overrides.contains(key)) overrides.insert(key, repairs.overrides.value(key));
            allowed.append(value);
        }
        if (held) qInfo().noquote() << "[hd-artwork]" << held << "album(s) wait for an unfinished picture repair";
        if (held) forgeStep(run, held);
        auto counts = allowed.isEmpty() ? QPair<int, int>{0, 0} : forgeAlbumsCore(allowed, overrides, &run);
        counts.second += held;
        return counts;
    };

    // Ordinary unconfigured sync keeps its existing batch behavior.
    bool configured = repairs.any;
    QSet<QString> albumArtists;
    for (const auto &value : buckets) {
        const auto bucket = value.toMap();
        configured |= !bucket.value("hdArtistArt").toMap().isEmpty()
            || bucket.value("_hdArtworkOnly").toBool()
            || bucket.value("_hdRepairOnly").toBool();   // repairs or waiting artists
        if (!bucket.value("_hdRepairOnly").toBool()) albumArtists.insert(bucket.value("albumartist").toString().toLower());
    }
    const auto finish = [&](int okOps, int failedOps) {
        run.done = run.units;
        emit forgeProgress(run.done, qMax(1, run.units));
        done(okOps, failedOps);
    };
    if (!configured) {
        run.units = albumOps + int(albumArtists.size());
        const auto counts = forge(buckets);
        finish(counts.first, counts.second);
        return;
    }

    QMap<QString, QVariantList> groups;
    for (const auto &value : buckets) {
        const auto bucket = value.toMap();
        // A mixed/stale queue is never permission to touch a different device.
        if (bucket.value("_forgeRunToken").toString() != runToken
            || bucket.value("_deviceSerial").toString() != serial
            || bucket.value("_deviceGeneration").toULongLong() != generation) {
            done(0, albumOps); return;
        }
        if (bucket.value("_hdRepairOnly").toBool()) continue;
        groups[bucket.value("albumartist").toString().toLower()].append(value);
    }
    int ok = 0, failed = 0;
    // libzune retries a stream open the HD refuses while busy (about 75 s of
    // pauses). A session that still cannot start is not the end of artwork
    // for the sync: the next artist tries again. Two in a row mean the HD's
    // network is unavailable, and later artists skip their sessions. Artwork
    // never keeps albums from being created.
    int networkFailures = 0;
    bool stopped = false;
    const bool hd = pavo;

    // Every other artist with pictures is answered in every session: the HD
    // refreshes artists it already has (alphabetically, in some sessions),
    // asking for each by its catalog and earlier picture IDs, and a
    // single-artist session answered those with 404.
    std::vector<std::unique_ptr<OtherCatalog>> others;
    if (hd && !serial.isEmpty()) {
        QMap<QString, QString> known;   // lower name -> catalog GUID this Zune knows
        const auto records = HdArtworkRecords::knownCatalogs(serial);
        for (auto k = records.cbegin(); k != records.cend(); ++k) known.insert(k.key().toLower(), k.value());
        const auto offered = loadAdvertised(advertisedPath(serial)).value("catalogs").toMap();
        QMap<QString, QPair<QString, QVariantMap>> sources;  // lower name -> (name, manifest)
        for (const auto &list : {first.value("_hdOtherCatalogs").toList(), first.value("_hdRepairs").toList()})
            for (const auto &value : list) {
                const auto entry = value.toMap();
                const auto name = entry.value("artist").toString();
                if (!name.isEmpty() && !entry.value("manifest").toMap().isEmpty())
                    sources.insert(name.toLower(), {name, entry.value("manifest").toMap()});
            }
        for (auto g = groups.cbegin(); g != groups.cend(); ++g)
            for (const auto &value : g.value()) {
                const auto bucket = value.toMap();
                const auto manifest = bucket.value("hdArtistArt").toMap();
                if (manifest.isEmpty()) continue;
                sources.insert(g.key(), {bucket.value("albumartist").toString(), manifest});
                break;
            }
        for (auto source = sources.cbegin(); source != sources.cend(); ++source) {
            const auto &[name, manifest] = source.value();
            if (HdArtistArtStore::isPlaceholderArtist(name)) continue;
            auto other = std::make_unique<OtherCatalog>();
            other->artist = name; other->manifest = manifest;
            const auto routing = known.value(source.key());
            const auto own = manifest.value("catalogGuid").toString().toLower();
            QString loadError;
            if (!other->catalog.load(name, manifest, loadError, routing.isEmpty() || routing == own ? QString() : routing))
                continue;
            other->catalog.reuseAdvertised(offered.value(QString::fromUtf8(other->catalog.guid)).toMap());
            others.push_back(std::move(other));
        }
        // A session answers at most 63 others. Repaired and waiting artists
        // come first: one the HD asks for and is told "not found" is lost.
        const auto pending = HdArtworkRecords::pendingArtists(serial);
        const auto rank = [&](const OtherCatalog &o) {
            const auto key = o.artist.toLower();
            return repairs.overrides.contains(key) ? 0 : pending.contains(key) ? 1 : 2;
        };
        std::stable_sort(others.begin(), others.end(), [&](const auto &a, const auto &b) { return rank(*a) < rank(*b); });
    }
    QSet<QString> deliveredRepairs, reportedArtists;
    // Another artist's pictures arrived in a session (the HD refreshed it):
    // remember the delivery as that artist's own session would.
    // The HD acknowledged every picture, so the artist no longer waits; a
    // receipt also needs the artist's exact identity read back.
    const auto rememberOther = [&](const OtherCatalog &other) {
        if (!HdArtworkRecords::clearPending(serial, other.artist))
            qWarning().noquote() << "[hd-artwork] could not update the waiting record for" << other.artist;
        qInfo().noquote() << "[hd-artwork]" << other.artist << "pictures delivered when the HD refreshed it";
        const auto key = other.artist.toLower();
        ZuneHDArtistSnapshot live{};
        if (repairs.snapshots.contains(key)) {
            // A repaired artist: its old entry may still be there, so read
            // its identity from the list taken before the sessions.
            std::memcpy(&live, repairs.snapshots.value(key).constData(), sizeof(live));
            if (receiptIdentityValid(live, other.catalog, serial))
                saveDelivery(deliveryPath(serial, other.artist), deliveryRecord(live, other.catalog, other.manifest));
            finishHdRepair(serial, other.artist);
            deliveredRepairs.insert(key);
            return;
        }
        if (zune_hd_art_inspect_artist(m_dev, other.catalog.artist.constData(), &live) == ZUNE_HD_ART_OK && live.handle
            && receiptIdentityValid(live, other.catalog, serial))
            saveDelivery(deliveryPath(serial, other.artist), deliveryRecord(live, other.catalog, other.manifest));
    };
    // An artist whose pictures could not be sent still gets its catalog ID,
    // so the HD can ask for them when it next refreshes its artists, and is
    // recorded as waiting: every later session answers it. An existing artist
    // with another or no ID, or any refusal, falls back to ordinary albums.
    const auto organizeWaiting = [&](const QVariantList &music, const QString &artist, const QString &key,
                                     const QVariantMap &manifest, bool &uncertain) -> QPair<int, int> {
        uncertain = false;
        if (music.isEmpty()) return {0, 0};
        Catalog waiting;
        QString loadError;
        if (hd && !serial.isEmpty() && !manifest.isEmpty() && waiting.load(artist, manifest, loadError)) {
            ZuneHDArtistResult created{};
            const auto status = zune_hd_art_ensure_artist(m_dev, waiting.artist.constData(), waiting.guid.constData(), &created);
            if (status == ZUNE_HD_ART_OK && created.handle) {
                if (!HdArtworkRecords::setPending(serial, artist, QString::fromUtf8(waiting.guid)))
                    qWarning().noquote() << "[hd-artwork] could not record" << artist << "as waiting for pictures";
                qInfo().noquote() << "[hd-artwork]" << artist << "organized with its catalog ID; pictures are waiting";
                return forge(music, {{key, created.handle}});
            }
            if (created.write_attempted || created.transport_uncertain) { uncertain = true; return {0, int(music.size())}; }
        }
        return forge(music);
    };
    // Every other artist for a session of its own, each with catalog and
    // picture IDs unique in that session (at most 63).
    const auto collectOthers = [&](const OtherCatalog *primary, std::vector<ZuneHDArtConfig> &configs,
                                   std::vector<OtherCatalog *> &answered) {
        QSet<QByteArray> taken{primary->catalog.guid};
        for (size_t i = 0; i < primary->catalog.config.gallery_count + 2; ++i) taken.insert(primary->catalog.ids[i]);
        for (const auto &other : others) {
            if (other.get() == primary || answered.size() >= 63) continue;
            QSet<QByteArray> ids{other->catalog.guid};
            for (size_t i = 0; i < other->catalog.config.gallery_count + 2; ++i) ids.insert(other->catalog.ids[i]);
            if (ids.intersects(taken)) continue;
            taken.unite(ids);
            configs.push_back(other->catalog.config);
            answered.push_back(other.get());
        }
    };
    // Repaired artists the HD has not taken pictures for yet: sessions of
    // their own, each answering every other one, while they bring pictures.
    // The HD asks for new entries in order, so the earliest goes first.
    // READY proves only the new entry: the old one may still be there.
    QSet<QString> tried;   // repaired artists given a session of their own this sync
    const auto serveRepaired = [&] {
        auto advertised = loadAdvertised(advertisedPath(serial));
        for (int round = 0; round < 8 && !stopped && current(); ++round) {
            OtherCatalog *primary = nullptr;
            QVariantMap record;
            for (const auto &candidate : repairs.repaired) {
                const auto key = candidate.value("artist").toString().toLower();
                if (deliveredRepairs.contains(key) || tried.contains(key) || candidate.value("sessions").toInt() >= 2) continue;
                const auto found = std::find_if(others.begin(), others.end(),
                                                [&](const auto &o) { return o->artist.toLower() == key; });
                if (found == others.end()) continue;
                if (!primary || candidate.value("newHandle").toUInt() < record.value("newHandle").toUInt()) {
                    primary = found->get(); record = candidate;
                }
            }
            if (!primary) break;
            const auto key = primary->artist.toLower();
            const quint32 newHandle = record.value("newHandle").toUInt();
            tried.insert(key);
            record.insert("sessions", record.value("sessions").toInt() + 1);
            HdArtistRepairRecords::save(record);
            ZuneHDArtConfig config = primary->catalog.config;
            config.duration_ms = 360000;   // end by completion, not mid-transfer
            std::vector<ZuneHDArtConfig> otherConfigs;
            std::vector<OtherCatalog *> answered;
            collectOthers(primary, otherConfigs, answered);
            const int total = int(config.gallery_count) + 2;
            ServeContext callbacks;
            callbacks.ready = [&](ZuneDevice *dev) {
                if (!current()) return -1;
                ZuneHDArtistEntry *entries = nullptr;
                size_t count = 0;
                if (zune_hd_art_list_artists(dev, &entries, &count) != ZUNE_HD_ART_OK) return -1;
                bool found = false;
                for (size_t i = 0; i < count && !found; ++i)
                    found = entries[i].snapshot.handle == newHandle
                        && HdArtistRepairRecords::sameArtist(QString::fromUtf8(entries[i].name), primary->artist)
                        && HdArtistRepairRecords::guidText(entries[i].snapshot.original_da97).toUtf8() == primary->catalog.guid;
                zune_hd_art_free_artists(entries);
                if (found) emit hdArtworkProgress(serial, generation, runToken, primary->artist, 0, total, QStringLiteral("waiting"));
                return found ? 0 : -1;
            };
            callbacks.progress = [&](const ZuneHDArtResult *r) {
                if (r->network_closed || r->status != ZUNE_HD_ART_PARTIAL) return;
                int acknowledged = 0;
                for (size_t i = 0; i < r->asset_count; ++i) acknowledged += r->assets[i].acknowledged > 0;
                emit hdArtworkProgress(serial, generation, runToken, primary->artist, acknowledged, total,
                    !r->ready_called ? QStringLiteral("connecting")
                    : r->http_requests || acknowledged ? QStringLiteral("receiving") : QStringLiteral("waiting"));
            };
            emit hdArtworkProgress(serial, generation, runToken, primary->artist, 0, total, QStringLiteral("connecting"));
            ZuneHDArtResult result{};
            std::vector<ZuneHDArtResult> otherResults(otherConfigs.size());
            const auto status = zune_hd_art_serve_with(m_dev, &config, otherConfigs.data(), otherConfigs.size(),
                readyCallback, &callbacks, progressCallback, &callbacks, &result, otherResults.data());
            forgeStep(run, kSessionUnits);
            int fresh = 0;
            const auto count = [](const ZuneHDArtResult &r) {
                int n = 0;
                for (size_t i = 0; i < r.asset_count; ++i) n += r.assets[i].acknowledged > 0;
                return n;
            };
            qInfo().noquote() << "[hd-artwork] repaired artist session" << primary->artist << "status" << int(status)
                              << "ready" << result.ready_called << "requests" << result.http_requests
                              << "pictures" << count(result) << "of" << total;
            if (result.ready_called && !serial.isEmpty()) {
                auto catalogs = advertised.value("catalogs").toMap();
                const auto offer = [&](const OtherCatalog &o) {
                    const auto id = QString::fromUtf8(o.catalog.guid);
                    catalogs.insert(id, o.catalog.advertisedEntry(o.artist, catalogs.value(id).toMap()));
                };
                offer(*primary);
                for (size_t i = 0; i < answered.size(); ++i) if (otherResults[i].http_requests) offer(*answered[i]);
                advertised.insert("version", 1);
                advertised.insert("catalogs", catalogs);
                if (!saveDelivery(advertisedPath(serial), advertised))
                    qWarning().noquote() << "[hd-artwork] could not record the picture IDs offered to this Zune";
            }
            if (!result.safe_to_continue) { stopped = true; doSever(); break; }
            if (!result.ready_called) {
                if (++networkFailures >= 2) break;
                continue;
            }
            networkFailures = 0;
            fresh += count(result);
            if (status == ZUNE_HD_ART_OK) rememberOther(*primary);
            for (size_t i = 0; i < answered.size(); ++i) {
                if (repairs.overrides.contains(answered[i]->artist.toLower())) fresh += count(otherResults[i]);
                if (otherResults[i].status == ZUNE_HD_ART_OK && otherResults[i].http_requests) rememberOther(*answered[i]);
            }
            // The HD asked for nothing of these artists: it is not going to.
            if (!fresh) break;
        }
    };
    // Progress: every album, and per artist one unit, or a session's worth
    // for an artist with pictures; the sessions after the albums too (at
    // most 4 waiting artists and the repaired ones).
    const auto groupUnits = [&](const QString &key, const QVariantList &group) {
        bool pictures = false;
        for (const auto &value : group)
            pictures |= !value.toMap().value("hdArtistArt").toMap().isEmpty() || value.toMap().value("_hdArtworkOnly").toBool();
        const auto artist = group.first().toMap().value("albumartist").toString();
        return pictures && hd && !HdArtistArtStore::isPlaceholderArtist(artist)
            && !repairs.blocked.contains(key) && !repairs.oldPresent.contains(key) ? kSessionUnits : 1;
    };
    {
        run.units = albumOps;
        for (auto it = groups.cbegin(); it != groups.cend(); ++it) run.units += groupUnits(it.key(), it.value());
        int waitingSessions = 0;
        if (hd && !serial.isEmpty()) {
            const auto waiting = HdArtworkRecords::pendingArtists(serial);
            for (const auto &other : others) {
                const auto key = other->artist.toLower();
                waitingSessions += waiting.contains(key) && !groups.contains(key) && !repairs.overrides.contains(key)
                    && HdArtworkRecords::pendingWantsSession(waiting.value(key).toMap());
            }
        }
        run.units += kSessionUnits * (qMin(4, waitingSessions) + qMin(8, int(repairs.repaired.size())));
        emit forgeProgress(0, qMax(1, run.units));
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        if (!current()) { failed += albumOps - ok - failed; break; }
        const auto group = it.value();
        // The artist (and its session) counts once this group is done.
        run.artistsCounted.insert(it.key());
        int pictureRows = 0;
        for (const auto &value : group) pictureRows += value.toMap().value("_hdArtworkOnly").toBool();
        const auto settled = qScopeGuard([&, units = groupUnits(it.key(), group) + pictureRows] { forgeStep(run, units); });
        QVariantList music;
        int artworkRows = 0;
        for (const auto &value : group) {
            if (value.toMap().value("_hdArtworkOnly").toBool()) ++artworkRows;
            else music.append(value);
        }
        const auto bucket = group.first().toMap();
        const QString artist = bucket.value("albumartist").toString();
        auto manifest = bucket.value("hdArtistArt").toMap();
        bool conflicting = false;
        for (const auto &value : group) {
            const auto other = value.toMap().value("hdArtistArt").toMap();
            conflicting |= other != manifest;
            if (manifest.isEmpty() && !other.isEmpty()) manifest = other;
        }
        if (manifest.isEmpty() && !artworkRows) {
            const auto counts = forge(music);
            ok += counts.first; failed += counts.second;
            continue;
        }
        // Under repair: albums go to the new entry (or wait), and no session
        // of its own while the old entry is still there. Every session
        // answers its catalog; its report comes after the sessions.
        if (repairs.blocked.contains(it.key()) || repairs.blocked.contains(QStringLiteral("*"))
            || repairs.oldPresent.contains(it.key())) {
            const auto counts = forge(music);
            ok += counts.first; failed += counts.second + artworkRows;
            if (repairs.blocked.contains(it.key())) {
                reportedArtists.insert(it.key());
                emit hdArtworkDone(serial, generation, artist, QVariantMap{{"runToken", runToken},
                    {"revision", manifest.value("revision")}, {"catalogGuid", manifest.value("catalogGuid")},
                    {"delivered", false}, {"status", "repair-unfinished"},
                    {"message", QStringLiteral("The picture repair for this artist has not finished, so its new albums "
                                               "wait. The songs are on the Zune.")}});
            }
            continue;
        }
        // Never enroll or serve a placeholder: on the HD it is the firmware's
        // own Unknown Artist, shared by every untagged song.
        if (HdArtistArtStore::isPlaceholderArtist(artist)) {
            const auto counts = forge(music);
            ok += counts.first; failed += counts.second + artworkRows;
            qInfo().noquote() << "[hd-artwork]" << artist << "is a placeholder artist; albums organized without artwork";
            continue;
        }
        if (networkFailures >= 2) {
            bool uncertain = false;
            const auto counts = organizeWaiting(music, artist, it.key(), manifest, uncertain);
            ok += counts.first; failed += counts.second + artworkRows;
            emit hdArtworkDone(serial, generation, artist, QVariantMap{{"runToken", runToken},
                {"revision", manifest.value("revision")}, {"catalogGuid", manifest.value("catalogGuid")},
                {"delivered", false}, {"status", "skipped"},
                {"message", QStringLiteral("Pictures are waiting: the Zune HD's network would not start in "
                                           "this sync. The music and albums were organized, and Zuuned answers "
                                           "the HD's request for these pictures in a later sync.")}});
            qInfo().noquote() << "[hd-artwork]" << artist << "artwork session skipped after repeated network failures; albums organized";
            if (uncertain) { failed += albumOps - ok - failed; doSever(); break; }
            continue;
        }
        QVariantMap report{{"runToken", runToken}, {"revision", manifest.value("revision")},
            {"catalogGuid", manifest.value("catalogGuid")}, {"delivered", false}};
        QString error;
        bool coreCalled = false;
        bool stop = false;
        ZuneHDArtistResult binding{};
        ZuneHDArtResult result{};
        ZuneHDArtStatus bindStatus = ZUNE_HD_ART_INVALID;
        Catalog catalog;
        ZuneHDArtistSnapshot deliveryIdentity{};
        QString journalPath;
        QVariantMap journal;
        bool journalPrepared = false;
        bool artistExisted = false;   // on the HD before this session
        bool networkMissed = false;   // the session never reached READY
        emit hdArtworkProgress(serial, generation, runToken, artist, 0, 0, QStringLiteral("checking"));
        if (conflicting) {
            error = QStringLiteral("Conflicting saved HD artwork for the same artist. Reopen Customize to choose one set.");
        } else if (manifest.isEmpty()) {
            error = QStringLiteral("No prepared HD artwork is available for this artist.");
        } else if (runToken.isEmpty()) {
            error = QStringLiteral("HD artwork requires a current sync session.");
        } else if (zune_get_family(m_dev) != ZUNE_FAMILY_PAVO) {
            error = QStringLiteral("Artist backgrounds are available on Zune HD only.");
            report.insert("status", "unsupported");
        } else if (catalog.load(artist, manifest, error)) {
            ZuneHDArtistSnapshot snapshot{};
            const auto inspected = zune_hd_art_inspect_artist(m_dev, catalog.artist.constData(), &snapshot);
            if (inspected != ZUNE_HD_ART_OK) {
                error = QString::fromUtf8(zune_get_error());
                if (error.isEmpty()) error = "Could not verify this artist on the Zune HD.";
                stop = inspected == ZUNE_HD_ART_IO_ERROR;
                report.insert("statusCode", int(inspected));
            } else if (!snapshot.handle && music.isEmpty()) {
                error = "Sync music by this artist first, then retry its artwork.";
            } else if (snapshot.handle) {
                artistExisted = true;
                const auto existingGuid = catalogGuidText(snapshot.original_da97);
                report.insert("artistHandle", snapshot.handle);
                bool needsReindex = false;
                if (pendingEnrollment(snapshot, artist, serial, journalPath, journal, error)) {
                    journalPrepared = !journalPath.isEmpty();
                    needsReindex = journalPrepared;
                    if (!existingGuid.isEmpty()) {
                        catalog.load(artist, manifest, error, existingGuid);
                        report.insert("routedCatalogGuid", existingGuid);
                    } else {
                        journalPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                            + "/hd-art-enrollment/" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json";
                        journal = {{"version", 1}, {"state", "prepared"}, {"artist", artist},
                            {"deviceSerial", serial}, {"revision", manifest.value("revision")},
                            {"catalogGuid", QString::fromUtf8(catalog.guid)}, {"snapshot", enrollmentSnapshot(snapshot)}};
                        if (current() && saveEnrollmentJournal(journalPath, journal, error)) {
                            journalPrepared = true;
                            bindStatus = zune_hd_art_enroll_artist(m_dev, &snapshot, catalog.guid.constData(), &binding);
                            journal.insert("writeAttempted", bool(binding.write_attempted));
                            journal.insert("transportUncertain", bool(binding.transport_uncertain));
                            journal.insert("state", bindStatus == ZUNE_HD_ART_OK ? "enrolled" : "enrollment-failed");
                            const auto enrollmentError = QString::fromUtf8(zune_get_error());
                            if (!saveEnrollmentJournal(journalPath, journal, error)) stop = true;
                            else if (bindStatus != ZUNE_HD_ART_OK) {
                                error = enrollmentError.isEmpty() ? "HD artist enrollment did not complete." : enrollmentError;
                                stop = binding.write_attempted || binding.transport_uncertain || bindStatus == ZUNE_HD_ART_IO_ERROR;
                            } else needsReindex = true;
                        }
                    }
                    if (needsReindex && error.isEmpty() && !stop && current()) {
                        journal.insert("state", "reindex-intent");
                        if (!saveEnrollmentJournal(journalPath, journal, error)) stop = true;
                        else {
                            emit hdArtworkProgress(serial, generation, runToken, artist, 0, 0, QStringLiteral("indexing"));
                            ZuneHDReindexResult reindex{};
                            const auto status = zune_hd_art_reindex(m_dev, &reindex);
                            report.insert("enrollmentReindexResponse", reindex.response);
                            journal.insert("reindexAccepted", bool(reindex.accepted));
                            journal.insert("reindexResponse", reindex.response);
                            journal.insert("state", reindex.accepted ? "reindexed" : "reindex-failed");
                            const auto reindexError = QString::fromUtf8(zune_get_error());
                            if (!saveEnrollmentJournal(journalPath, journal, error)) stop = true;
                            else if (status != ZUNE_HD_ART_OK || !reindex.safe_to_continue) {
                                error = reindexError.isEmpty() ? "HD artist indexing did not complete. Reconnect before retrying artwork." : reindexError;
                                stop = true;
                            }
                        }
                    }
                }
            }
            if (error.isEmpty() && !stop && current()) {
            const auto advertisedFile = advertisedPath(serial);
            auto advertised = loadAdvertised(advertisedFile);
            catalog.reuseAdvertised(advertised.value("catalogs").toMap()
                .value(QString::fromUtf8(catalog.guid)).toMap());
            const auto receiptPath = deliveryPath(serial, artist);
            // Pending enrollment recovery must complete first. A different or
            // recreated artist, edited content, or another device cannot reuse it.
            if (!journalPrepared && receiptIdentityValid(snapshot, catalog, serial)
                && alreadyDelivered(receiptPath, deliveryRecord(snapshot, catalog, manifest))) {
                const auto counts = music.isEmpty() ? QPair<int,int>{0,0}
                    : forge(music, {{it.key(), snapshot.handle}});
                ok += counts.first; failed += counts.second;
                report.insert("alreadyPresent", counts.second == 0);
                report.insert("status", "already-present");
                if (counts.second) report.insert("message", "Artist album linking did not complete.");
                emit hdArtworkDone(serial, generation, artist, report);
                qInfo().noquote() << "[hd-artwork]" << artist << "previously acknowledged set reused; no artwork session";
                if (!counts.second) ok += artworkRows; else failed += artworkRows;
                continue;
            }
            // Any attempted replacement invalidates the previous receipt,
            // including a partial replacement followed by choosing the old set.
            if (QFileInfo::exists(receiptPath) && !QFile::remove(receiptPath)) {
                error = QStringLiteral("Could not invalidate the previous HD artwork delivery record.");
            } else {
            ServeContext callbacks;
            callbacks.ready = [&](ZuneDevice *dev) {
                if (!current()) return -1;
                emit hdArtworkProgress(serial, generation, runToken, artist, 0,
                    int(catalog.config.gallery_count) + 2, QStringLiteral("organizing"));
                const auto enrollment = binding;
                if (music.isEmpty()) {
                    ZuneHDArtistSnapshot live{};
                    bindStatus = zune_hd_art_inspect_artist(dev, catalog.artist.constData(), &live);
                    auto expectedIdentity = enrollmentSnapshot(snapshot);
                    auto currentIdentity = enrollmentSnapshot(live);
                    expectedIdentity.remove("originalDa97"); currentIdentity.remove("originalDa97");
                    if (bindStatus == ZUNE_HD_ART_OK && (!live.handle || currentIdentity != expectedIdentity
                        || catalogGuidText(live.original_da97).toUtf8() != catalog.guid))
                        bindStatus = ZUNE_HD_ART_IDENTITY_CONFLICT;
                    binding.handle = live.handle;
                    deliveryIdentity = live;
                    binding.transport_uncertain |= bindStatus == ZUNE_HD_ART_IO_ERROR;
                } else {
                    deliveryIdentity = snapshot;
                    bindStatus = zune_hd_art_ensure_artist(dev, catalog.artist.constData(),
                                                           catalog.guid.constData(), &binding);
                }
                binding.write_attempted |= enrollment.write_attempted;
                binding.transport_uncertain |= enrollment.transport_uncertain;
                if (bindStatus != ZUNE_HD_ART_OK) {
                    error = bindStatus == ZUNE_HD_ART_IDENTITY_CONFLICT
                        ? QStringLiteral("The existing artist cannot receive this HD set automatically. Its identity was preserved.")
                        : QString::fromUtf8(zune_get_error());
                    return binding.transport_uncertain ? -2 : -1;
                }
                if (!current()) return -1;
                if (!music.isEmpty() && !receiptIdentityValid(deliveryIdentity, catalog, serial)) {
                    const auto identityStatus = zune_hd_art_inspect_artist(dev, catalog.artist.constData(), &deliveryIdentity);
                    if (identityStatus == ZUNE_HD_ART_IO_ERROR) {
                        error = QString::fromUtf8(zune_get_error());
                        return -2;
                    }
                    if (identityStatus != ZUNE_HD_ART_OK) deliveryIdentity = {};
                }
                coreCalled = true;
                const auto counts = music.isEmpty() ? QPair<int, int>{0, 0}
                    : forge(music, {{it.key(), binding.handle}});
                ok += counts.first; failed += counts.second;
                if (counts.second) {
                    error = QStringLiteral("Artist album linking did not complete.");
                    return zune_autopsy(dev) == 0x02ff ? -2 : -1;
                }
                return 0;
            };
            callbacks.progress = [&](const ZuneHDArtResult *r) {
                int acknowledged = 0;
                for (size_t i = 0; i < r->asset_count; ++i)
                    acknowledged += r->assets[i].acknowledged > 0;
                // Final reports are handled by hdArtworkDone, not mistaken for
                // another live waiting state. Image counts exclude biography.
                if (r->network_closed || r->status != ZUNE_HD_ART_PARTIAL) return;
                const int total = int(r->asset_count);
                const QString stage = !r->ready_called ? QStringLiteral("connecting")
                    : acknowledged == total && total > 0
                        ? (!catalog.biography.isEmpty() && !r->biography_acknowledged
                            ? QStringLiteral("biography") : QStringLiteral("finishing"))
                    : r->http_requests || acknowledged ? QStringLiteral("receiving")
                    : QStringLiteral("waiting");
                emit hdArtworkProgress(serial, generation, runToken, artist, acknowledged, total, stage);
            };
            emit hdArtworkProgress(serial, generation, runToken, artist, 0,
                                    int(catalog.config.gallery_count) + 2, QStringLiteral("connecting"));
            // Other artists, each with IDs unique in this session.
            std::vector<ZuneHDArtConfig> otherConfigs;
            std::vector<OtherCatalog *> answered;
            QSet<QByteArray> taken{catalog.guid};
            for (size_t i = 0; i < catalog.config.gallery_count + 2; ++i) taken.insert(catalog.ids[i]);
            for (const auto &other : others) {
                if (other->artist.compare(artist, Qt::CaseInsensitive) == 0 || answered.size() >= 63) continue;
                QSet<QByteArray> ids{other->catalog.guid};
                for (size_t i = 0; i < other->catalog.config.gallery_count + 2; ++i) ids.insert(other->catalog.ids[i]);
                if (ids.intersects(taken)) continue;
                taken.unite(ids);
                otherConfigs.push_back(other->catalog.config);
                answered.push_back(other.get());
            }
            std::vector<ZuneHDArtResult> otherResults(otherConfigs.size());
            const auto status = zune_hd_art_serve_with(m_dev, &catalog.config, otherConfigs.data(),
                otherConfigs.size(), readyCallback, &callbacks, progressCallback, &callbacks,
                &result, otherResults.data());
            // Later calls (another artist's identity read) clear libzune's error.
            const QString sessionError = QString::fromUtf8(zune_get_error() ? zune_get_error() : "");
            stop = !result.safe_to_continue || binding.transport_uncertain
                || (binding.write_attempted && bindStatus != ZUNE_HD_ART_OK);
            networkMissed = !stop && status == ZUNE_HD_ART_IO_ERROR && !result.ready_called;
            if (networkMissed) ++networkFailures;
            else if (result.ready_called) networkFailures = 0;
            for (size_t i = 0; i < answered.size(); ++i) {
                if (!otherResults[i].http_requests) continue;
                if (!serial.isEmpty() && otherResults[i].ready_called) {
                    auto catalogs = advertised.value("catalogs").toMap();
                    const auto key = QString::fromUtf8(answered[i]->catalog.guid);
                    catalogs.insert(key, answered[i]->catalog.advertisedEntry(answered[i]->artist, catalogs.value(key).toMap()));
                    advertised.insert("version", 1);
                    advertised.insert("catalogs", catalogs);
                }
                if (otherResults[i].status == ZUNE_HD_ART_OK && !stop && current()) rememberOther(*answered[i]);
            }
            // READY means the catalog, with these IDs, was offered to the HD.
            if (result.ready_called && !serial.isEmpty()) {
                auto catalogs = advertised.value("catalogs").toMap();
                const auto key = QString::fromUtf8(catalog.guid);
                catalogs.insert(key, catalog.advertisedEntry(artist, catalogs.value(key).toMap()));
                advertised.insert("version", 1);
                advertised.insert("catalogs", catalogs);
                if (!saveDelivery(advertisedFile, advertised))
                    qWarning().noquote() << "[hd-artwork] could not record the picture IDs offered to this Zune";
            }
            QVariantList assets;
            for (size_t i = 0; i < result.asset_count; ++i)
                assets.append(QVariantMap{{"id", QString::fromUtf8(result.assets[i].guid)},
                    {"requests", result.assets[i].requests}, {"acknowledged", result.assets[i].acknowledged}});
            report.insert("assets", assets);
            report.insert("httpRequests", result.http_requests);
            report.insert("biographyRequests", result.biography_requests);
            report.insert("biographyAcknowledged", result.biography_acknowledged);
            report.insert("artistHandle", binding.handle);
            report.insert("artistCreated", bool(binding.created));
            report.insert("artistWriteAttempted", bool(binding.write_attempted));
            report.insert("transportUncertain", bool(result.transport_uncertain || binding.transport_uncertain));
            report.insert("sessionClosed", bool(result.network_closed));
            report.insert("readyCalled", bool(result.ready_called));
            report.insert("reconnectRequired", stop);
            report.insert("statusCode", int(status));
            const bool delivered = status == ZUNE_HD_ART_OK && coreCalled
                && error.isEmpty() && !stop;
            report.insert("delivered", delivered);
            if (delivered && current() && deliveryIdentity.handle == binding.handle
                && receiptIdentityValid(deliveryIdentity, catalog, serial))
                report.insert("deliveryRemembered", saveDelivery(receiptPath, deliveryRecord(deliveryIdentity, catalog, manifest)));
            if (delivered && !serial.isEmpty()) HdArtworkRecords::clearPending(serial, artist);
            if (delivered && repairs.overrides.contains(it.key())) { finishHdRepair(serial, artist); deliveredRepairs.insert(it.key()); }
            if (!delivered && error.isEmpty()) {
                if (status == ZUNE_HD_ART_PARTIAL) {
                    error = QStringLiteral("The HD did not request the complete artist set. Some content may already be "
                                           "cached; delivery is incomplete. Zuuned offers it again in the next sync.");
                    // The entry carries its catalog ID: every later session
                    // answers it, and the next sync gives it one of its own.
                    if (result.ready_called && binding.handle && !serial.isEmpty()
                        && !HdArtworkRecords::setPending(serial, artist, QString::fromUtf8(catalog.guid)))
                        qWarning().noquote() << "[hd-artwork] could not record" << artist << "as waiting for pictures";
                }
                else if (status == ZUNE_HD_ART_CANCELLED)
                    error = QStringLiteral("HD artist artwork was cancelled.");
                else if (networkMissed && !artistExisted && !music.isEmpty()) {
                    qInfo().noquote() << "[hd-artwork]" << artist << "session did not start:" << sessionError;
                    error = QStringLiteral("Pictures are waiting: the Zune HD stayed busy and did not start its "
                                           "network for this artist. The music and albums were organized, and "
                                           "Zuuned answers the HD's request for these pictures in a later sync.");
                } else
                    error = QStringLiteral("HD artist artwork did not complete: %1").arg(sessionError);
            }
            }
        }
        }
        if (journalPrepared) {
            journal.insert("delivery", report);
            if (!saveEnrollmentJournal(journalPath, journal, error)) stop = true;
            report.insert("enrollmentJournal", journalPath);
        }
        report.insert("artistWriteAttempted", bool(binding.write_attempted));
        report.insert("reconnectRequired", stop);
        if (stop) report.insert("delivered", false);
        if (!current() && error.isEmpty()) error = "HD artist artwork was cancelled or the device changed.";
        report.insert("message", error);
        qInfo().noquote() << "[hd-artwork] status=" << report.value("statusCode")
                         << "ready=" << report.value("readyCalled")
                         << "requests=" << report.value("httpRequests")
                         << "closed=" << report.value("sessionClosed")
                         << "reconnect=" << report.value("reconnectRequired")
                         << "message=" << error;
        reportedArtists.insert(it.key());
        emit hdArtworkDone(serial, generation, artist, report);
        if (report.value("delivered").toBool()) ok += artworkRows;
        else failed += artworkRows;
        // Optional art failure must not duplicate a possibly written artist.
        // Known enrollment can use its exact handle; ordinary fallback is only
        // permitted when no artist identity write was attempted.
        if (!coreCalled && !stop && current() && (!binding.write_attempted || bindStatus == ZUNE_HD_ART_OK)) {
            bool uncertain = false;
            const auto counts = music.isEmpty() ? QPair<int, int>{0, 0}
                : networkMissed && !artistExisted && !binding.write_attempted
                    ? organizeWaiting(music, artist, it.key(), manifest, uncertain)
                : binding.handle && bindStatus == ZUNE_HD_ART_OK
                    ? forge(music, {{it.key(), binding.handle}}) : forge(music);
            ok += counts.first; failed += counts.second;
            if (uncertain) stop = true;
        } else if (!coreCalled) {
            failed += music.size();
        }
        if (stop) {
            failed += albumOps - ok - failed;
            stopped = true;
            doSever(); // Library skips wire cleanup after an uncertain tunnel.
            break;
        }
    }
    if (!stopped && current() && !repairs.repaired.isEmpty())
        serveRepaired();

    // Artists waiting for pictures (created with their catalog ID, or a set
    // the HD took only part of) that got no session in this sync: one of
    // their own each, answering every other artist, so they are finished
    // without new music. The HD decides what it asks for; READY only checks
    // that the entry is there with this catalog ID. An artist no longer on
    // the HD with that ID stops waiting. One the HD asked nothing of in two
    // such sessions gets no more of its own (HdArtworkRecords).
    if (!stopped && current() && hd && !serial.isEmpty()) {
        auto advertised = loadAdvertised(advertisedPath(serial));
        int sessions = 0;
        for (const auto &candidate : others) {
            if (stopped || !current() || sessions >= 4 || networkFailures >= 2) break;
            OtherCatalog *primary = candidate.get();
            const auto key = primary->artist.toLower();
            const auto waiting = HdArtworkRecords::pendingArtists(serial);
            if (!waiting.contains(key) || !HdArtworkRecords::pendingWantsSession(waiting.value(key).toMap())
                || reportedArtists.contains(key) || tried.contains(key) || repairs.overrides.contains(key)) continue;
            ZuneHDArtistSnapshot live{};
            const auto inspected = zune_hd_art_inspect_artist(m_dev, primary->catalog.artist.constData(), &live);
            if (inspected != ZUNE_HD_ART_OK) {
                if (zune_autopsy(m_dev) == 0x02ff) { stopped = true; doSever(); break; }
                continue;
            }
            if (!live.handle || HdArtistRepairRecords::guidText(live.original_da97).toUtf8() != primary->catalog.guid) {
                HdArtworkRecords::clearPending(serial, primary->artist);
                qInfo().noquote() << "[hd-artwork]" << primary->artist << "is no longer on the HD with its catalog ID; not waiting";
                continue;
            }
            ++sessions;
            std::vector<ZuneHDArtConfig> otherConfigs;
            std::vector<OtherCatalog *> answered;
            collectOthers(primary, otherConfigs, answered);
            ZuneHDArtConfig config = primary->catalog.config;
            // The HD starts asking within the first seconds if it is going
            // to; libzune keeps the session open while it does.
            config.duration_ms = 90000;
            const int total = int(config.gallery_count) + 2;
            ServeContext callbacks;
            callbacks.ready = [&](ZuneDevice *dev) {
                if (!current()) return -1;
                ZuneHDArtistSnapshot again{};
                if (zune_hd_art_inspect_artist(dev, primary->catalog.artist.constData(), &again) != ZUNE_HD_ART_OK
                    || again.handle != live.handle) return -1;
                emit hdArtworkProgress(serial, generation, runToken, primary->artist, 0, total, QStringLiteral("waiting"));
                return 0;
            };
            callbacks.progress = [&](const ZuneHDArtResult *r) {
                if (r->network_closed || r->status != ZUNE_HD_ART_PARTIAL) return;
                int acknowledged = 0;
                for (size_t i = 0; i < r->asset_count; ++i) acknowledged += r->assets[i].acknowledged > 0;
                emit hdArtworkProgress(serial, generation, runToken, primary->artist, acknowledged, total,
                    !r->ready_called ? QStringLiteral("connecting")
                    : r->http_requests || acknowledged ? QStringLiteral("receiving") : QStringLiteral("waiting"));
            };
            emit hdArtworkProgress(serial, generation, runToken, primary->artist, 0, total, QStringLiteral("connecting"));
            ZuneHDArtResult result{};
            std::vector<ZuneHDArtResult> otherResults(otherConfigs.size());
            const auto status = zune_hd_art_serve_with(m_dev, &config, otherConfigs.data(), otherConfigs.size(),
                readyCallback, &callbacks, progressCallback, &callbacks, &result, otherResults.data());
            forgeStep(run, kSessionUnits);
            int pictures = 0;
            for (size_t i = 0; i < result.asset_count; ++i) pictures += result.assets[i].acknowledged > 0;
            qInfo().noquote() << "[hd-artwork] waiting artist session" << primary->artist << "status" << int(status)
                              << "ready" << result.ready_called << "requests" << result.http_requests
                              << "pictures" << pictures << "of" << total;
            if (result.ready_called) {
                auto catalogs = advertised.value("catalogs").toMap();
                const auto offer = [&](const OtherCatalog &o) {
                    const auto id = QString::fromUtf8(o.catalog.guid);
                    catalogs.insert(id, o.catalog.advertisedEntry(o.artist, catalogs.value(id).toMap()));
                };
                offer(*primary);
                for (size_t i = 0; i < answered.size(); ++i) if (otherResults[i].http_requests) offer(*answered[i]);
                advertised.insert("version", 1);
                advertised.insert("catalogs", catalogs);
                if (!saveDelivery(advertisedPath(serial), advertised))
                    qWarning().noquote() << "[hd-artwork] could not record the picture IDs offered to this Zune";
            }
            const bool delivered = status == ZUNE_HD_ART_OK;
            if (result.ready_called && delivered) {
                HdArtworkRecords::clearPending(serial, primary->artist);
                if (receiptIdentityValid(live, primary->catalog, serial))
                    saveDelivery(deliveryPath(serial, primary->artist),
                                 deliveryRecord(live, primary->catalog, primary->manifest));
            }
            for (size_t i = 0; i < answered.size(); ++i)
                if (otherResults[i].status == ZUNE_HD_ART_OK && otherResults[i].http_requests) rememberOther(*answered[i]);
            reportedArtists.insert(key);
            emit hdArtworkDone(serial, generation, primary->artist, QVariantMap{{"runToken", runToken},
                {"catalogGuid", QString::fromUtf8(primary->catalog.guid)}, {"delivered", delivered},
                {"status", delivered ? "waiting-delivered" : "waiting"},
                {"message", delivered ? QString() : QStringLiteral("Still waiting for pictures: the Zune HD did not take "
                                                                   "the whole set. Zuuned answers it again in the next sync.")}});
            if (!result.safe_to_continue) { stopped = true; doSever(); break; }
            if (!result.ready_called) { ++networkFailures; continue; }
            networkFailures = 0;
            // The HD asked for nothing of it: it is not going to now.
            if (!result.http_requests && !pictures) {
                if (!HdArtworkRecords::notePendingSession(serial, primary->artist))
                    qWarning().noquote() << "[hd-artwork] could not update the waiting record for" << primary->artist;
                break;
            }
        }
    }
    // One report per repaired artist that had no session of its own, when
    // something happened to it in this sync: repaired, served or delivered.
    for (const auto &record : repairs.repaired) {
        const auto name = record.value("artist").toString(), key = name.toLower();
        const bool got = deliveredRepairs.contains(key);
        if (reportedArtists.contains(key) || (!got && !tried.contains(key) && !repairs.ranNow.contains(key))) continue;
        emit hdArtworkDone(serial, generation, name, QVariantMap{{"runToken", runToken},
            {"catalogGuid", record.value("catalogGuid")}, {"delivered", got}, {"repaired", true},
            {"status", got ? "repaired-delivered" : "repaired-waiting"},
            {"message", got ? QString() : QStringLiteral("Given a new artist entry for its pictures; the Zune has not "
                                                         "taken them all yet. Zuuned answers it again in the next sync.")}});
    }
    finish(ok, failed);
}
