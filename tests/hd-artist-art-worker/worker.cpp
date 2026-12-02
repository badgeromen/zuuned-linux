#include "DeviceWorker.h"
#include "DeviceService.h"
#include "library/LibraryDb.h"
#include "library/ArtistImageService.h"
#include <memory>
#include "sync/SyncEngine.h"
#include "LibraryService.h"
#include "artwork/HdArtistArtStore.h"
#include "artwork/HdArtworkRecords.h"
#include "sync/AlbumRepairJournal.h"
#include "artwork/HdArtistRepairRecords.h"
#include <QCoreApplication>
#include <QHash>
#include <QSet>
#include <QFileInfo>
#include <QThread>
#include <QCryptographicHash>
#include <QBuffer>
#include <QSettings>
#include <QImage>
#include <QDir>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QFile>
#include <QJsonDocument>
#include <QUuid>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" {
#include "zune.h"
}
// No UsbWatcher or live handle exists. Every reachable device call is wrapped.
// The admission facade has all worker connections removed before faking state.
struct DeviceSpokenTestAccess {
    static std::unique_ptr<DeviceService> create() {
        auto service = std::unique_ptr<DeviceService>(new DeviceService(nullptr, false));
        QObject::disconnect(service.get(), nullptr, service->m_worker, nullptr);
        service->m_connected = true; service->m_family = 0x06;
        service->m_serial = "fixture"; service->m_freeGB = 10;
        return service;
    }
    static void family(DeviceService &service, int family) { service.m_family = family; }
    static void workerSevered(DeviceService &service) { service.m_devicePresent = true; service.onSeverDone(); }
    static void breach(DeviceService &service, const DeviceWorker::BreachData &data) { service.onBreachDone(data); }
};
struct HdArtworkWorkerTestAccess {
    static void attach(DeviceWorker &w) { w.m_dev = reinterpret_cast<ZuneDevice *>(quintptr(1)); w.setSpokenGeneration(7); }
};
struct SyncIdentityTestAccess {
    static void waiting(SyncEngine &engine) {
        active(engine); engine.m_hdArtworkWaiting = true;
        engine.m_hdArtworkPending.insert("Artist");
        engine.m_hdArtworkSnapshots.insert("Artist", {});
    }
    static QVariantMap pinned(const SyncEngine &engine) { return engine.m_hdArtworkSnapshots.value("Artist"); }
    static bool pending(const SyncEngine &engine) { return !engine.m_hdArtworkPending.isEmpty(); }
    static void save(SyncEngine &engine) { engine.persistQueue(); }
    static void device(SyncEngine &engine, DeviceService *device) { engine.m_device = device; }
    static void artistPending(SyncEngine &engine, const QString &id) {
        active(engine); engine.m_totalCount=engine.m_completedCount=1;engine.m_forgeFraction=1;
        engine.m_entries={QVariantMap{{"entryId",id},{"artist","Artist"},{"albumartist","Artist"}}};
        engine.queue()->setStatus(id,"verified");
        engine.queue()->setArtistCompletion(id,"Finishing artist sync");
    }
    static QVariantList results(const SyncEngine &engine) { return engine.m_hdArtworkResults; }
    static QStringList warnings(const SyncEngine &engine) { return engine.m_hdArtworkWarnings; }
    static void forge(SyncEngine &engine, const QVariantMap &bucket, const QVariantMap &manifest) {
        active(engine); engine.m_hdArtworkPreparationFinished = true;
        engine.m_buckets.insert("Artist\tAlbum", bucket);
        engine.m_hdArtworkSnapshots.insert("Artist", manifest);
        engine.beginForge();
    }
    static void preparationFailure(SyncEngine &engine, const QString &error) {
        engine.m_hdArtworkPreparationErrors.insert("Artist", error);
    }
    // This sync sent one song to Artist/Album; the start-of-sync album check
    // is still out when the album step begins.
    static void repairPending(SyncEngine &engine, const QVariantMap &bucket) {
        active(engine); engine.m_hdArtworkPreparationFinished = true;
        engine.m_buckets.clear(); engine.m_buckets.insert("Artist\tAlbum", bucket);
        engine.m_repairBuckets.clear(); engine.m_repairMerged = false; engine.m_repairTracks = 0;
        engine.m_orphanScanPending = true; engine.m_orphanWaiting = false;
        engine.beginForge();
    }
    static void listed(SyncEngine &engine, const QVariantList &artists) {
        engine.m_hdListSerial = "fixture"; engine.m_hdListGeneration = 7; engine.m_hdListPending = true;
        engine.onHdArtistsListed("fixture", 7, artists, {});
    }
    static QList<QVariantMap> candidates(const SyncEngine &engine) { return engine.m_hdRepairCandidates; }
    static void forgeOnlyRepairs(SyncEngine &engine) {
        active(engine); engine.m_hdArtworkPreparationFinished = true;
        engine.m_buckets.clear(); engine.m_repairBuckets.clear(); engine.m_repairMerged = true;
        engine.m_orphanScanPending = false;
        engine.beginForge();
    }
    static void active(SyncEngine &engine) {
        engine.m_isSyncing = true; engine.m_forging = true; engine.m_cancelled = false;
        engine.m_forgeRunToken = "queue-run";
        engine.m_sendDeviceSerial = "fixture"; engine.m_sendDeviceGeneration = 7;

    }
};
namespace {
DeviceWorker *worker;
ZuneDeviceFamily family;
bool aborted, bindingWrite, bindingUncertain, clean, readyWanted, changeGeneration;
bool failLink, failAlbum, failCheckedInventory, failBrand;
// The Zune's albums as the strict list reads them, albums refused by title,
// the autopsy code a refusal leaves (0 = the clean flag decides) and every
// rewire: {id, name, artist, tracks}.
struct FakeAlbumObject { quint32 id; QByteArray name, artist; QList<quint32> tracks; };
QList<FakeAlbumObject> deviceAlbums;
QSet<QByteArray> refusedAlbums;
uint16_t autopsyCode;
QVariantList rewires, forgedAlbums;
QList<QPair<int,int>> forgeSteps;
bool existingArtist, unboundArtist, enrollmentFails, enrollmentJournalFound, cancelAfterReindex;
unsigned char persistentIdentity;
int inspectedCount, enrolledCount, reindexedCount;
QByteArray savedGuid;
QByteArray servedGuid;
QByteArray servedThumb;
QList<QByteArray> servedGallery;
bool orphansFail;
int orphanCalls;

ZuneHDArtStatus serveStatus, bindStatus;
int served, ensured, ordinaryArtists, albums, links, severed, clears, reads;
QList<quint32> linkArtists;
QVariantList reports, progresses;
int okCount, failCount;
QString emittedToken;
}
extern "C" { extern size_t otherCount; extern QList<QByteArray> otherGuids; extern bool firstOtherDelivered; }
// The HD's artist entries and the picture repair, as the fake libzune sees them.
struct FakeHdArtist { QByteArray name; quint32 handle; QByteArray guid; };
namespace {
QList<FakeHdArtist> hdArtists;
// Artists the fake inspection finds by name, with their catalog ID (waiting
// artists); any other name answers as before.
QHash<QByteArray, FakeHdArtist> liveArtists;
// The HD asks for nothing in the session; the last session's duration.
bool quietHd; unsigned servedDuration;
int listCalls, runCalls, planCalls, lastRunCount;
bool listFails, runKeepsOld;
enum { RunComplete, RunRefused, RunUncertain, RunExplicit } runMode;
quint32 nextNewHandle;
void wireGuid(const QByteArray &text, uint8_t out[16]) {
    std::memset(out, 0, 16);
    if (text.isEmpty()) return;
    const auto raw = QUuid(QString::fromUtf8(text)).toRfc4122();
    const unsigned order[] = {3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
    for (unsigned i = 0; i < 16; ++i) out[i] = uint8_t(raw[int(order[i])]);
}
QByteArray fakePlan(const QString &artist, const QString &guid, quint32 old) {
    return "PLAN\x1f" + artist.toUtf8() + "\x1f" + guid.toUtf8() + "\x1f" + QByteArray::number(old);
}
void resetRepairs() {
    hdArtists.clear(); listCalls = runCalls = planCalls = lastRunCount = 0;
    listFails = false; runKeepsOld = true; runMode = RunComplete; nextNewHandle = 901;
}
}
namespace {
void reset(DeviceWorker &w) {
    worker=&w; HdArtworkWorkerTestAccess::attach(w); family=ZUNE_FAMILY_PAVO;
    existingArtist=unboundArtist=enrollmentFails=enrollmentJournalFound=cancelAfterReindex=false;
    inspectedCount=enrolledCount=reindexedCount=0; servedGuid.clear(); servedThumb.clear(); servedGallery.clear();
    orphansFail=false; orphanCalls=0;
    persistentIdentity=0;
    aborted=bindingWrite=bindingUncertain=changeGeneration=failLink=failAlbum=failCheckedInventory=failBrand=false;
    deviceAlbums.clear(); refusedAlbums.clear(); autopsyCode=0; rewires.clear(); forgedAlbums.clear(); forgeSteps.clear();
    clean=readyWanted=true; serveStatus=ZUNE_HD_ART_PARTIAL; bindStatus=ZUNE_HD_ART_OK;
    served=ensured=ordinaryArtists=albums=links=severed=clears=reads=0;
    okCount=failCount=-1; reports.clear(); progresses.clear(); linkArtists.clear(); emittedToken.clear();
    otherCount=0; otherGuids.clear(); firstOtherDelivered=false;
    liveArtists.clear(); quietHd=false; servedDuration=0;
    resetRepairs();
}
}
extern "C" {
void zune_set_error(const char *fmt, ...);
int __wrap_zune_get_orphan_tracks(ZuneDeviceHandle,ZuneTrack **out,int *count) {
    ++orphanCalls; *out=nullptr; *count=0;
    if(orphansFail){zune_set_error("Could not read complete album identities and references; creation must be deferred");return -1;}
    auto *rows=static_cast<ZuneTrack*>(calloc(2,sizeof(ZuneTrack)));
    const char *albums[]={"Lost album","Second lost album"};
    for(int i=0;i<2;i++){rows[i].item_id=0x01000005u+uint32_t(i);rows[i].title=strdup("Song");rows[i].artist=strdup("Band");
        rows[i].album=strdup(albums[i]);rows[i].genre=strdup("Rock");rows[i].tracknumber=uint16_t(i+1);rows[i].duration_ms=1000;}
    *out=rows;*count=2;return 0;
}
ZuneHDArtStatus __wrap_zune_hd_art_list_artists(ZuneDeviceHandle, ZuneHDArtistEntry **out, size_t *count) {
    ++listCalls; *out = nullptr; *count = 0;
    if (listFails) { zune_set_error("Could not verify complete HD artist identity; no automatic retry is safe"); return ZUNE_HD_ART_IO_ERROR; }
    auto *rows = static_cast<ZuneHDArtistEntry *>(calloc(size_t(hdArtists.size()) + 1, sizeof(ZuneHDArtistEntry)));
    for (int i = 0; i < hdArtists.size(); ++i) {
        std::snprintf(rows[i].name, sizeof(rows[i].name), "%s", hdArtists[i].name.constData());
        auto &snap = rows[i].snapshot;
        snap.version = ZUNE_HD_ART_SNAPSHOT_VERSION; snap.handle = hdArtists[i].handle; snap.storage_id = 1;
        snap.format = 0xb218; snap.persistent_id[0] = uint8_t(hdArtists[i].handle);
        std::memcpy(snap.serial, "fixture", 8);
        wireGuid(hdArtists[i].guid, snap.original_da97);
    }
    *out = rows; *count = size_t(hdArtists.size());
    return ZUNE_HD_ART_OK;
}
void __wrap_zune_hd_art_free_artists(ZuneHDArtistEntry *rows) { free(rows); }
// The HD's albums and their covers (representative samples), by album ID.
struct FakeHdAlbum { QByteArray artist, title; uint16_t year; quint32 id; };
QList<FakeHdAlbum> hdAlbums;
QHash<quint32, QByteArray> hdCovers;
int scanCalls, coverReads;
int __wrap_zune_infiltrate(ZuneDeviceHandle, ZuneDBLibrary **out) {
    ++scanCalls;
    auto *lib = static_cast<ZuneDBLibrary *>(calloc(1, sizeof(ZuneDBLibrary)));
    lib->albums = static_cast<ZuneDBAlbum *>(calloc(size_t(hdAlbums.size()) + 1, sizeof(ZuneDBAlbum)));
    for (int i = 0; i < hdAlbums.size(); ++i) {
        lib->albums[i].album_id = hdAlbums[i].id; lib->albums[i].year = hdAlbums[i].year;
        lib->albums[i].title = strdup(hdAlbums[i].title.constData()); lib->albums[i].artist = strdup(hdAlbums[i].artist.constData());
    }
    lib->album_count = int(hdAlbums.size()); lib->is_hd = 1;
    *out = lib; return 0;
}
void __wrap_zune_free_scan(ZuneDBLibrary *lib) {
    if (!lib) return;
    for (int i = 0; i < lib->album_count; ++i) { free(lib->albums[i].title); free(lib->albums[i].artist); }
    free(lib->albums); free(lib);
}
int __wrap_zune_grab_thumb(ZuneDeviceHandle, uint32_t id, const char *path) {
    ++coverReads;
    if (!hdCovers.contains(id)) return -1;
    QFile file(QString::fromUtf8(path));
    return file.open(QIODevice::WriteOnly) && file.write(hdCovers.value(id)) == hdCovers.value(id).size() ? 0 : -1;
}
void __wrap_zune_hd_art_free_plan(uint8_t *plan) { free(plan); }
ZuneHDArtStatus __wrap_zune_hd_art_read_plan(const uint8_t *plan, size_t size, ZuneHDArtistPlanSummary *summary) {
    *summary = {};
    return QByteArray(reinterpret_cast<const char *>(plan), qsizetype(size)).startsWith("PLAN\x1f") ? ZUNE_HD_ART_OK : ZUNE_HD_ART_INVALID;
}
ZuneHDArtStatus __wrap_zune_hd_art_replace_plan_many(ZuneDeviceHandle, const char *const *names, const char *const *guids,
                                                     size_t count, ZuneHDArtistPlanOutcome *outcomes) {
    ++planCalls;
    bool all = true;
    for (size_t i = 0; i < count; ++i) {
        outcomes[i] = {};
        const FakeHdArtist *found = nullptr;
        for (const auto &a : hdArtists) if (a.name.compare(names[i], Qt::CaseInsensitive) == 0) found = &a;
        if (!found) {
            outcomes[i].status = ZUNE_HD_ART_INVALID; all = false;
            std::snprintf(outcomes[i].message, sizeof(outcomes[i].message), "No artist named \"%s\" is on this Zune; nothing was changed", names[i]);
            continue;
        }
        const auto bytes = fakePlan(QString::fromUtf8(names[i]), QString::fromUtf8(guids[i]), found->handle);
        outcomes[i].plan = static_cast<uint8_t *>(malloc(size_t(bytes.size())));
        std::memcpy(outcomes[i].plan, bytes.constData(), size_t(bytes.size()));
        outcomes[i].plan_size = size_t(bytes.size());
        outcomes[i].summary = {found->handle, 1, 2};
    }
    return all ? ZUNE_HD_ART_OK : ZUNE_HD_ART_PARTIAL;
}
ZuneHDArtStatus __wrap_zune_hd_art_replace_run_many(ZuneDeviceHandle, const uint8_t *const *plans, const size_t *sizes,
                                                    size_t count, ZuneHDArtistReplaceOutcome *outcomes) {
    ++runCalls; lastRunCount = int(count);
    ZuneHDArtStatus overall = ZUNE_HD_ART_OK;
    for (size_t i = 0; i < count; ++i) {
        auto &o = outcomes[i]; o = {};
        const auto parts = QByteArray(reinterpret_cast<const char *>(plans[i]), qsizetype(sizes[i])).split('\x1f');
        const auto name = parts.value(1), guid = parts.value(2);
        const quint32 old = parts.value(3).toUInt();
        o.result.old_handle = old; o.result.planned = 3;
        if (runMode == RunRefused) {
            o.status = ZUNE_HD_ART_IDENTITY_CONFLICT; overall = ZUNE_HD_ART_PARTIAL;
            std::snprintf(o.message, sizeof(o.message), "HD artist replacement refused: an object that is not in the plan refers to the artist; nothing was changed");
            continue;
        }
        if (runMode == RunUncertain || runMode == RunExplicit) {
            o.status = ZUNE_HD_ART_IO_ERROR; overall = ZUNE_HD_ART_IO_ERROR;
            o.result.write_attempted = 1; o.result.transport_uncertain = runMode == RunUncertain;
            std::snprintf(o.message, sizeof(o.message), "The Zune refused to move object 5 to the new artist");
            continue;
        }
        quint32 handle = 0;
        for (const auto &a : hdArtists) if (a.name == name && a.guid == guid) handle = a.handle;
        if (!handle) { handle = nextNewHandle++; hdArtists.append({name, handle, guid}); o.result.created = 1; }
        if (!runKeepsOld)
            for (int k = 0; k < hdArtists.size(); ++k) if (hdArtists[k].handle == old) { hdArtists.removeAt(k); break; }
        bool oldThere = false;
        for (const auto &a : hdArtists) oldThere |= a.handle == old;
        o.status = ZUNE_HD_ART_OK; o.result.new_handle = handle; o.result.complete = 1;
        o.result.write_attempted = o.result.created; o.result.moved = 3; o.result.old_present = oldThere;
    }
    return overall;
}
ZuneDeviceFamily __wrap_zune_get_family(ZuneDeviceHandle) { return family; }
const char *__wrap_zune_get_serial(ZuneDeviceHandle) { return "fixture"; }
int __wrap_zune_is_aborted(ZuneDeviceHandle) { return aborted; }
void __wrap_zune_clear_abort(ZuneDeviceHandle) { ++clears; aborted=false; }
void __wrap_zune_sever(ZuneDeviceHandle) { ++severed; }
uint16_t __wrap_zune_autopsy(ZuneDeviceHandle) { return autopsyCode ? autopsyCode : clean ? 0x2001 : 0x02ff; }
uint32_t __wrap_zune_forge_artist(ZuneDeviceHandle,const char*) { ++ordinaryArtists; return 222; }
ZuneAlbumObject *__wrap_zune_get_albums(ZuneDeviceHandle,int *count) { ++reads; *count=0; return nullptr; }
int __wrap_zune_get_albums_checked(ZuneDeviceHandle,ZuneAlbumObject **out,int *count) {
    ++reads; *out=nullptr; *count=0;
    if (failCheckedInventory) return -1;
    if (deviceAlbums.isEmpty()) return 0;
    auto *rows=static_cast<ZuneAlbumObject*>(calloc(size_t(deviceAlbums.size()),sizeof(ZuneAlbumObject)));
    for (int i=0;i<deviceAlbums.size();++i) {
        rows[i].album_id=deviceAlbums[i].id; rows[i].name=strdup(deviceAlbums[i].name.constData());
        rows[i].artist=strdup(deviceAlbums[i].artist.constData());
        rows[i].track_count=uint32_t(deviceAlbums[i].tracks.size());
        rows[i].track_ids=static_cast<uint32_t*>(calloc(size_t(deviceAlbums[i].tracks.size())+1,sizeof(uint32_t)));
        for (int t=0;t<deviceAlbums[i].tracks.size();++t) rows[i].track_ids[t]=deviceAlbums[i].tracks[t];
    }
    *out=rows; *count=int(deviceAlbums.size()); return 0;
}
void __wrap_zune_free_albums(ZuneAlbumObject *rows,int count) {
    for (int i=0;rows&&i<count;++i) { free(rows[i].name); free(rows[i].artist); free(rows[i].track_ids); }
    free(rows);
}
uint32_t __wrap_zune_forge_album(ZuneDeviceHandle,const char *name,const char *artist,const char*,uint32_t *ids,int count) {
    ++albums;
    if (failAlbum || refusedAlbums.contains(QByteArray(name))) return 0;
    QVariantList tracks; for (int i=0;i<count;++i) tracks.append(ids[i]);
    forgedAlbums.append(QVariantMap{{"id",400+albums},{"name",QString::fromUtf8(name)},{"artist",QString::fromUtf8(artist)},{"tracks",tracks}});
    return uint32_t(400+albums);
}
int __wrap_zune_rewire_album(ZuneDeviceHandle,uint32_t id,const char *name,const char *artist,uint32_t *ids,int count) {
    QVariantList tracks; for (int i=0;i<count;++i) tracks.append(ids[i]);
    rewires.append(QVariantMap{{"id",id},{"name",QString::fromUtf8(name)},{"artist",QString::fromUtf8(artist)},{"tracks",tracks}});
    return 0;
}
// A merge re-reads the album's songs live before its rewire (2026-11-14).
int __wrap_zune_get_item_refs(ZuneDeviceHandle,uint32_t id,uint32_t **out,int *count) {
    *out=nullptr; *count=0;
    QVector<uint32_t> ids;
    for (const auto &a : std::as_const(deviceAlbums))
        if (a.id==id) for (auto t : a.tracks) ids.append(uint32_t(t));
    for (const QVariant &v : std::as_const(forgedAlbums)) {
        const QVariantMap a=v.toMap();
        if (a.value("id").toUInt()==id) for (const QVariant &t : a.value("tracks").toList()) ids.append(t.toUInt());
    }
    if (ids.isEmpty()) return 0;
    *out=static_cast<uint32_t*>(calloc(size_t(ids.size()),sizeof(uint32_t)));
    for (int i=0;i<ids.size();++i) (*out)[i]=ids[i];
    *count=int(ids.size()); return 0;
}
int __wrap_zune_link_artist(ZuneDeviceHandle,uint32_t,uint32_t artist) { ++links; linkArtists.append(artist); return failLink ? -1 : 0; }
int __wrap_zune_brand(ZuneDeviceHandle,uint32_t,const uint8_t*,size_t) { return failBrand ? -1 : 0; }
ZuneHDArtStatus __wrap_zune_hd_art_inspect_artist(ZuneDeviceHandle,const char *name,ZuneHDArtistSnapshot *snapshot) {
    ++inspectedCount;*snapshot={};
    if (liveArtists.contains(QByteArray(name))) {
        const auto &a = liveArtists.value(QByteArray(name));
        snapshot->version=ZUNE_HD_ART_SNAPSHOT_VERSION; snapshot->handle=a.handle;
        snapshot->storage_id=1; snapshot->format=0xba03; snapshot->name_len=snapshot->filename_len=3;
        snapshot->persistent_id[0]=uint8_t(a.handle);
        std::memcpy(snapshot->serial,"fixture",8);
        wireGuid(a.guid, snapshot->original_da97);
        return ZUNE_HD_ART_OK;
    }
    if (inspectedCount > 1 && bindStatus != ZUNE_HD_ART_OK) return bindStatus;
    if (!existingArtist) return ZUNE_HD_ART_OK;
    snapshot->version=ZUNE_HD_ART_SNAPSHOT_VERSION; snapshot->handle=777;
    snapshot->storage_id=1; snapshot->format=0xba03;
    snapshot->persistent_id[0]=persistentIdentity;
    snapshot->name_len=snapshot->filename_len=3;
    std::memcpy(snapshot->serial,"fixture",8);
    if (!unboundArtist) {
        const auto raw=QUuid(QString::fromUtf8(savedGuid)).toRfc4122();
        const unsigned order[]={3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
        for(unsigned i=0;i<16;++i)snapshot->original_da97[i]=uint8_t(raw[int(order[i])]);
    }
    return ZUNE_HD_ART_OK;
}
ZuneHDArtStatus __wrap_zune_hd_art_enroll_artist(ZuneDeviceHandle,const ZuneHDArtistSnapshot*,const char*,ZuneHDArtistResult *result) {
    ++enrolledCount;*result={};result->handle=777;result->write_attempted=1;
    const auto path=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-enrollment";
    for(const auto &file:QDir(path).entryInfoList({"*.json"},QDir::Files)) {
        QFile input(file.absoluteFilePath());if(!input.open(QIODevice::ReadOnly))continue;
        const auto record=QJsonDocument::fromJson(input.readAll()).toVariant().toMap();
        enrollmentJournalFound |= record.value("state")=="prepared" && record.value("snapshot").toMap().value("handle").toUInt()==777;
    }
    if(enrollmentFails){result->transport_uncertain=1;return ZUNE_HD_ART_IO_ERROR;}
    unboundArtist=false;
    return ZUNE_HD_ART_OK;
}
ZuneHDArtStatus __wrap_zune_hd_art_reindex(ZuneDeviceHandle,ZuneHDReindexResult *result) {
    ++reindexedCount;*result={};result->attempted=result->accepted=result->safe_to_continue=1;result->response=0x2001;
    if(cancelAfterReindex){result->safe_to_continue=0;return ZUNE_HD_ART_CANCELLED;}
    return ZUNE_HD_ART_OK;
}
ZuneHDArtStatus __wrap_zune_hd_art_ensure_artist(ZuneDeviceHandle,const char*,const char*,ZuneHDArtistResult *r) {
    ++ensured; *r={}; r->handle=bindStatus==ZUNE_HD_ART_OK||bindingWrite ? 777 : 0;
    r->write_attempted=bindingWrite; r->transport_uncertain=bindingUncertain;
    if (changeGeneration) worker->setSpokenGeneration(8);
    return bindStatus;
}
ZuneHDArtStatus __wrap_zune_hd_art_serve(ZuneDeviceHandle dev,const ZuneHDArtConfig *c,
    ZuneHDArtReady ready,void *readyContext,ZuneHDArtProgress progress,void *progressContext,ZuneHDArtResult *r) {
    ++served; servedGuid=c->catalog_guid; servedThumb=c->thumbnail.guid; servedGallery.clear(); servedDuration=c->duration_ms;
    for(size_t i=0;i<c->gallery_count;i++) servedGallery.append(QByteArray(c->gallery[i].guid));
    *r={}; r->status=serveStatus; r->safe_to_continue=clean;
    r->status=ZUNE_HD_ART_PARTIAL;
    r->asset_count=c->gallery_count+2;
    if(progress) progress(r,progressContext);
    if (readyWanted) {
        r->ready_called=1;
        const int rc=ready(dev,readyContext);
        if (rc) r->status=ZUNE_HD_ART_IO_ERROR;
        else if(progress) progress(r,progressContext);
    }
    r->asset_count=c->gallery_count+2;
    for (size_t i=0;i<r->asset_count;i++) {
        const auto &a=i==0?c->background:i==1?c->thumbnail:c->gallery[i-2];
        std::snprintf(r->assets[i].guid,sizeof(r->assets[i].guid),"%s",a.guid);
        r->assets[i].requests=!quietHd&&(i==0||serveStatus==ZUNE_HD_ART_OK);
        r->assets[i].acknowledged=r->assets[i].requests;
    }
    if(progress) progress(r,progressContext);
    r->biography_acknowledged=serveStatus==ZUNE_HD_ART_OK&&c->biography;
    if(progress) progress(r,progressContext);
    if(r->status!=ZUNE_HD_ART_IO_ERROR) r->status=serveStatus;
    r->network_closed=clean; r->transport_uncertain=!clean;
    if(progress) progress(r,progressContext);
    return r->status;
}
// Other artists answered in the same session: recorded, and the first one
// can be marked fully delivered (the HD refreshed it).
size_t otherCount; QList<QByteArray> otherGuids; bool firstOtherDelivered;
ZuneHDArtStatus __wrap_zune_hd_art_serve_with(ZuneDeviceHandle dev,const ZuneHDArtConfig *c,
    const ZuneHDArtConfig *others,size_t count,ZuneHDArtReady ready,void *readyContext,
    ZuneHDArtProgress progress,void *progressContext,ZuneHDArtResult *r,ZuneHDArtResult *otherResults) {
    otherCount=count; otherGuids.clear();
    for(size_t i=0;i<count;i++) otherGuids.append(QByteArray(others[i].catalog_guid));
    const auto status=__wrap_zune_hd_art_serve(dev,c,ready,readyContext,progress,progressContext,r);
    for(size_t i=0;i<count;i++) {
        otherResults[i]={}; otherResults[i].ready_called=r->ready_called; otherResults[i].network_closed=r->network_closed;
        otherResults[i].safe_to_continue=r->safe_to_continue; otherResults[i].asset_count=others[i].gallery_count+2;
        const bool got=firstOtherDelivered&&i==0&&r->ready_called;
        otherResults[i].http_requests=got?otherResults[i].asset_count:0;
        otherResults[i].status=got?ZUNE_HD_ART_OK:ZUNE_HD_ART_PARTIAL;
    }
    return status;
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto root=qEnvironmentVariable("HD_WORKER_TEST_ROOT");
    if(!root.startsWith("/tmp/zuuned-hd-artist-art-worker-")) return 2;
    QImage picture(480,480,QImage::Format_RGB32); picture.fill(Qt::darkBlue);
    const auto source=root+"/source.png"; if(!picture.save(source)) return 2;
    QString error;
    auto manifest=HdArtistArtStore::prepare(root+"/store",{{"background",source},{"biography","An artist biography."}}, {}, &error);
    if(manifest.isEmpty()||!error.isEmpty()) return 2;
    savedGuid=manifest.value("catalogGuid").toString().toUtf8();
    DeviceWorker w;
    QObject::connect(&w,&DeviceWorker::forgeBatchDone,&app,[&](const QString &token,int ok,int fail){emittedToken=token;okCount=ok;failCount=fail;});
    QObject::connect(&w,&DeviceWorker::hdArtworkDone,&app,[&](const QString &,quint64,const QString &,const QVariantMap &r){reports.append(r);});
    QObject::connect(&w,&DeviceWorker::forgeProgress,&app,[&](int current,int total){forgeSteps.append({current,total});});
    QObject::connect(&w,&DeviceWorker::hdArtworkProgress,&app,[&](const QString &,quint64,const QString &,const QString &,int ack,int total,const QString &stage){progresses.append(QVariantMap{{"ack",ack},{"total",total},{"stage",stage}});});
    const QVariantMap base{{"albumartist","Artist"},{"album","Album"},{"trackIds",QVariantList{11u,12u}},
        {"_forgeRunToken","run"},{"_deviceSerial","fixture"},{"_deviceGeneration",7ull},{"hdArtistArt",manifest}};
    int checks=0, failures=0;
    auto check=[&](bool yes,const char *name){++checks;if(!yes)++failures;std::printf("%s %s\n",yes?"PASS":"FAIL",name);};
    reset(w); auto plain=base;plain.remove("hdArtistArt"); w.doForgeAlbums({plain});
    check(served==0&&ensured==0&&ordinaryArtists==1&&albums==1&&links==3&&okCount==1,"unconfigured music retains ordinary artist/album/track flow");
    reset(w); auto unknown=base;unknown["albumartist"]="Unknown Artist"; w.doForgeAlbums({unknown});
    check(served==0&&ensured==0&&inspectedCount==0&&enrolledCount==0&&ordinaryArtists==1&&albums==1&&okCount==1&&reports.isEmpty(),
          "Unknown Artist with saved pictures is organized like plain music: no inspection, ID or session");
    reset(w); unknown["albumartist"]="  {09316835-3188-481C-A359-0F8D2A937AC8} "; w.doForgeAlbums({unknown});
    check(served==0&&ensured==0&&inspectedCount==0&&enrolledCount==0&&ordinaryArtists==1&&okCount==1,
          "the HD's own Unknown Artist key gets no artwork either");
    check(HdArtistArtStore::isPlaceholderArtist("unknown artist")&&HdArtistArtStore::isPlaceholderArtist("  ")
          &&!HdArtistArtStore::isPlaceholderArtist("Unknown Artists")&&!HdArtistArtStore::isPlaceholderArtist("Various Artists"),
          "placeholder names are exact: blank, Unknown Artist and the HD key only");
    reset(w); family=ZUNE_FAMILY_KEEL; w.doForgeAlbums({base});
    check(served==0&&ensured==0&&ordinaryArtists==1&&okCount==1&&reports.size()==1,"Classic bypasses HD API and still organizes music");
    check(!reports.first().toMap().value("delivered").toBool()&&reports.first().toMap().value("status")=="unsupported","Classic reports unsupported without artwork success");
    reset(w); auto stale=base;stale["_deviceGeneration"]=6ull;w.doForgeAlbums({stale});
    check(served+ensured+ordinaryArtists+reads+albums==0&&failCount==1,"stale connection generation touches no hardware");
    reset(w); stale=base;stale["_deviceSerial"]="other";w.doForgeAlbums({stale});
    check(served+ensured+ordinaryArtists+reads+albums==0,"different device serial touches no hardware");
    reset(w); stale=base;stale["_forgeRunToken"]="other-run";w.doForgeAlbums({base,stale});
    check(served+ensured+ordinaryArtists+reads+albums==0&&failCount==2,"mixed run tokens reject whole batch before hardware");
    reset(w); aborted=true;w.doForgeAlbums({base});
    check(served+ensured+ordinaryArtists+albums==0&&clears==0,"existing cancellation is never cleared or retried");
    reset(w); w.doForgeAlbums({base});
    check(served==1&&ensured==1&&ordinaryArtists==0&&albums==1&&okCount==1&&failCount==0,"partial artwork preserves organized music without duplicate fallback");
    check(linkArtists==QList<quint32>{777,777,777},"album and both tracks use ensured artist handle");
    check(reports.size()==1&&!reports[0].toMap().value("delivered").toBool()&&reports[0].toMap().value("assets").toList().size()==2,"partial report retains distinct asset results without false delivery");
    check(progresses.last().toMap().value("ack").toInt()==1&&progresses.last().toMap().value("total").toInt()==2,"image progress excludes configured biography from image total");
    auto sawStage = [](const QString &stage) {
        for (const auto &value : progresses) if (value.toMap().value("stage")==stage) return true;
        return false;
    };
    check(sawStage("checking") && sawStage("connecting") && sawStage("organizing")
          && sawStage("waiting") && sawStage("receiving"),
          "worker publishes setup and waiting stages before any image acknowledgement");
    reset(w); serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({base});
    check(sawStage("biography") && progresses.last().toMap().value("stage")=="finishing",
          "all images acknowledged still waits for configured biography then session finish");
    check(reports[0].toMap().value("delivered").toBool()&&reports[0].toMap().value("biographyAcknowledged").toInt()==1,"full clean result records biography and image acknowledgments");
    {   // Other artists answered in every session (the HD's refresh asks for them).
        QImage second(480,480,QImage::Format_RGB32); second.fill(Qt::darkRed);
        const auto secondSource=root+"/second.png"; second.save(secondSource);
        QString otherError;
        const auto otherManifest=HdArtistArtStore::prepare(root+"/store2",{{"background",secondSource}},{},&otherError);
        const auto knownManifest=HdArtistArtStore::prepare(root+"/store3",{{"background",secondSource}},{},&otherError);
        const auto otherGuid=otherManifest.value("catalogGuid").toString().toUtf8();
        const auto knownGuid=knownManifest.value("catalogGuid").toString().toUtf8();
        check(!otherManifest.isEmpty()&&!knownManifest.isEmpty()&&otherGuid!=savedGuid&&knownGuid!=otherGuid,
              "fixture: three artists with their own catalog IDs");
        reset(w); serveStatus=ZUNE_HD_ART_OK;
        auto other=base; other["albumartist"]="ZZOther"; other["album"]="Other album"; other["trackIds"]=QVariantList{21u};
        other["hdArtistArt"]=otherManifest;
        w.doForgeAlbums({base,other});
        check(served==2&&otherCount==1&&otherGuids==QList<QByteArray>{savedGuid},
              "each session also answers the other artists of the same sync, never itself");
        reset(w); serveStatus=ZUNE_HD_ART_OK;
        auto pinned=base; pinned["_hdOtherCatalogs"]=QVariantList{QVariantMap{{"artist","Known"},{"manifest",knownManifest}}};
        w.doForgeAlbums({pinned});
        check(served==1&&otherCount==1&&otherGuids==QList<QByteArray>{knownGuid},
              "artists this Zune already has, pinned by the sync, are answered too");
        HdArtworkRecords::setPending("fixture","Known",QString::fromUtf8(knownGuid));
        // Waiting artists are answered only by a session that runs anyway:
        // drop the receipt that would let this one be skipped as delivered.
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-delivery").removeRecursively();
        reset(w); serveStatus=ZUNE_HD_ART_OK; firstOtherDelivered=true;
        w.doForgeAlbums({pinned});
        check(!HdArtworkRecords::pendingArtists("fixture").contains("known"),
              "an artist the HD refreshed with every picture no longer waits");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-delivery").removeRecursively();
        reset(w); serveStatus=ZUNE_HD_ART_OK;
        auto twin=base; twin["_hdOtherCatalogs"]=QVariantList{QVariantMap{{"artist","Twin"},{"manifest",manifest}}};
        w.doForgeAlbums({twin});
        check(served==1&&otherCount==0&&reports[0].toMap().value("delivered").toBool(),
              "another artist repeating the session's catalog ID is left out and the session still runs");
        QFile::remove(HdArtworkRecords::pendingPath("fixture"));
    }
    reset(w); bindStatus=ZUNE_HD_ART_IDENTITY_CONFLICT;w.doForgeAlbums({base});
    check(ensured==1&&ordinaryArtists==1&&albums==1&&okCount==1&&severed==0,"proven identity conflict falls back once without replacing artist");
    check(!reports[0].toMap().value("delivered").toBool(),"identity conflict cannot be artwork success");
    reset(w); bindStatus=ZUNE_HD_ART_IO_ERROR;w.doForgeAlbums({base});
    check(ensured==1&&ordinaryArtists==1&&albums==1&&okCount==1&&severed==0
          &&!reports[0].toMap().value("delivered").toBool(),
          "fully framed pre-write artwork validation failure preserves music without reconnect");
    reset(w); bindStatus=ZUNE_HD_ART_IO_ERROR;bindingWrite=true;auto later=plain;later["albumartist"]="ZZOther";w.doForgeAlbums({base,later});
    check(ordinaryArtists==0&&albums==0&&severed==1&&failCount==2,"attempted unknown artist creation stops all fallback and severs");
    check(reports[0].toMap().value("artistHandle").toUInt()==777&&reports[0].toMap().value("reconnectRequired").toBool(),"unknown creation preserves returned handle and reconnect requirement");
    reset(w); clean=false;readyWanted=false;w.doForgeAlbums({base});
    check(served==1&&ordinaryArtists==0&&albums==0&&severed==1,"uncertain transport without callback prevents ordinary fallback");
    reset(w); changeGeneration=true;w.doForgeAlbums({base});
    check(ensured==1&&albums==0&&ordinaryArtists==0,"generation changing during callback prevents album and track writes");
    reset(w); failLink=true;w.doForgeAlbums({base});
    check(albums==1&&links==1&&ordinaryArtists==0&&failCount==1&&!reports[0].toMap().value("delivered").toBool(),"failed artist link stops remaining links and rejects graph success");
    reset(w); failAlbum=true;w.doForgeAlbums({base});
    check(albums==1&&ordinaryArtists==0&&links==0&&failCount==1,"failed callback album is not repeated by optional-art fallback");
    // Album step at scale (November 14): one read of the Zune's albums per
    // run, albums made in the run found by artist and title, one refused
    // album never stopping the rest, and progress over the whole step.
    {
        const auto album = [](const QVariant &v) { return v.toMap(); };
        const auto monotonic = [] {
            for (int i = 1; i < forgeSteps.size(); ++i)
                if (forgeSteps[i].first < forgeSteps[i-1].first || forgeSteps[i].second != forgeSteps[0].second) return false;
            return !forgeSteps.isEmpty() && forgeSteps.last().first == forgeSteps.last().second;
        };
        auto other=base; other["albumartist"]="ZZOther"; other["album"]="Other album"; other["trackIds"]=QVariantList{21u};
        auto third=base; third["albumartist"]="ZZThird"; third["album"]="Third album"; third["trackIds"]=QVariantList{31u};
        reset(w); w.doForgeAlbums({base,other,third});
        check(reads==1&&albums==3&&okCount==3&&failCount==0,"one read of the Zune's albums serves every artist's group");
        check(monotonic()&&forgeSteps.last().second==3+3*12,
              "album step progress grows over albums and artist sessions and ends complete");
        reset(w); failCheckedInventory=true; w.doForgeAlbums({base,other});
        check(reads==1&&albums==0&&failCount==2,"an unreadable album list is read once and no album is made in the run");
        auto plainOther=plain; plainOther["albumartist"]="ZZOther"; plainOther["album"]="Other album"; plainOther["trackIds"]=QVariantList{21u};
        reset(w); w.doForgeAlbums({plain,plainOther});
        check(monotonic()&&forgeSteps.first()==QPair<int,int>(1,4)&&forgeSteps.last()==QPair<int,int>(4,4),
              "ordinary progress counts each artist as it is resolved, then each album");
        // Zune HD, hardware 2026-11-14: several albums with one title by
        // different artists are kept, so another artist's album is never used.
        reset(w); deviceAlbums={{50,"Album","Someone Else",{1u,2u}}}; w.doForgeAlbums({plain});
        check(albums==1&&rewires.isEmpty()&&okCount==1&&album(forgedAlbums.value(0)).value("artist")=="Artist",
              "HD: another artist's album with the same title is left alone and a new album is made");
        reset(w); deviceAlbums={{50,"album","ARTIST",{1u,2u}}}; w.doForgeAlbums({plain});
        check(albums==0&&rewires.size()==1&&album(rewires[0]).value("id").toUInt()==50
              &&album(rewires[0]).value("tracks").toList()==QVariantList({1u,2u,11u,12u}),
              "HD: the artist's own album (any case) takes the new songs after its own");
        // Zune 30, hardware 2026-12-01: the Classic keeps them too, so the
        // name-only merge (another artist's album relabeled) is gone.
        for (const ZuneDeviceFamily classic : {ZUNE_FAMILY_KEEL, ZUNE_FAMILY_DRACO}) {
            reset(w); family=classic; deviceAlbums={{50,"Album","Someone Else",{1u}}}; w.doForgeAlbums({plain});
            check(albums==1&&rewires.isEmpty()&&okCount==1&&album(forgedAlbums.value(0)).value("artist")=="Artist",
                  "Classic: another artist's album with the same title is left alone and a new album is made");
            reset(w); family=classic; deviceAlbums={{50,"album","ARTIST",{1u,2u}}}; w.doForgeAlbums({plain});
            check(albums==0&&rewires.size()==1&&album(rewires[0]).value("id").toUInt()==50
                  &&album(rewires[0]).value("tracks").toList()==QVariantList({1u,2u,11u,12u}),
                  "Classic: the artist's own album (any case) takes the new songs after its own");
        }
        auto live=plain; live["album"]="Live"; live["trackIds"]=QVariantList{11u};
        auto liveOther=plain; liveOther["albumartist"]="ZZOther"; liveOther["album"]="Live"; liveOther["trackIds"]=QVariantList{21u};
        auto liveAgain=plain; liveAgain["albumartist"]="artist"; liveAgain["album"]="LIVE"; liveAgain["trackIds"]=QVariantList{12u};
        reset(w); family=ZUNE_FAMILY_KEEL; w.doForgeAlbums({live,liveOther,liveAgain});
        check(albums==2&&rewires.size()==1&&album(rewires[0]).value("id").toUInt()==album(forgedAlbums.value(0)).value("id").toUInt()
              &&album(rewires[0]).value("tracks").toList()==QVariantList({11u,12u})&&okCount==3,
              "Classic: an album made earlier in the run is found by artist and title first");
        reset(w); deviceAlbums={{60,"Other",  "Elsewhere",{5u}}}; w.doForgeAlbums({live,liveAgain});
        check(albums==1&&rewires.size()==1&&album(rewires[0]).value("tracks").toList()==QVariantList({11u,12u}),
              "HD: an album made earlier in the run is found by artist and title");
        // One refused album: the artist's other albums are still made.
        reset(w); serveStatus=ZUNE_HD_ART_OK; refusedAlbums={"Album"};
        auto second=base; second["album"]="Second album"; second["trackIds"]=QVariantList{13u};
        w.doForgeAlbums({base,second});
        check(albums==2&&forgedAlbums.size()==1&&album(forgedAlbums[0]).value("name")=="Second album"
              &&okCount==1&&failCount==1&&!reports[0].toMap().value("delivered").toBool(),
              "one refused album leaves the artist's other albums made; the session is reported incomplete");
        reset(w); refusedAlbums={"Album"}; autopsyCode=0x2002; w.doForgeAlbums({plain,plainOther});
        check(albums==2&&okCount==1&&failCount==1,"ordinary sync: a refused album does not stop the next");
        reset(w); refusedAlbums={"Album"}; autopsyCode=0x02ff; w.doForgeAlbums({plain,plainOther});
        check(albums==1&&okCount==0&&failCount==2,"a dead connection stops the album step at once");
        const auto cover=root+"/cover.jpg";
        { QFile f(cover); if (!f.open(QIODevice::WriteOnly)) return 2; f.write("\xFF\xD8\xFF\xE0jpeg"); }
        auto covered=base; covered["artJpegPath"]=cover;
        auto coveredSecond=second; coveredSecond["artJpegPath"]=cover;
        reset(w); serveStatus=ZUNE_HD_ART_OK; failBrand=true; w.doForgeAlbums({covered,coveredSecond});
        check(albums==2&&failCount==2&&okCount==0,"a cover the HD refused counts against its album, and the next album is still made");
    }
    // A session that never started still organizes a new artist, with its
    // catalog ID, and records it as waiting for its pictures.
    QFile::remove(HdArtworkRecords::pendingPath("fixture"));
    reset(w); readyWanted=false;serveStatus=ZUNE_HD_ART_IO_ERROR;w.doForgeAlbums({base});
    check(served==1&&ensured==1&&ordinaryArtists==0&&albums==1&&okCount==1&&linkArtists.contains(777u)
          &&!reports[0].toMap().value("delivered").toBool(),
          "clean handshake failure before ready organizes the new artist with its catalog ID");
    check(HdArtworkRecords::pendingArtists("fixture").value("artist").toMap().value("catalogGuid").toString()==QString::fromUtf8(savedGuid),
          "the artist is recorded as waiting for its pictures");
    reset(w); auto second=base;second["album"]="Second album";second["trackIds"]=QVariantList{13u};w.doForgeAlbums({base,second});
    check(served==1&&ensured==1&&ordinaryArtists==0&&albums==2&&links==5&&okCount==2,"same artist albums share one catalog session and artist handle");
    reset(w); auto mismatch=base;auto otherManifest=manifest;otherManifest["revision"]="different";mismatch["hdArtistArt"]=otherManifest;w.doForgeAlbums({base,mismatch});
    // Two buckets with one artist and title: the album made for the first
    // (in this run's album list) takes the second's songs.
    check(served==0&&ensured==0&&ordinaryArtists==1&&albums==1&&rewires.size()==1&&okCount==2&&!reports[0].toMap().value("delivered").toBool(),"conflicting same-artist snapshots disable optional art while preserving music");
    reset(w); auto broken=base;auto brokenManifest=manifest;auto asset=manifest.value("background").toMap();asset["path"]=root+"/missing.jpg";brokenManifest["background"]=asset;broken["hdArtistArt"]=brokenManifest;w.doForgeAlbums({broken});
    check(served==0&&ensured==0&&ordinaryArtists==1&&albums==1&&okCount==1&&!reports[0].toMap().value("delivered").toBool(),"missing immutable artwork is reported without touching HD API or blocking music");
    reset(w); failCheckedInventory=true;w.doForgeAlbums({base});
    check(ensured==1&&reads==1&&ordinaryArtists==0&&albums==0&&links==0&&failCount==1&&!reports[0].toMap().value("delivered").toBool(),"failed checked album inventory never creates albums or falls back after callback");
    // Hardware, 2026-10-22/23: one refused stream open skipped every later
    // artist's pictures. One failure no longer does: the next artist tries
    // again (libzune already paused and retried); two in a row skip the rest.
    reset(w); readyWanted=false; serveStatus=ZUNE_HD_ART_IO_ERROR;
    {
        auto other=base; other["albumartist"]="ZZOther"; other["album"]="Other album"; other["trackIds"]=QVariantList{21u};
        auto third=base; third["albumartist"]="ZZThird"; third["album"]="Third album"; third["trackIds"]=QVariantList{31u};
        w.doForgeAlbums({base,other,third});
    }
    check(served==2&&ensured==3&&ordinaryArtists==0&&albums==3&&okCount==3&&failCount==0&&severed==0,
          "a failed session is retried for the next artist, two in a row skip the rest, and every album is created");
    check(reports.size()==3&&reports[2].toMap().value("status")=="skipped"&&!reports[2].toMap().value("delivered").toBool()
          &&reports[2].toMap().value("message").toString().contains("Pictures are waiting"),
          "artists after two failed sessions report waiting pictures without a false delivery");
    check(HdArtworkRecords::pendingArtists("fixture").size()==3, "every artist without pictures is recorded as waiting");
    QFile::remove(HdArtworkRecords::pendingPath("fixture"));
    reset(w); serveStatus=ZUNE_HD_ART_PARTIAL;
    {
        auto other=base; other["albumartist"]="ZZOther"; other["album"]="Other album"; other["trackIds"]=QVariantList{21u};
        w.doForgeAlbums({base,other});
    }
    check(served==2&&reports.size()==2&&reports[1].toMap().value("status")!="skipped",
          "a session that reached the HD (even with nothing requested) leaves later artists their own session");
    {
        // The IDs a Zune was offered for a catalog are served again, even after
        // the saved set was rebuilt with new picture IDs.
        QImage second(480,360,QImage::Format_RGB32); second.fill(Qt::darkGreen);
        const auto secondSource=root+"/second.png"; if(!second.save(secondSource)) return 2;
        auto firstSet=HdArtistArtStore::prepare(root+"/store-a",{{"background",source},{"gallery",QVariantList{secondSource}}},{},&error);
        auto rebuilt=HdArtistArtStore::prepare(root+"/store-b",{{"background",source},{"gallery",QVariantList{secondSource}}},{},&error);
        if(firstSet.isEmpty()||rebuilt.isEmpty()) return 2;
        auto withFirst=base; withFirst["hdArtistArt"]=firstSet;
        auto withRebuilt=base; withRebuilt["hdArtistArt"]=rebuilt;
        const auto registry=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-advertised";
        QDir(registry).removeRecursively();   // earlier sessions offered this catalog too
        reset(w); existingArtist=true; w.doForgeAlbums({withFirst});
        const auto offeredThumb=servedThumb; const auto offeredGallery=servedGallery;
        check(served==1&&servedGuid==savedGuid&&offeredGallery.size()==1
              &&offeredThumb==firstSet.value("thumbnail").toMap().value("id").toString().toUtf8(),
              "first session offers the saved set under the device's catalog");
        const auto files=QDir(registry).entryInfoList({"*.json"},QDir::Files);
        check(files.size()==1&&!(files.first().permissions()&(QFileDevice::ReadGroup|QFileDevice::ReadOther)),
              "the offered picture IDs are recorded per Zune, readable only by the owner");
        reset(w); existingArtist=true; w.doForgeAlbums({withRebuilt});
        check(served==1&&servedThumb==offeredThumb&&servedGallery==offeredGallery
              &&servedThumb!=rebuilt.value("thumbnail").toMap().value("id").toString().toUtf8(),
              "a rebuilt set is served under the picture IDs this Zune was offered");
        reset(w); existingArtist=true; readyWanted=false; serveStatus=ZUNE_HD_ART_IO_ERROR;
        auto unseen=base; auto third=HdArtistArtStore::prepare(root+"/store-c",{{"background",source},{"gallery",QVariantList{secondSource}}},{},&error);
        unseen["hdArtistArt"]=third; w.doForgeAlbums({unseen});
        reset(w); existingArtist=true; w.doForgeAlbums({withRebuilt});
        check(servedThumb==offeredThumb,"a session that never reached the HD does not replace the recorded IDs");
        QDir(registry).removeRecursively();
    }
    {
        QVariantList found; QString foundError, foundToken;
        const auto connection=QObject::connect(&w,&DeviceWorker::orphanTracksFound,&app,
            [&](const QString &token,const QString &,quint64,const QVariantList &rows,const QString &e){foundToken=token;found=rows;foundError=e;});
        reset(w); w.doFindOrphanTracks("check","fixture",7);
        check(foundToken=="check"&&foundError.isEmpty()&&found.size()==2&&found.first().toMap().value("itemId").toUInt()==0x01000005u
              &&found.first().toMap().value("artist")=="Band"&&found.last().toMap().value("album")=="Second lost album",
              "the album check reports each song without an album and its own tags");
        reset(w); orphansFail=true; w.doFindOrphanTracks("check","fixture",7);
        check(found.isEmpty()&&foundError.contains("references"),"a failed album check reports its reason and no songs");
        reset(w); w.doFindOrphanTracks("check","other",7);
        check(found.isEmpty()&&!foundError.isEmpty()&&orphanCalls==0,"the album check never reads a different Zune");
        reset(w); w.doFindOrphanTracks("check","fixture",6);
        check(found.isEmpty()&&orphanCalls==0,"the album check never reads a stale connection");
        QObject::disconnect(connection);
    }
    {
        const auto receipts=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-delivery";
        reset(w);existingArtist=true;persistentIdentity=1;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({base});
        check(reports.first().toMap().value("deliveryRemembered").toBool(),"complete acknowledged delivery records exact live artist identity");
        reset(w);existingArtist=true;persistentIdentity=1;w.doForgeAlbums({base});
        check(served==0&&ensured==0&&albums==1&&links==3&&okCount==1&&reports.first().toMap().value("alreadyPresent").toBool(),
              "repeat music sync reuses confirmed artwork and still links album and tracks");
        reset(w);existingArtist=true;persistentIdentity=2;w.doForgeAlbums({base});
        check(served==1&&!reports.first().toMap().value("alreadyPresent").toBool(),"recreated artist cannot reuse an old artwork receipt");
        reset(w);existingArtist=true;persistentIdentity=1;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({base});
        auto changed=base;auto edited=manifest;edited["revision"]="edited";changed["hdArtistArt"]=edited;
        reset(w);existingArtist=true;persistentIdentity=1;w.doForgeAlbums({changed});
        check(served==1&&!reports.first().toMap().value("deliveryRemembered").toBool(),"changed art invalidates confirmation and partial delivery is not remembered");
        reset(w);existingArtist=true;persistentIdentity=1;w.doForgeAlbums({base});
        check(served==1,"partial replacement cannot leave an old success receipt reusable");
        QDir(receipts).removeRecursively();
        reset(w);existingArtist=true;persistentIdentity=1;serveStatus=ZUNE_HD_ART_OK;failLink=true;w.doForgeAlbums({base});
        check(!reports.first().toMap().value("deliveryRemembered").toBool(),"failed artist organization never records successful completion");
        reset(w);existingArtist=true;persistentIdentity=1;w.doForgeAlbums({base});
        check(served==1,"failed previous work cannot suppress a later artwork session");
        QDir(receipts).removeRecursively();
    }
    auto artOnly=base; artOnly["_hdArtworkOnly"]=true; artOnly.remove("trackIds"); artOnly.remove("album");
    reset(w); existingArtist=true;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({artOnly});
    check(served==1&&ensured==0&&inspectedCount==2&&ordinaryArtists==0&&albums==0&&links==0&&reads==0&&okCount==1,
          "artwork-only retry serves catalog without album inventory, music forge or track links");
    reset(w); existingArtist=true;w.doForgeAlbums({artOnly});
    check(served==1&&albums==0&&links==0&&ordinaryArtists==0&&okCount==0&&failCount==1,
          "partial artwork-only delivery remains a failed retryable action");
    reset(w); existingArtist=true;bindStatus=ZUNE_HD_ART_IDENTITY_CONFLICT;w.doForgeAlbums({artOnly});
    check(ensured==0&&inspectedCount==2&&albums==0&&ordinaryArtists==0&&links==0&&failCount==1&&severed==0,
          "artwork-only identity conflict never creates ordinary artist or modifies music");
    reset(w); family=ZUNE_FAMILY_DRACO;w.doForgeAlbums({artOnly});
    check(served==0&&ensured==0&&albums==0&&ordinaryArtists==0&&failCount==1,
          "Classic cannot enter an artwork-only transport or fallback music write");
    reset(w); serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({base,artOnly});
    check(served==1&&ensured==1&&albums==1&&links==3&&okCount==2,
          "mixed music and artwork row share one artist session and organize music once");
    reset(w); auto emptyArt=artOnly;emptyArt.remove("hdArtistArt");w.doForgeAlbums({emptyArt});
    check(served==0&&ordinaryArtists==0&&albums==0&&failCount==1,
          "missing artwork-only manifest cannot fall through into an empty music forge");
    reset(w); existingArtist=true;clean=false;readyWanted=false;w.doForgeAlbums({artOnly});
    check(served==1&&albums==0&&ordinaryArtists==0&&severed==1&&failCount==1,
          "uncertain artwork-only transport stops without media writes");
    reset(w);w.doForgeAlbums({artOnly});
    check(inspectedCount==1&&served==0&&ensured==0&&ordinaryArtists==0&&failCount==1,
          "artwork-only absent artist refuses before transport and cannot create an empty artist");
    reset(w);existingArtist=true;const auto originalGuid=savedGuid;savedGuid="12345678-1234-4234-8234-123456789abc";
    serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({artOnly});
    check(served==1&&servedGuid==savedGuid&&enrolledCount==0&&reindexedCount==0&&okCount==1,
          "existing nonzero device GUID routes prepared content without enrollment or local identity changes");
    savedGuid=originalGuid;
    reset(w);existingArtist=unboundArtist=true;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({artOnly});
    check(enrolledCount==1&&enrollmentJournalFound&&reindexedCount==1&&served==1&&albums==0&&okCount==1,
          "zero-GUID enrollment has durable preimage before write and checked reindex before catalog");
    check(reports.first().toMap().value("artistWriteAttempted").toBool(),
          "READY reuse preserves earlier enrollment write evidence in final result");
    {
        const auto path=reports.first().toMap().value("enrollmentJournal").toString();
        QFile journal(path);if(!journal.open(QIODevice::ReadOnly))return 2;
        auto record=QJsonDocument::fromJson(journal.readAll()).toVariant().toMap();journal.close();
        record["state"]="enrolled";
        if(!journal.open(QIODevice::WriteOnly|QIODevice::Truncate))return 2;
        journal.write(QJsonDocument::fromVariant(record).toJson());journal.close();
        reset(w);existingArtist=true;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({artOnly});
        check(enrolledCount==0&&reindexedCount==1&&served==1&&okCount==1,
              "interrupted indexing resumes only checked reindex after exact identity match without rebinding");
        record["state"]="enrolled";auto altered=record.value("snapshot").toMap();altered["persistentId"]="different";record["snapshot"]=altered;
        if(!journal.open(QIODevice::WriteOnly|QIODevice::Truncate))return 2;
        journal.write(QJsonDocument::fromVariant(record).toJson());journal.close();
        reset(w);existingArtist=true;w.doForgeAlbums({artOnly});
        check(enrolledCount==0&&reindexedCount==0&&served==0&&failCount==1,
              "stale enrollment recovery identity prevents indexing and all artwork writes");
        record["state"]="reindexed";
        if(!journal.open(QIODevice::WriteOnly|QIODevice::Truncate))return 2;
        journal.write(QJsonDocument::fromVariant(record).toJson());journal.close();
    }
    reset(w);existingArtist=unboundArtist=cancelAfterReindex=true;w.doForgeAlbums({artOnly});
    {
        QFile journal(reports.first().toMap().value("enrollmentJournal").toString());
        if(!journal.open(QIODevice::ReadOnly))return 2;
        const auto record=QJsonDocument::fromJson(journal.readAll()).toVariant().toMap();
        check(record.value("state")=="reindexed"&&record.value("reindexAccepted").toBool()&&served==0&&severed==1,
              "accepted indexing remains durably complete when cancellation arrives after device acceptance");
    }
    reset(w);existingArtist=true;serveStatus=ZUNE_HD_ART_OK;w.doForgeAlbums({artOnly});
    check(enrolledCount==0&&reindexedCount==0&&served==1&&okCount==1,
          "retry after accepted cancelled indexing does not repeat enrollment or indexing");
    reset(w);existingArtist=unboundArtist=enrollmentFails=true;w.doForgeAlbums({artOnly});
    check(enrolledCount==1&&reindexedCount==0&&served==0&&severed==1&&ordinaryArtists==0,
          "uncertain enrollment retains journal and stops before reindex catalog or fallback");
    {
        const auto directory=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-enrollment";
        if(!QDir().rename(directory,directory+".held"))return 2;
        QFile blocker(directory);if(!blocker.open(QIODevice::WriteOnly))return 2;blocker.write("not a directory");blocker.close();
        reset(w);existingArtist=unboundArtist=true;w.doForgeAlbums({artOnly});
        check(enrolledCount==0&&reindexedCount==0&&served==0&&ordinaryArtists==0&&failCount==1,
              "unwritable recovery journal prevents enrollment and catalog transport before any identity write");
        if(!QFile::remove(directory)||!QDir().rename(directory+".held",directory))return 2;
    }
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    {
        SyncEngine engine;engine.clearQueue();
        const auto id=engine.queue()->addTrack(source,"Song","Artist","Artist","Album","",1,30000,1,4096);
        SyncIdentityTestAccess::artistPending(engine,id);
        const auto row=engine.queue()->index(0);
        auto status=[&](){return engine.queue()->data(row,SyncQueueModel::StatusRole).toString();};
        check(status()=="artist-pending"&&engine.queue()->entries().first().status=="verified"
            &&engine.queue()->pendingEstimatedBytes()==0,"pending artist display preserves verified audio and zero remaining upload bytes");
        check(engine.overallProgress()<1&&engine.queue()->groupSummary().first().toMap().value("doneCount").toInt()==0,
              "full album linking progress cannot show artist completion before artwork");
        engine.queue()->removeCompleted();
        check(engine.queue()->count()==1,"pending artist remains in queue during completion sweep");
        QVariantMap report{{"runToken","queue-run"},{"delivered",false},{"message","Incomplete artwork"}};
        engine.onHdArtworkDone("fixture",8,"Artist",report);
        check(status()=="artist-pending","stale result cannot settle pending artist");
        engine.onHdArtworkDone("fixture",7,"Artist",report);
        engine.queue()->settleArtistCompletions(true);
        check(status()=="artwork-warning"&&engine.queue()->entries().first().status=="verified"
            &&engine.queue()->groupSummary().first().toMap().value("artworkWarningCount").toInt()==1,
              "partial artwork stays visibly incomplete without rearming successfully sent audio");
        engine.queue()->removeCompleted();check(engine.queue()->count()==1,"artwork warning remains available for review");
        report["alreadyPresent"]=true;report["message"]="";
        engine.onHdArtworkDone("fixture",7,"Artist",report);
        check(status()=="verified"&&engine.queue()->groupSummary().first().toMap().value("doneCount").toInt()==1,
              "confirmed existing art completes artist without another artwork transfer");
        engine.queue()->setArtistCompletion(id,"Finishing artist sync");
        engine.queue()->settleArtistCompletions(false);
        check(status()=="artwork-warning","cancelled artist completion cannot become a success checkmark");
        engine.queue()->clearArtistCompletions();engine.queue()->removeCompleted();
        check(engine.queue()->count()==0,"settled audio can still be removed normally");
        engine.clearQueue();
    }
    {
        // Persist legacy rows, including a sent row and one with an existing
        // file. Neither file validity nor status may resurrect the retired job.
        SyncEngine engine; engine.clearQueue();
        const auto id = engine.queue()->addTrack(source,"Song","Artist","Artist","Album","",1,30000,1,4096);
        SyncQueueEntry retired; retired.type="hd-artwork"; retired.entryId="retired";
        retired.filepath=source; engine.queue()->restoreEntry(retired);
        check(engine.queue()->count()==1,"queue model rejects a legacy artwork job before it becomes visible");
        SyncIdentityTestAccess::save(engine);
        QFile saved(data+"/syncqueue.json"); if(!saved.open(QIODevice::ReadOnly)) return 2;
        auto document=QJsonDocument::fromJson(saved.readAll()).toVariant().toMap(); saved.close();
        auto entries=document.value("entries").toList();
        for (const auto &status : {"pending", "sent", "failed"})
            entries.append(QVariantMap{{"entryId",QStringLiteral("legacy-%1").arg(status)},
                {"type","hd-artwork"},{"artist","Artist"},{"status",status},
                {"filepath",source},{"estimatedBytes",1024*1024}});
        document["entries"]=entries;
        if(!saved.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 2;
        saved.write(QJsonDocument::fromVariant(document).toJson()); saved.close();
        check(!id.isEmpty()&&entries.size()==4,"migration fixture includes music and three old artwork statuses");
    }
    {
        SyncEngine engine;
        check(engine.queue()->count()==1&&engine.queue()->entries().first().type=="track"
              &&engine.queue()->pendingEstimatedBytes()==4096,
              "restore drops all legacy artwork rows while preserving music and its capacity");
        SyncIdentityTestAccess::active(engine);
        QVariantMap result{{"runToken","queue-run"},{"delivered",true}};
        engine.onHdArtworkDone("other-device",7,"Artist",result);
        engine.onHdArtworkDone("fixture",8,"Artist",result);
        auto stale=result;stale["runToken"]="old-run";engine.onHdArtworkDone("fixture",7,"Artist",stale);
        check(SyncIdentityTestAccess::results(engine).isEmpty(),
              "stale device generation and run cannot enter current music artwork results");
        engine.onHdArtworkProgress("other-device",7,"queue-run","Artist",0,8,"waiting");
        engine.onHdArtworkProgress("fixture",8,"queue-run","Artist",0,8,"waiting");
        engine.onHdArtworkProgress("fixture",7,"old-run","Artist",0,8,"waiting");
        check(engine.artworkProgress().isEmpty(), "stale progress cannot populate the sync island");
        engine.onHdArtworkProgress("fixture",7,"queue-run","Artist",0,8,"waiting");
        check(engine.artworkProgress().value("stage")=="waiting"
              &&engine.artworkProgress().value("total")==8&&engine.currentName()=="Artist",
              "live island shows artist and waiting stage before the first image");
        engine.onHdArtworkProgress("fixture",7,"queue-run","Artist",8,8,"finishing");
        check(engine.artworkProgress().value("stage")=="finishing"&&engine.isSyncing(),
              "full image count does not finish the music sync or hide session closure");
        result["delivered"]=false;result["message"]="Partial catalog received";
        engine.onHdArtworkDone("fixture",7,"Artist",result);
        check(engine.artworkProgress().isEmpty(), "partial result clears live artwork status");
        check(SyncIdentityTestAccess::results(engine).size()==1
              &&SyncIdentityTestAccess::warnings(engine).first().contains("Partial catalog received")
              &&engine.queue()->count()==1&&engine.queue()->entries().first().status=="pending",
              "partial artwork reports a sync warning without inventing or failing a music queue row");
        result["delivered"]=true;result["message"]="";
        engine.onHdArtworkDone("fixture",7,"Artist",result);
        check(SyncIdentityTestAccess::results(engine).size()==2&&engine.queue()->count()==1
              &&engine.queue()->entries().first().status=="pending",
              "complete artwork records delivery without independently settling the music row");
    }
    {
        SyncEngine engine; SyncIdentityTestAccess::active(engine);
        engine.onHdArtworkProgress("fixture",7,"queue-run","Artist",2,8,"receiving");
        engine.cancelSync();
        engine.onHdArtworkProgress("fixture",7,"queue-run","Artist",3,8,"receiving");
        check(engine.artworkProgress().value("stage")=="cancelling",
              "late progress after cancellation cannot replace cancelling state");
        engine.onForgeBatchDone("queue-run",0,1);
        check(!engine.isSyncing()&&engine.artworkProgress().isEmpty(),
              "cancelled batch completion clears status and stops sync");
    }
    {
        LibraryDb db; if(!db.open() || !db.setCollectionCustomization("artist", ArtistImageService::cacheKey("Artist"),
            {{"_hdArtistArt",manifest}}, {})) return 2;
        LibraryService library;
        auto device=DeviceSpokenTestAccess::create();
        SyncEngine engine; engine.clearQueue(); engine.attachLibrary(&library);
        const QVariantMap track{{"filepath",source},{"title","Song"},{"artist","Artist"},{"albumartist","Artist"},
            {"album","Album"},{"trackNumber",1},{"durationMs",30000},{"libraryId",1},{"filesize",4096}};
        auto disconnected=engine.addTracks({track});
        check(disconnected.value("added").toInt()==0&&engine.queue()->count()==0,
              "disconnected music admission cannot prepare separate artwork work");
        SyncIdentityTestAccess::device(engine,device.get());
        int prepared=0, addedSignal=0;
        QObject::connect(&library,&LibraryService::hdArtistArtworkReady,&engine,
            [&](const QString &artist,const QVariantMap &art,const QString &status){
                if(artist=="Artist"&&art==manifest&&status=="ready") ++prepared;
            });
        QObject::connect(&engine,&SyncEngine::queueItemsAdded,&engine,[&](int count){addedSignal+=count;});
        auto admission=engine.addTracks({track});
        check(admission.value("added").toInt()==1&&!admission.contains("artworkAdded")
              &&engine.queue()->count()==1&&engine.queue()->entries().first().type=="track"&&addedSignal==1,
              "HD music admission contains only its track with no artwork row count or action");
        check(prepared==1,"HD admission prepares the saved artist pictures alongside music");
        admission=engine.addTracks({track});
        check(admission.value("duplicates").toInt()==1&&prepared==1&&engine.queue()->count()==1&&addedSignal==1,
              "duplicate music admission cannot enqueue or prepare an independent artwork retry");
        TrackRow existing; existing.itemId=900; existing.title="Song"; existing.artist="Artist";
        existing.album="Album"; existing.trackNumber=1; existing.trackNumberReliable=true;
        existing.durationMs=30000; device->tracks()->setRows({existing});
        admission=engine.addTracks({track});
        check(admission.value("onDevice").toInt()==1&&prepared==1&&engine.queue()->count()==1&&addedSignal==1,
              "already-on-Zune music does not bypass dedup to create an artwork-only action");
        device->tracks()->setRows({});
        QVariantList forged;
        QObject::connect(&engine,&SyncEngine::workerForgeAlbums,&engine,[&](const QVariantList &buckets){forged=buckets;});
        SyncIdentityTestAccess::forge(engine,base,manifest);
        check(forged.size()==1&&forged.first().toMap().value("hdArtistArt").toMap()==manifest
              &&!forged.first().toMap().value("_hdArtworkOnly").toBool()
              &&forged.first().toMap().value("trackIds")==base.value("trackIds"),
              "normal music organization carries the immutable HD manifest with its existing track IDs");
        DeviceSpokenTestAccess::family(*device,0x00);
        engine.queue()->clearQueue(); prepared=0;
        admission=engine.addTracks({track});
        check(admission.value("added").toInt()==1&&prepared==0&&engine.queue()->count()==1,
              "Classic music admission creates no HD preparation or additional queue rows");
        auto classic=base; classic.remove("hdArtistArt");
        SyncIdentityTestAccess::forge(engine,classic,manifest);
        check(forged.size()==1&&!forged.first().toMap().contains("hdArtistArt"),
              "ordinary Classic forge never receives an HD manifest");
        SyncIdentityTestAccess::preparationFailure(engine,"Artist pictures were not ready in time; music sync continued.");
        SyncIdentityTestAccess::forge(engine,classic,{});
        check(SyncIdentityTestAccess::warnings(engine).last().contains("not ready in time")&&forged.size()==1
              &&engine.queue()->count()==1&&engine.queue()->entries().first().status=="pending",
              "preparation timeout is a warning and ordinary music organization continues without an artwork row");
        SyncIdentityTestAccess::device(engine,nullptr);
    }
    {
        LibraryService library;
        SyncEngine engine; engine.clearQueue(); engine.attachLibrary(&library);
        SyncIdentityTestAccess::waiting(engine);
        emit library.hdArtistArtworkReady("ARTIST", manifest, "ready");
        check(!SyncIdentityTestAccess::pending(engine)&&SyncIdentityTestAccess::pinned(engine)==manifest,
              "in-flight discovery pins prepared snapshot before USB with case-insensitive artist correlation");
        engine.cancelSync();
        auto late=manifest;late["revision"]="late";
        emit library.hdArtistArtworkReady("Artist",late,"ready");
        check(!engine.isSyncing()&&SyncIdentityTestAccess::pinned(engine)==manifest,
              "cancel during artwork preparation finishes promptly and late discovery cannot change run snapshot");
        const auto failedId=engine.queue()->addTrack(source,"Song","Artist","Artist","Album","",1,30000,1,4096);
        engine.queue()->setStatus(failedId,"failed","Device transport outcome requires review");
        emit library.hdArtistArtworkReady("Artist",manifest,"ready");
        check(engine.queue()->entries().first().status=="failed"&&engine.queue()->entries().first().statusNote=="Device transport outcome requires review",
              "late discovery never erases failed USB outcome or recovery reason");
    }
    {
        // Songs a stopped sync left without an album join this sync's albums,
        // older songs first; the album step waits for the check.
        // Hardware, 2026-10-23: on an HD a song without an album object
        // reports "Unknown Album"/"Unknown Artist"; only Zuuned's own record
        // of what it sent can rebuild it.
        AlbumRepairJournal::replace("fixture",{});
        AlbumRepairJournal::record("fixture",{{"itemId",5u},{"title","Five"},{"albumartist","Artist"},{"artist","Artist"},{"album","Album"},{"genre","Rock"},{"trackNumber",2}});
        AlbumRepairJournal::record("fixture",{{"itemId",3u},{"title","Three"},{"albumartist","Artist"},{"artist","Artist"},{"album","Album"},{"genre","Rock"},{"trackNumber",1}});
        AlbumRepairJournal::record("fixture",{{"itemId",7u},{"title","Seven"},{"albumartist","Other"},{"artist","Other"},{"album","Record"},{"genre","Jazz"},{"trackNumber",4}});
        AlbumRepairJournal::record("fixture",{{"itemId",8u},{"title","Eight"},{"albumartist","Other"},{"artist","Other"},{"album","Record"}});
        const auto journalFile=AlbumRepairJournal::path("fixture");
        check(QFileInfo(journalFile).isFile()&&!(QFileInfo(journalFile).permissions()&(QFileDevice::ReadGroup|QFileDevice::ReadOther)),
              "the album repair record is owner-only");
        SyncEngine engine; QVariantList forged;
        QObject::connect(&engine,&SyncEngine::workerForgeAlbums,&engine,[&](const QVariantList &b){forged=b;});
        QVariantMap sent{{"albumartist","Artist"},{"artist","Artist"},{"album","Album"},{"trackIds",QVariantList{20u}}};
        SyncIdentityTestAccess::repairPending(engine,sent);
        check(forged.isEmpty()&&engine.isSyncing(),"the album step waits for the start-of-sync album check");
        const QVariantList orphans{
            QVariantMap{{"itemId",5u},{"title","Five"},{"artist","Unknown Artist"},{"album","Unknown Album"},{"genre","Unknown Genre"},{"trackNumber",0}},
            QVariantMap{{"itemId",9u},{"title","Nine"},{"artist","Unknown Artist"},{"album","Unknown Album"}},
            QVariantMap{{"itemId",7u},{"title","Reused ID"},{"artist","Unknown Artist"},{"album","Unknown Album"}},
            QVariantMap{{"itemId",3u},{"title","Three"},{"artist","Unknown Artist"},{"album","Unknown Album"},{"genre","rock"},{"trackNumber",1}}};
        engine.onOrphanTracksFound("old-run","fixture",7,orphans,{});
        engine.onOrphanTracksFound("queue-run","fixture",8,orphans,{});
        check(forged.isEmpty(),"a stale album check cannot release the album step");
        engine.onOrphanTracksFound("queue-run","fixture",7,orphans,{});
        QHash<QString,QVariantMap> byKey;
        for(const auto &b:forged) byKey.insert(b.toMap().value("albumartist").toString()+"/"+b.toMap().value("album").toString(),b.toMap());
        check(forged.size()==1&&byKey.value("Artist/Album").value("trackIds").toList()==QVariantList({3u,5u,20u}),
              "recorded songs rejoin their album in upload order; unrecorded or reused IDs are left alone");
        const auto tags=byKey.value("Artist/Album").value("trackTags").toList();
        check(tags.size()==1&&tags.first().toMap().value("itemId").toUInt()==5u&&tags.first().toMap().value("genre")=="Rock"
              &&tags.first().toMap().value("trackNumber").toInt()==2,
              "only tags the HD reset are restored; a lower-case genre already matches");
        const auto kept=AlbumRepairJournal::load("fixture");
        check(kept.size()==2&&kept.contains(3u)&&kept.contains(5u),
              "the record keeps songs still waiting for an album and drops the rest");
        engine.cancelSync(); engine.onForgeBatchDone("queue-run",0,0);
        AlbumRepairJournal::replace("fixture",{});
    }
    {
        SyncEngine engine; QVariantList forged;
        QObject::connect(&engine,&SyncEngine::workerForgeAlbums,&engine,[&](const QVariantList &b){forged=b;});
        SyncIdentityTestAccess::repairPending(engine,{{"albumartist","Artist"},{"artist","Artist"},{"album","Album"},{"trackIds",QVariantList{20u}}});
        engine.cancelSync();
        check(!engine.isSyncing()&&forged.isEmpty(),"cancel while the album check is out ends the sync");
    }
    {
        auto device=DeviceSpokenTestAccess::create();
        DeviceWorker::BreachData data; data.ok=true; data.family=0x06; data.serial="fixture";
        for(quint32 id:{1u,2u,3u}){TrackRow row;row.itemId=id;row.title="Song";data.tracks.append(row);}
        data.trackToAlbumArt.insert(1u,100u); data.trackToAlbumArt.insert(2u,100u);
        data.albumRepairSongs={QVariantMap{{"itemId",3u},{"title","Song"}},QVariantMap{{"itemId",4u},{"title","Unrecorded"}}};
        AlbumRepairJournal::record("fixture",{{"itemId",3u},{"title","Song"},{"albumartist","Artist"},{"album","Album"}});
        DeviceSpokenTestAccess::breach(*device,data);
        check(device->albumRepairHint()==1,"connect offers only songs without a real album that Zuuned recorded sending");
        AlbumRepairJournal::replace("fixture",{});
        DeviceSpokenTestAccess::breach(*device,data);
        check(device->albumRepairHint()==0,"songs Zuuned has no record of are not offered for repair");
        DeviceSpokenTestAccess::workerSevered(*device);
        check(!device->connected()&&device->albumRepairHint()==0&&device->status().contains("reconnect"),
              "a connection the worker closed itself no longer shows as connected");
    }
    {
        // Pictures for an artist already on the HD (October 27): the user
        // confirmed a repair; the sync runs it at the album step.
        const auto clean = [&] {
            for (const auto &dir : {"/hd-art-repair", "/hd-art-delivery", "/hd-art-advertised"})
                QDir(data + dir).removeRecursively();
            QFile::remove(HdArtworkRecords::pendingPath("fixture"));
        };
        const QString repairGuid = "aaaaaaaa-1111-4222-8333-444444444444";
        const auto approve = [&](const QString &artist, const QString &guid, quint32 old, const QString &when = "2026-10-27T10:00:00.000Z") {
            return HdArtistRepairRecords::save({{"serial","fixture"},{"artist",artist},{"catalogGuid",guid},
                {"plan",QString::fromLatin1(fakePlan(artist,guid,old).toBase64())},{"albums",1},{"songs",2},
                {"oldHandle",old},{"state","approved"},{"everWrote",false},{"sessions",0},{"approvedAt",when}});
        };
        const auto record = [&](const QString &artist) {
            for (const auto &r : HdArtistRepairRecords::load("fixture")) if (r.value("artist").toString() == artist) return r;
            return QVariantMap{};
        };
        QVariantList repaired;
        const auto connection = QObject::connect(&w, &DeviceWorker::hdArtistRepaired, &app,
            [&](const QString &, quint64, const QString &artist, const QVariantMap &r) { auto row = r; row["artist"] = artist; repaired.append(row); });
        const auto withRepairs = [&](QVariantMap bucket, const QStringList &artists) {
            QVariantList list;
            for (const auto &a : artists) list.append(QVariantMap{{"artist", a}, {"manifest", manifest}});
            bucket["_hdRepairs"] = list;
            return bucket;
        };
        const QVariantMap marker{{"_hdRepairOnly",true},{"_forgeRunToken","run"},{"_deviceSerial","fixture"},{"_deviceGeneration",7ull}};

        clean(); reset(w); repaired.clear(); serveStatus=ZUNE_HD_ART_OK;
        hdArtists = {{"Artist", 777, {}}};
        check(approve("Artist", repairGuid, 777), "fixture: a confirmed repair is saved durably");
        w.doForgeAlbums({withRepairs(base, {"Artist"})});
        check(runCalls==1&&lastRunCount==1&&reindexedCount==1, "the confirmed repair runs once, then the Zune re-indexes");
        check(albums==1&&ordinaryArtists==0&&ensured==0&&linkArtists==QList<quint32>{901,901,901},
              "the artist's new album and songs link to its new entry, never the old one");
        check(served==1&&servedGuid==repairGuid.toUtf8(), "a session of its own serves the pictures under the new catalog ID");
        check(record("Artist").isEmpty()&&!HdArtworkRecords::pendingArtists("fixture").contains("artist")
              &&QFileInfo::exists(HdArtworkRecords::deliveryPath("fixture","Artist")),
              "every picture taken: the repair is done, nothing waits, and the delivery is remembered");
        check(okCount==1&&failCount==0&&reports.size()==1&&reports[0].toMap().value("delivered").toBool()
              &&reports[0].toMap().value("status")=="repaired-delivered", "one report: the artist got its pictures");
        check(repaired.size()==1&&repaired[0].toMap().value("status")=="repaired", "the sync hears the repair ran");

        clean(); reset(w); repaired.clear();
        hdArtists = {{"Artist", 777, {}}};
        approve("Artist", repairGuid, 777);
        w.doForgeAlbums({withRepairs(marker, {"Artist"})});
        check(runCalls==1&&served==1&&albums==0&&okCount==0&&failCount==0,
              "a sync with nothing else to do runs the repair and its picture session alone");
        auto waiting = record("Artist");
        check(waiting.value("state")=="repaired"&&waiting.value("sessions").toInt()==1
              &&HdArtworkRecords::pendingArtists("fixture").contains("artist"),
              "pictures not all taken: the artist stays repaired and waiting, one session tried");
        check(reports.size()==1&&!reports[0].toMap().value("delivered").toBool()&&reports[0].toMap().value("status")=="repaired-waiting",
              "the report says the pictures are still on the way");
        reset(w); hdArtists = {{"Artist", 777, {}}, {"Artist", 901, repairGuid.toUtf8()}};
        w.doForgeAlbums({withRepairs(base, {"Artist"})});
        check(runCalls==0&&served==1&&albums==1&&linkArtists.first()==901u&&record("Artist").value("sessions").toInt()==2,
              "the next sync does not run it again, links to the new entry and tries one more session");
        reset(w); hdArtists = {{"Artist", 777, {}}, {"Artist", 901, repairGuid.toUtf8()}};
        w.doForgeAlbums({withRepairs(marker, {"Artist"})});
        check(served==0&&record("Artist").value("state")=="repaired"&&reports.isEmpty(),
              "after two sessions it only waits to be asked in other sessions, without a report every sync");
        {
            QImage other(480,480,QImage::Format_RGB32); other.fill(Qt::darkCyan);
            const auto otherSource=root+"/other-repair.png"; other.save(otherSource);
            QString otherError;
            const auto otherManifest=HdArtistArtStore::prepare(root+"/store-repair",{{"background",otherSource}},{},&otherError);
            reset(w); hdArtists = {{"Artist", 777, {}}, {"Artist", 901, repairGuid.toUtf8()}};
            auto zz=withRepairs(base, {"Artist"}); zz["albumartist"]="ZZOther"; zz["album"]="Other album"; zz["hdArtistArt"]=otherManifest;
            zz["_hdOtherCatalogs"]=QVariantList{QVariantMap{{"artist","Known"},{"manifest",otherManifest}}};
            w.doForgeAlbums({zz});
            check(served==1&&!otherGuids.isEmpty()&&otherGuids.first()==repairGuid.toUtf8(),
                  "another artist's session answers the repaired artist first");
        }

        clean(); reset(w); runMode=RunRefused;
        hdArtists = {{"Artist", 777, {}}};
        approve("Artist", repairGuid, 777);
        w.doForgeAlbums({base});
        check(record("Artist").value("state")=="refused"&&!record("Artist").value("everWrote").toBool()&&reindexedCount==0,
              "a refused repair writes nothing and is recorded for review");
        check(albums==1&&ensured==1&&linkArtists.first()==777u, "the untouched artist's album is made the ordinary way");

        clean(); reset(w); runMode=RunUncertain; repaired.clear();
        hdArtists = {{"Artist", 777, {}}};
        approve("Artist", repairGuid, 777);
        auto other=plain; other["albumartist"]="ZZOther"; other["album"]="Other album";
        w.doForgeAlbums({base, other});
        check(severed==1&&albums==0&&served==0&&failCount==2&&record("Artist").value("state")=="running",
              "an unconfirmed repair write stops the album step and keeps the run to finish after a reconnect");
        check(!repaired.isEmpty()&&repaired.last().toMap().value("reconnectRequired").toBool(),
              "the sync is told to stop and ask for a reconnect");

        clean(); reset(w); runMode=RunExplicit;
        hdArtists = {{"Artist", 777, {}}};
        approve("Artist", repairGuid, 777);
        w.doForgeAlbums({base, other});
        check(severed==0&&albums==1&&failCount==1&&okCount==1&&record("Artist").value("state")=="running"
              &&record("Artist").value("everWrote").toBool(),
              "a refused write leaves that artist's albums waiting; other artists' albums are made");

        clean(); reset(w);
        QDir().mkpath(HdArtistRepairRecords::directory("fixture"));
        { QFile bad(HdArtistRepairRecords::directory("fixture") + "/bad.json"); bad.open(QIODevice::WriteOnly); bad.write("{not json"); }
        repaired.clear();
        w.doForgeAlbums({base, other});
        check(albums==0&&failCount==2&&runCalls==0&&!repaired.isEmpty()&&repaired.first().toMap().value("status")=="notice",
              "unreadable repair records: no album is linked anywhere, and the sync says why");

        clean(); reset(w);
        for (int i = 0; i < 30; ++i) {
            const auto name = QStringLiteral("Artist %1").arg(i, 2, 10, QLatin1Char('0'));
            hdArtists.append({name.toUtf8(), quint32(1000 + i), {}});
            approve(name, QUuid::createUuid().toString(QUuid::WithoutBraces), quint32(1000 + i),
                    QStringLiteral("2026-10-27T10:00:%1.000Z").arg(i, 2, 10, QLatin1Char('0')));
        }
        w.doForgeAlbums({marker});
        int approvedLeft = 0;
        for (const auto &r : HdArtistRepairRecords::load("fixture")) approvedLeft += r.value("state")=="approved";
        check(runCalls==1&&lastRunCount==24&&approvedLeft==6, "one sync repairs at most 24 artists; the rest wait");

        clean(); reset(w);
        hdArtists = {{"Artist", 777, {}}};
        approve("Artist", repairGuid, 777);
        { auto r = record("Artist"); r["state"]="repaired"; r["newHandle"]=901; r["everWrote"]=true; HdArtistRepairRecords::save(r); }
        w.doForgeAlbums({base});
        check(record("Artist").value("state")=="refused"&&albums==0&&failCount==1,
              "a repaired artist whose new entry is gone while the old one is there is held for review");
        reset(w); hdArtists.clear();
        { auto r = record("Artist"); r["state"]="repaired"; HdArtistRepairRecords::save(r); }
        w.doForgeAlbums({base});
        check(record("Artist").isEmpty()&&albums==1, "an artist removed from the Zune ends its repair record");

        // The read-only jobs behind the review.
        clean(); reset(w);
        QVariantList listed, planned; QString listError, planError;
        const auto c1 = QObject::connect(&w, &DeviceWorker::hdArtistsListed, &app,
            [&](const QString &, quint64, const QVariantList &rows, const QString &e) { listed = rows; listError = e; });
        const auto c2 = QObject::connect(&w, &DeviceWorker::hdArtistRepairsPlanned, &app,
            [&](const QString &, const QString &, quint64, const QVariantList &rows, const QString &e) { planned = rows; planError = e; });
        hdArtists = {{"Artist", 777, {}}, {"Other", 778, repairGuid.toUtf8()}};
        w.doListHdArtists("fixture", 7);
        check(listError.isEmpty()&&listed.size()==2&&listed[0].toMap().value("catalogGuid").toString().isEmpty()
              &&listed[1].toMap().value("catalogGuid")==repairGuid, "the artist list carries each entry's catalog ID");
        w.doListHdArtists("other", 7);
        check(!listError.isEmpty()&&listed.isEmpty()&&listCalls==1, "the list never reads a different Zune");
        w.doPlanHdArtistRepairs("t", "fixture", 7, {QVariantMap{{"artist","Artist"},{"catalogGuid",repairGuid}},
                                                     QVariantMap{{"artist","Nobody"},{"catalogGuid",repairGuid}}});
        check(planCalls==1&&planned.size()==2&&planned[0].toMap().value("status").toInt()==0
              &&planned[0].toMap().value("plan").toByteArray().startsWith("PLAN")&&planned[1].toMap().value("status").toInt()!=0
              &&planned[1].toMap().value("message").toString().contains("No artist")&&served==0&&albums==0,
              "the review plans every artist in one call, reports refusals and writes nothing");
        w.doPlanHdArtistRepairs("t", "fixture", 6, {QVariantMap{{"artist","Artist"},{"catalogGuid",repairGuid}}});
        check(planCalls==1&&planned.isEmpty()&&!planError.isEmpty(), "a stale connection plans nothing");

        // First album covers read from the Zune for artists the library has
        // nothing for (user decision, October 27): read-only, owner-only files.
        QVariantList covers; QString coverError;
        const auto c3 = QObject::connect(&w, &DeviceWorker::hdAlbumCoversRead, &app,
            [&](const QString &, quint64, const QVariantList &rows, const QString &e) { covers = rows; coverError = e; });
        auto jpegOf = [](Qt::GlobalColor color) {
            QImage image(64, 64, QImage::Format_RGB32); image.fill(color);
            QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); image.save(&buffer, "JPEG"); return bytes;
        };
        const QByteArray later = jpegOf(Qt::darkGreen), undated = jpegOf(Qt::darkBlue), theirs = jpegOf(Qt::darkRed);
        hdAlbums = {{" solo ARTIST ", "B Later", 2012, 0x06000011}, {"Solo Artist", "A Early", 2005, 0x06000012},
                    {"Solo Artist", "C Undated", 0, 0x06000013}, {"Bare Artist", "Bare Album", 2001, 0x06000014},
                    {"Junk Artist", "Junk Album", 1999, 0x06000015}, {"Someone Else", "Theirs", 1990, 0x06000016}};
        hdCovers = {{0x06000011, later}, {0x06000013, undated}, {0x06000015, QByteArray("not a picture")},
                    {0x06000016, theirs}};
        w.doReadHdAlbumCovers("fixture", 7, {"Solo Artist", "Bare Artist", "Junk Artist"});
        const auto solo = covers.value(0).toMap();
        QFile soloFile(solo.value("path").toString());
        const bool soloRead = soloFile.open(QIODevice::ReadOnly) && soloFile.readAll() == later;
        check(coverError.isEmpty()&&covers.size()==1&&solo.value("artist")=="Solo Artist"&&solo.value("album")=="B Later"
              &&solo.value("revision")=="sha256:"+QString::fromLatin1(QCryptographicHash::hash(later, QCryptographicHash::Sha256).toHex())
              &&soloRead&&scanCalls==1,
              "an artist's first album with a cover is used: earliest year first, an album without a cover skipped");
        check(soloFile.permissions()==(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ReadUser|QFileDevice::WriteUser),
              "the cover is saved owner-only");
        check(served==0&&albums==0&&links==0, "reading covers writes nothing to the Zune");
        QDir coverDir(QFileInfo(solo.value("path").toString()).absolutePath());
        check(coverDir.entryList({".read-*"}, QDir::Files | QDir::Hidden).isEmpty(), "no temporary read is left behind");
        const auto stamp = QFileInfo(solo.value("path").toString()).lastModified();
        QThread::msleep(20);
        w.doReadHdAlbumCovers("fixture", 7, {"Solo Artist"});
        check(covers.size()==1&&covers[0].toMap().value("revision")==solo.value("revision")
              &&QFileInfo(solo.value("path").toString()).lastModified()==stamp, "the same cover keeps its file");
        hdCovers.insert(0x06000012, undated);
        w.doReadHdAlbumCovers("fixture", 7, {"Solo Artist"});
        QFile changed(covers.value(0).toMap().value("path").toString());
        check(covers.size()==1&&covers[0].toMap().value("album")=="A Early"&&changed.open(QIODevice::ReadOnly)&&changed.readAll()==undated,
              "a cover on an earlier album replaces the file");
        const int scans = scanCalls;
        w.doReadHdAlbumCovers("other", 7, {"Solo Artist"});
        check(covers.isEmpty()&&!coverError.isEmpty()&&scanCalls==scans, "covers are never read from a different Zune");
        hdAlbums.clear(); hdCovers.clear();
        QObject::disconnect(c3);
        QObject::disconnect(c1); QObject::disconnect(c2);
        QObject::disconnect(connection);
        clean();
    }
    {
        // The hint and the review on the sync engine. Only manual sets: no
        // network lookup for the other artists listed.
        QSettings().setValue("hdArtistArtAutomatic", false);
        QDir(data + "/hd-art-repair").removeRecursively();
        QDir(data + "/hd-art-delivery").removeRecursively();
        LibraryDb db; if(!db.open() || !db.setCollectionCustomization("artist", ArtistImageService::cacheKey("Artist"),
            {{"_hdArtistArt",manifest}}, {})) return 2;
        LibraryService library;
        auto device=DeviceSpokenTestAccess::create();
        SyncEngine engine; engine.clearQueue(); engine.attachLibrary(&library);
        SyncIdentityTestAccess::device(engine, device.get());
        QVariantList requests; QString token;
        QObject::connect(&engine,&SyncEngine::workerPlanHdArtistRepairs,&engine,
            [&](const QString &t,const QString &,quint64,const QVariantList &r){token=t;requests=r;});
        const auto spokenGen = device->spokenGeneration();
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",""}},
                                                QVariantMap{{"name","Unknown Artist"},{"handle",779u},{"catalogGuid",""}}});
        const auto found = SyncIdentityTestAccess::candidates(engine);
        check(engine.hdRepairCandidates()==1&&found.first().value("reason")=="none"
              &&found.first().value("catalogGuid")==manifest.value("catalogGuid").toString().toLower(),
              "an artist on the HD without pictures, which Zuuned has, is offered with its own catalog ID");
        check(engine.hdRepairMissing()==1&&engine.hdRepairOutdated()==0, "the hint counts it as missing pictures");
        // A catalog ID and no receipt here (synced before receipts, or by
        // another computer): reviewable, never counted as missing.
        const auto ownGuid = manifest.value("catalogGuid").toString().toLower();
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",ownGuid}}});
        check(engine.hdRepairCandidates()==1&&SyncIdentityTestAccess::candidates(engine).first().value("reason")=="unconfirmed"
              &&engine.hdRepairMissing()==0&&engine.hdRepairOutdated()==0,
              "an artist that may have its pictures is listed for the review but not counted by the hint");
        // Waiting for pictures with the catalog ID it carries: the next sync
        // gives it a session even with nothing queued.
        HdArtworkRecords::setPending("fixture", "Artist", ownGuid);
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",ownGuid}}});
        check(engine.hdPicturesWaiting()==1&&engine.hdRepairCandidates()==0,
              "an artist waiting with its catalog ID is counted for the next sync, not offered for repair");
        {
            QVariantList forged;
            const auto c = QObject::connect(&engine,&SyncEngine::workerForgeAlbums,&engine,[&](const QVariantList &b){forged=b;});
            SyncIdentityTestAccess::forgeOnlyRepairs(engine);
            QObject::disconnect(c);
            bool carried = false;
            for (const auto &value : forged.value(0).toMap().value("_hdOtherCatalogs").toList())
                carried |= value.toMap().value("artist")=="Artist" && value.toMap().value("manifest").toMap()==manifest;
            check(forged.size()==1&&forged[0].toMap().value("_hdRepairOnly").toBool()
                  &&forged[0].toMap().value("_hdRepairs").toList().isEmpty()&&carried,
                  "a sync with nothing queued sends one marker carrying the waiting artist's pictures");
            engine.cancelSync(); engine.onForgeBatchDone("queue-run",0,0);
        }
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",""}}});
        check(engine.hdPicturesWaiting()==0, "an entry without that catalog ID is not counted as waiting");
        HdArtworkRecords::notePendingSession("fixture", "Artist"); HdArtworkRecords::notePendingSession("fixture", "Artist");
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",ownGuid}}});
        check(engine.hdPicturesWaiting()==0,
              "an artist the HD asked nothing of in two sessions of its own is no longer counted");
        HdArtworkRecords::clearPending("fixture", "Artist");
        {
            QDir().mkpath(QFileInfo(HdArtworkRecords::deliveryPath("fixture", "Artist")).absolutePath());
            QFile receipt(HdArtworkRecords::deliveryPath("fixture", "Artist"));
            receipt.open(QIODevice::WriteOnly);
            receipt.write(QJsonDocument::fromVariant(QVariantMap{{"version",1},{"revision","an older revision"}}).toJson());
        }
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",ownGuid}}});
        check(engine.hdRepairCandidates()==1&&SyncIdentityTestAccess::candidates(engine).first().value("reason")=="changed"
              &&engine.hdRepairMissing()==0&&engine.hdRepairOutdated()==1,
              "pictures changed since the HD took them count as older pictures");
        QFile::remove(HdArtworkRecords::deliveryPath("fixture", "Artist"));
        SyncIdentityTestAccess::listed(engine, {QVariantMap{{"name","Artist"},{"handle",777u},{"catalogGuid",""}},
            QVariantMap{{"name","Other"},{"handle",778u},{"catalogGuid",manifest.value("catalogGuid").toString().toLower()}}});
        check(engine.hdRepairCandidates()==1&&SyncIdentityTestAccess::candidates(engine).first().value("catalogGuid")
              !=manifest.value("catalogGuid").toString().toLower(), "a catalog ID another entry carries is never reused");
        engine.reviewHdArtistRepairs();
        check(engine.hdRepairReviewState()=="reading"&&requests.size()==1&&requests[0].toMap().value("artist")=="Artist",
              "the review asks the worker to plan the candidates");
        const auto planGuid = requests[0].toMap().value("catalogGuid").toString();
        engine.onHdArtistRepairsPlanned("stale", "fixture", spokenGen, {}, {});
        check(engine.hdRepairReviewState()=="reading", "a stale plan answer is ignored");
        engine.onHdArtistRepairsPlanned(token, "fixture", spokenGen, {QVariantMap{{"artist","Artist"},{"catalogGuid",planGuid},
            {"status",0},{"plan",fakePlan("Artist",planGuid,777)},{"albums",1},{"songs",2},{"oldHandle",777u}}}, {});
        check(engine.hdRepairReviewState()=="ready"&&engine.hdRepairReview().size()==1
              &&engine.hdRepairReview()[0].toMap().value("selected").toBool()&&!engine.hdRepairReview()[0].toMap().contains("plan"),
              "the review lists the artist ticked, with counts, and keeps the plan out of the page");
        const auto result = engine.confirmHdArtistRepairs({"Artist"});
        const auto saved = HdArtistRepairRecords::load("fixture");
        check(result.value("saved").toInt()==1&&saved.size()==1&&saved[0].value("state")=="approved"
              &&HdArtistRepairRecords::plan(saved[0])==fakePlan("Artist",planGuid,777)
              &&engine.hdRepairWaiting()==1&&engine.hdRepairCandidates()==0&&engine.hdRepairReviewState().isEmpty(),
              "confirming saves the exact plan; the artist waits for the sync and is no longer offered");
        QVariantList forged;
        QObject::connect(&engine,&SyncEngine::workerForgeAlbums,&engine,[&](const QVariantList &b){forged=b;});
        SyncIdentityTestAccess::forgeOnlyRepairs(engine);
        check(forged.size()==1&&forged[0].toMap().value("_hdRepairOnly").toBool()
              &&forged[0].toMap().value("_hdRepairs").toList().size()==1
              &&forged[0].toMap().value("_hdRepairs").toList()[0].toMap().value("manifest").toMap()==manifest,
              "a sync with no album sends one marker carrying the repair and its pictures");
        engine.onHdArtistRepaired("fixture", 7, "Artist", {{"runToken","queue-run"},{"status","unfinished"},
            {"reconnectRequired",true},{"message","Moving object 5 was not confirmed"}});
        check(engine.lastError().contains("Reconnect the Zune"), "a repair that lost the Zune's answer stops the sync and asks for a reconnect");
        engine.cancelSync(); engine.onForgeBatchDone("queue-run",0,0);
        SyncIdentityTestAccess::device(engine,nullptr);
        QDir(data + "/hd-art-repair").removeRecursively();
        QSettings().remove("hdArtistArtAutomatic");
    }
    {   // Artists waiting for pictures: a set the HD took only part of is
        // recorded, and a later sync gives each a session of its own.
        QImage third(480,480,QImage::Format_RGB32); third.fill(Qt::darkGreen);
        const auto thirdSource=root+"/third.png"; third.save(thirdSource);
        QString waitError;
        const auto waitManifest=HdArtistArtStore::prepare(root+"/store-wait",{{"background",thirdSource}},{},&waitError);
        const auto secondWait=HdArtistArtStore::prepare(root+"/store-wait2",{{"background",thirdSource}},{},&waitError);
        const auto waitGuid=waitManifest.value("catalogGuid").toString().toUtf8();
        const auto secondGuid=secondWait.value("catalogGuid").toString().toUtf8();
        const auto receipts=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)+"/hd-art-delivery";
        const auto wipe=[&]{ QFile::remove(HdArtworkRecords::pendingPath("fixture")); QDir(receipts).removeRecursively(); };
        const auto marker=[&](const QVariantList &catalogs){
            return QVariantMap{{"_hdRepairOnly",true},{"_forgeRunToken","run"},{"_deviceSerial","fixture"},
                               {"_deviceGeneration",7ull},{"_hdOtherCatalogs",catalogs},{"_hdRepairs",QVariantList{}}};
        };
        const QVariantList both{QVariantMap{{"artist","Waiting"},{"manifest",waitManifest}},
                                QVariantMap{{"artist","Second"},{"manifest",secondWait}}};

        wipe(); reset(w); w.doForgeAlbums({base});
        const auto recorded=HdArtworkRecords::pendingArtists("fixture").value("artist").toMap();
        check(recorded.value("catalogGuid").toString().toUtf8()==savedGuid
              &&reports.size()==1&&reports[0].toMap().value("message").toString().contains("next sync"),
              "a set the HD took only part of is recorded as waiting, with the catalog ID it carries");
        reset(w); w.doForgeAlbums({base});
        check(served==1, "an artist with music in the sync is not served twice for waiting");

        wipe(); reset(w); serveStatus=ZUNE_HD_ART_OK;
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        w.doForgeAlbums({marker({both[0]})});
        check(served==1&&servedGuid==waitGuid&&albums==0&&okCount==0&&failCount==0,
              "a sync without albums gives a waiting artist a session of its own");
        check(!HdArtworkRecords::pendingArtists("fixture").contains("waiting")&&QDir(receipts).entryList(QDir::Files).size()==1
              &&reports.size()==1&&reports[0].toMap().value("status")=="waiting-delivered"&&reports[0].toMap().value("delivered").toBool(),
              "a delivered waiting artist stops waiting and gets its receipt");

        wipe(); reset(w);
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        w.doForgeAlbums({marker({both[0]})});
        check(served==1&&HdArtworkRecords::pendingArtists("fixture").contains("waiting")
              &&reports.size()==1&&reports[0].toMap().value("status")=="waiting"&&!reports[0].toMap().value("delivered").toBool()
              &&QDir(receipts).entryList(QDir::Files).isEmpty(),
              "a waiting artist the HD again took only part of keeps waiting, without a receipt");

        // The HD asks nothing of it: after two such sessions of its own it
        // gets no more (other sessions still answer it).
        wipe(); reset(w); quietHd=true;
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        w.doForgeAlbums({marker({both[0]})});
        const auto sessionsOf=[]{ return HdArtworkRecords::pendingArtists("fixture").value("waiting").toMap().value("sessions").toInt(); };
        check(served==1&&servedDuration==90000&&sessionsOf()==1,
              "a waiting artist's session has a 90 s budget; one the HD asks nothing of is counted");
        reset(w); quietHd=true; liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        w.doForgeAlbums({marker({both[0]})});
        check(served==1&&sessionsOf()==2, "a second such session is counted too");
        reset(w); quietHd=true; liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        w.doForgeAlbums({marker({both[0]})});
        check(served==0&&HdArtworkRecords::pendingArtists("fixture").contains("waiting"),
              "after two it gets no session of its own and stays waiting for other sessions");
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        check(sessionsOf()==0, "a new partial delivery starts the count again");

        wipe(); reset(w);
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        w.doForgeAlbums({marker({both[0]})});
        check(served==0&&!HdArtworkRecords::pendingArtists("fixture").contains("waiting")&&reports.isEmpty(),
              "a waiting artist no longer on the HD stops waiting, without a session");
        wipe(); reset(w);
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        liveArtists.insert("Waiting",{"Waiting",888,secondGuid});
        w.doForgeAlbums({marker({both[0]})});
        check(served==0&&!HdArtworkRecords::pendingArtists("fixture").contains("waiting"),
              "an entry with another catalog ID is not that waiting artist");

        wipe(); reset(w); readyWanted=false;
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        HdArtworkRecords::setPending("fixture","Second",QString::fromUtf8(secondGuid));
        HdArtworkRecords::setPending("fixture","Third",QString::fromUtf8(savedGuid));
        liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        liveArtists.insert("Second",{"Second",889,secondGuid});
        liveArtists.insert("Third",{"Third",890,savedGuid});
        auto third2=both; third2.append(QVariantMap{{"artist","Third"},{"manifest",manifest}});
        w.doForgeAlbums({marker(third2)});
        check(served==2&&HdArtworkRecords::pendingArtists("fixture").size()==3,
              "two sessions in a row that never start end the waiting sessions for this sync");

        wipe(); reset(w); clean=false;
        HdArtworkRecords::setPending("fixture","Waiting",QString::fromUtf8(waitGuid));
        HdArtworkRecords::setPending("fixture","Second",QString::fromUtf8(secondGuid));
        liveArtists.insert("Waiting",{"Waiting",888,waitGuid});
        liveArtists.insert("Second",{"Second",889,secondGuid});
        w.doForgeAlbums({marker(both)});
        check(served==1&&severed==1, "an uncertain session stops the waiting sessions and severs");
        wipe();
    }
    std::printf("%d checks, %d failures\n",checks,failures); return failures?1:0;
}
