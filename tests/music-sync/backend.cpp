#include "sync/SyncEngine.h"
#include "sync/SleepInhibitor.h"
#include "DeviceService.h"
#include "DeviceWorker.h"
#include "LibraryService.h"
#include "library/LibraryDb.h"
extern "C" {
#include "id3_rewrite.h"
#include "libav_transcode.h"
// libzune's own error setter; zune.h is not included next to the
// transcoder's ZuneMetadata forward declaration.
void zune_set_error(const char *fmt, ...);
}
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTimer>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <memory>
#include <unistd.h>

// The worker's send, wrapped (run-backend.mjs): what libzune reports for it.
namespace {
int fakeRc; QByteArray fakeError; uint16_t fakeCode = 0x2001; bool fakeAborted; uint32_t fakeItem;
}
extern "C" {
int __wrap_zune_smuggle_track_ex(void *, const char *, const char *, const char *, const char *,
                                 const char *, uint16_t, uint32_t, void (*)(uint64_t, uint64_t, void *), void *,
                                 uint32_t *out) {
    if (!fakeError.isEmpty()) zune_set_error("%s", fakeError.constData());
    if (out) *out = fakeRc == 0 ? fakeItem : 0;
    return fakeRc;
}
int __wrap_zune_verify(void *, uint32_t, const char *, const char *, uint64_t) { return 0; }
uint16_t __wrap_zune_autopsy(void *) { return fakeCode; }
int __wrap_zune_is_aborted(void *) { return fakeAborted; }
void __wrap_zune_clear_abort(void *) {}
}

// A connected Zune with no USB: every facade-to-worker connection is cut
// before connection state is faked (as the spoken and HD fixtures do).
struct DeviceSpokenTestAccess {
    static std::unique_ptr<DeviceService> create() {
        auto d = std::unique_ptr<DeviceService>(new DeviceService(nullptr, false));
        QObject::disconnect(d.get(), nullptr, d->m_worker, nullptr);
        d->m_connected = true; d->m_family = 0x00; d->m_serial = "fixture"; d->m_freeGB = 10;
        return d;
    }
};
struct HdArtworkWorkerTestAccess {
    static void attach(DeviceWorker &w, bool live) { w.m_dev = live ? reinterpret_cast<ZuneDevice *>(quintptr(1)) : nullptr; }
};

// No DeviceService is constructed: real queue persistence and playlist state
// transitions run against synthetic device metadata, with no worker attached.
struct SyncIdentityTestAccess {
    static void playlist(SyncEngine &engine, const QVariantList &members,
                         const QVariantList &device, const QHash<QString, quint32> &sent = {}) {
        engine.m_pendingPlaylists.clear(); engine.m_playlistRound.clear();
        engine.m_playlistIdentities.clear();
        for (const auto &value : device) {
            const auto row = value.toMap();
            engine.m_playlistIdentities.add(MusicIdentity::fromMap(row), row.value("itemId").toLongLong());
        }
        SyncEngine::PendingPlaylist p;
        p.name = "Fixture"; p.members = members;
        p.entryId = engine.queue()->addPlaylistEntry(p.name, members.size());
        engine.m_pendingPlaylists.append(p); engine.m_playlistRound.append(0);
        engine.m_playlistPos = 0; engine.m_isSyncing = true; engine.m_inPlaylistPhase = true;
        engine.m_sentTrackIds = sent;
        engine.m_sentTrackIdentities.clear();
        for (const auto &value : members) {
            const auto row = value.toMap();
            const QString path = row.value("filepath").toString();
            if (sent.contains(path) && !engine.m_sentTrackIdentities.contains(path))
                engine.m_sentTrackIdentities.insert(path, MusicIdentity::fromMap(row));
        }
    }
    static void advance(SyncEngine &engine) { engine.advancePlaylist(); }
    static void tempOnTheWay(SyncEngine &engine, const QString &path) {
        engine.m_isSyncing = true; engine.m_currentTempPath = path;
    }
    static void finish(SyncEngine &engine, bool completed) { engine.finishSync(completed); }
    static void save(SyncEngine &engine) { engine.persistQueue(); }
    static QVariantList members(const SyncEngine &engine) {
        return engine.m_pendingPlaylists.isEmpty() ? QVariantList{} : engine.m_pendingPlaylists[0].members;
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("MusicSyncFixture"); app.setApplicationName("Identity");
    const auto root = qEnvironmentVariable("MUSIC_SYNC_TEST_ROOT");
    const auto data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!root.startsWith("/tmp/zuuned-music-sync-backend-") || !data.startsWith(root + '/')) return 2;
    QDir().mkpath(data);
    int checks = 0, failed = 0;
    auto check = [&](bool ok, const char *name) { ++checks; if (!ok) ++failed;
        printf("%s %s\n", ok ? "PASS" : "FAIL", name); };
    QVariantMap first{{"artist", "Artist"}, {"album", "Album"}, {"title", "Intro"},
                      {"discNumber", 1}, {"trackNumber", 1}, {"filepath", "/first.mp3"}};
    auto second = first; second["discNumber"] = 2; second["filepath"] = "/second.mp3";
    auto deviceFirst = first; deviceFirst["itemId"] = 101;
    auto deviceSecond = second; deviceSecond["itemId"] = 102;
    const QString store = data + "/syncqueue.json";
    auto run = [&](const QVariantList &members, const QVariantList &device,
                   const QHash<QString, quint32> &sent = {}) {
        QFile::remove(store);
        SyncEngine engine;
        QVariantList resolved;
        QObject::connect(&engine, &SyncEngine::workerForgePlaylist, &app,
                         [&](const QString &, const QVariantList &ids) { resolved = ids; });
        SyncIdentityTestAccess::playlist(engine, members, device, sent);
        SyncIdentityTestAccess::advance(engine);
        return resolved;
    };
    check(run({first, second}, {deviceFirst, deviceSecond}) == QVariantList({101u,102u}),
          "same-title discs link to their distinct device IDs in order");
    check(run({first, first, second}, {deviceFirst, deviceSecond}) == QVariantList({101u,101u,102u}),
          "repeated playlist occurrences are preserved");
    auto unknown = deviceFirst; unknown["discNumber"] = 0; unknown["trackNumber"] = 0;
    check(run({first,second}, {unknown}).isEmpty(), "ambiguous legacy device row never forges a shortened playlist");
    check(run({first}, {unknown}) == QVariantList({101u}), "one unambiguous legacy member still resolves");
    check(run({first,second}, {deviceFirst}).isEmpty(), "missing disc refuses entire playlist");
    auto wrongArtist = deviceFirst; wrongArtist["artist"] = "Other";
    check(run({first}, {wrongArtist}).isEmpty(), "artist-free fallback cannot link another artist");
    auto duplicate = deviceFirst; duplicate["itemId"] = 103;
    check(run({first}, {deviceFirst,duplicate}).isEmpty(), "duplicate exact device candidates are explicit ambiguity");
    check(run({first,second}, {}, {{"/first.mp3",201}, {"/second.mp3",202}}) == QVariantList({201u,202u}),
          "same-sync returned IDs preserve identity across canonical artist changes");
    auto changedFile = second; changedFile["filepath"] = "/first.mp3";
    check(run({first,changedFile}, {}, {{"/first.mp3",201}}).isEmpty(),
          "same filepath with conflicting saved identity cannot reuse a sent object");
    QFile::remove(store);
    {
        SyncEngine engine;
        SyncIdentityTestAccess::playlist(engine,{first,second},{deviceFirst,deviceSecond});
        SyncIdentityTestAccess::save(engine);
    }
    {
        SyncEngine restored;
        check(SyncIdentityTestAccess::members(restored) == QVariantList({first,second}),
              "saved playlist identities preserve disc track and order across restart");
    }
    {
        QFile file(store); if (!file.open(QIODevice::WriteOnly)) return 2;
        file.write(R"json({"entries":[{"entryId":"legacy","type":"playlist","title":"Legacy","status":"pending"}],"playlists":[{"entryId":"legacy","name":"Legacy","fullKeys":["artist\talbum\tintro","artist\talbum\tintro"],"shortKeys":["album\tintro","album\tintro"]}]})json"); file.close();
        SyncEngine restored;
        const auto members = SyncIdentityTestAccess::members(restored);
        check(members.size() == 2 && members[0].toMap().value("discNumber").toInt() == 0,
              "legacy persisted occurrences survive with unknown disc identity");
    }

    LibraryDb db;
    if (!db.open(data + "/library.db")) return 2;
    LibTrack local;
    local.artist = "Artist"; local.albumartist = "Owner"; local.album = "Album";
    local.title = "Intro"; local.trackNumber = 1; local.discNumber = 1; local.filepath = root + "/disc1.mp3";
    if (!db.upsertTrack(local)) return 2;
    local.discNumber = 2; local.filepath = root + "/disc2.mp3";
    if (!db.upsertTrack(local)) return 2;
    {
        LibraryService library;
        check(!library.hasTrack("Artist","Album","Intro"), "local imports reject unknown-disc ambiguity");
        check(library.hasTrack("Owner","Album","Intro",2,1), "local import resolves the album-artist alias and disc");
        check(!library.hasTrack("Artist","Album","Intro",3,1), "missing local disc is not suppressed");
        auto imported = library.importDevicePlaylist("Disc order", {second,first});
        const auto entries = db.playlistEntries(imported.value("id").toLongLong());
        check(imported.value("here").toInt() == 2 && entries.size() == 2
              && entries[0].trackId != entries[1].trackId, "device playlist imports select distinct local disc rows");
    }
    // Reverse imports also need source peers: a unique unknown local file
    // cannot represent two differently numbered device songs.
    local.album = "Unknown Numbers"; local.discNumber = 0; local.trackNumber = 0;
    local.filepath = root + "/unknown.mp3";
    if (!db.upsertTrack(local)) return 2;
    auto reverseFirst = first; reverseFirst["album"] = "Unknown Numbers"; reverseFirst["itemId"] = 401;
    auto reverseSecond = reverseFirst; reverseSecond["discNumber"] = 2; reverseSecond["itemId"] = 402;
    const QVariantList devicePeers{reverseFirst,reverseSecond};
    qint64 reversePlaylist = -1, legacyPlaylist = -1;
    {
        LibraryService library;
        check(!library.hasTrack("Artist","Unknown Numbers","Intro",1,1,true,true,devicePeers),
              "reverse import does not suppress either device disc against one unknown local row");
        check(!library.hasLocalTrack("Artist","Unknown Numbers","Intro",1,1,true,true,devicePeers),
              "reverse local badge uses device source ambiguity too");
        const auto imported = library.importDevicePlaylist("Unknown local",devicePeers,devicePeers);
        reversePlaylist = imported.value("id").toLongLong();
        const auto entries = db.playlistEntries(reversePlaylist);
        check(imported.value("here").toInt()==0 && imported.value("pending").toInt()==2
              && entries.size()==2 && entries[0].discNumber==1 && entries[1].discNumber==2,
              "reverse playlist keeps both unresolved numbered source identities");
        QVariantMap legacy{{"artist","Artist"},{"album","Album"},{"title","Intro"}};
        const auto legacyImport=library.importDevicePlaylist("Legacy unknown discs",{legacy,legacy});
        legacyPlaylist=legacyImport.value("id").toLongLong();
        check(legacyImport.value("here").toInt()==0 && legacyImport.value("pending").toInt()==2,
              "unknown legacy occurrences never pick one of multiple local discs");
    }
    {
        LibraryService library;
        const auto entries=db.playlistEntries(reversePlaylist);
        check(entries.size()==2 && entries[0].trackId<0 && entries[1].trackId<0,
              "pending resolution retains peer ambiguity across reopening");
        const auto legacy=db.playlistEntries(legacyPlaylist);
        check(legacy.size()==2 && legacy[0].trackId<0 && legacy[1].trackId<0,
              "legacy unknown pending slots remain unresolved after reopening");
    }
    // Sync passthrough sniff: only MPEG Layer III audio skips transcoding.
    // ADTS AAC and MP2 share the 0xFFE sync; ID3 tags can front any of them.
    auto sniff = [&](const QByteArray &bytes) {
        const QString path = root + "/sniff.bin";
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        file.write(bytes); file.close();
        return SyncEngine::sniffIsMp3(path);
    };
    auto id3 = [](int size, bool footer = false) {
        QByteArray tag("ID3\x03\x00", 5);
        tag.append(char(footer ? 0x10 : 0));
        for (int shift : {21, 14, 7, 0}) tag.append(char((size >> shift) & 0x7F));
        return tag + QByteArray(size, 'T') + (footer ? QByteArray("3DI\x03\x00\x10\0\0\0\0", 10) : QByteArray());
    };
    const QByteArray layer3("\xFF\xFB\x90\x64", 4), body(400, '\0');
    check(sniff(layer3 + body), "bare MPEG-1 Layer III frame plays as-is");
    check(sniff(id3(100) + QByteArray(300, '\0') + layer3 + body), "ID3 tag and zero padding before the frame");
    check(sniff(id3(200 * 1024) + layer3 + body), "a cover-art-sized ID3 tag is skipped, not scanned");
    check(sniff(id3(50) + id3(60) + layer3 + body), "two stacked ID3 tags");
    check(sniff(id3(80, true) + layer3 + body), "ID3v2 footer flag is honored");
    check(sniff(QByteArray("\xFF\xF3\x50\xC4", 4) + body), "MPEG-2 Layer III frame");
    const QByteArray adts("\xFF\xF1\x50\x80\x02\x1F\xFC", 7);
    check(!sniff(adts + body), "raw ADTS AAC transcodes");
    check(!sniff(id3(100) + adts + body), "ID3-tagged ADTS AAC transcodes");
    check(!sniff(QByteArray("\xFF\xFD\x90\x04", 4) + body), "MPEG-1 Layer II transcodes");
    check(!sniff(id3(100) + QByteArray("fLaC\0\0\0\x22", 8) + body), "FLAC behind an ID3 tag transcodes");
    check(!sniff(QByteArray("RIFF\x24\0\0\0WAVEfmt ", 16) + layer3 + body), "WAV is not scanned for frame syncs");
    check(!sniff(QByteArray("\x30\x26\xB2\x75\x8E\x66\xCF\x11", 8) + body), "ASF/WMA transcodes");
    check(!sniff(QByteArray("\xFF\xFB\xF0\x64", 4) + body), "reserved bitrate index is not a frame");
    check(!sniff(id3(4096).left(200)), "an ID3 size past end of file transcodes");
    check(!sniff(QByteArray()), "an empty file transcodes");

    // In-place tag edits: any MPEG audio layer, never another codec that
    // merely carries an ID3 tag (the rewriter would drop its header).
    auto mpeg = [&](const QByteArray &bytes) {
        const QString path = root + "/edit-sniff.bin";
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        file.write(bytes); file.close();
        return SyncEngine::sniffIsMpeg(path);
    };
    const QByteArray flacHead = QByteArray("fLaC\0\0\0\x22", 8) + QByteArray(34, 'S')
        + QByteArray("\x03\0\0\x12", 4) + QByteArray(18, '\xFF');   // STREAMINFO, seek table
    check(mpeg(id3(100) + layer3 + body), "tagged Layer III may be edited in place");
    check(mpeg(QByteArray("\xFF\xFD\x90\x04", 4) + body), "MPEG-1 Layer II may be edited in place");
    check(!mpeg(id3(100) + flacHead + body), "an ID3-tagged FLAC is never edited as MPEG");
    check(!mpeg(id3(100) + adts + body), "an ID3-tagged ADTS AAC is never edited as MPEG");
    check(!mpeg(QByteArray("\x30\x26\xB2\x75\x8E\x66\xCF\x11", 8) + body), "ASF/WMA is never edited as MPEG");

    // The rewriter refuses such a file itself and leaves it byte for byte,
    // although the FLAC seek-table placeholders contain FF FF syncs.
    auto writeFile = [&](const QString &path, const QByteArray &bytes) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        return file.write(bytes) == bytes.size();
    };
    auto readFile = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    ZuunedId3Edits edits{};
    edits.title = "Edited title";
    {
        const QString path = root + "/tagged.flac";
        const QByteArray flac = id3(100) + flacHead + QByteArray(400, 'F');
        check(writeFile(path, flac) && zuuned_edit_mp3_tags(path.toUtf8().constData(), &edits) != 0
              && readFile(path) == flac && !QFile::exists(path + ".zuuned_edit.tmp"),
              "the ID3 rewriter refuses an ID3-tagged FLAC and leaves it untouched");
    }
    {
        // Two transcodes of sources with the same file name (episodes in
        // different folders) get different outputs: the sync pipeline runs
        // transcodes concurrently with a send still reading the first one.
        QByteArray wav("RIFF", 4);
        auto le = [](quint32 v, int n) { QByteArray b; for (int i = 0; i < n; ++i) b.append(char(v >> (8 * i))); return b; };
        const quint32 dataBytes = 8000 * 2 / 5;                   // 0.2 s, 8 kHz mono 16-bit
        wav += le(36 + dataBytes, 4) + "WAVEfmt " + le(16, 4) + le(1, 2) + le(1, 2) + le(8000, 4)
             + le(16000, 4) + le(2, 2) + le(16, 2) + "data" + le(dataBytes, 4) + QByteArray(int(dataBytes), '\0');
        QDir().mkpath(root + "/a"); QDir().mkpath(root + "/b");
        const QString first = root + "/a/Episode 1.wav", second = root + "/b/Episode 1.wav";
        char *outA = writeFile(first, wav) ? zuuned_transcode_audio(first.toUtf8().constData(), "Artist", nullptr, nullptr) : nullptr;
        char *outB = writeFile(second, wav) ? zuuned_transcode_audio(second.toUtf8().constData(), "Artist", nullptr, nullptr) : nullptr;
        check(outA && outB && strcmp(outA, outB) != 0 && QFile::exists(outA) && QFile::exists(outB),
              "same-named sources transcode to different temporary outputs");
        for (char *out : {outA, outB}) if (out) { QFile::remove(out); free(out); }
    }
    {
        // Stacked tags: one rewritten tag, then exactly the original audio.
        // The second tag holds UTF-16 text whose BOM (FF FE) looks like a
        // frame sync to a search.
        const QString path = root + "/stacked.mp3";
        QByteArray utf16Tag = id3(60);
        utf16Tag.replace(10, 2, QByteArray("\xFF\xFE", 2));
        check(writeFile(path, id3(50) + utf16Tag + layer3 + body)
              && zuuned_edit_mp3_tags(path.toUtf8().constData(), &edits) == 0, "stacked tags are rewritten");
        const QByteArray out = readFile(path);
        const int tagEnd = out.size() >= 10 && out.startsWith("ID3")
            ? 10 + ((uchar(out[6]) & 0x7F) << 21 | (uchar(out[7]) & 0x7F) << 14
                    | (uchar(out[8]) & 0x7F) << 7 | (uchar(out[9]) & 0x7F)) : -1;
        check(tagEnd > 0 && out.mid(tagEnd, layer3.size() + body.size()) == layer3 + body
              && out.indexOf("TTTT", tagEnd) < 0,
              "after the rewritten tag the file holds the audio, not the second tag's bytes");
    }
    // ── Failure policy at scale (November 14) ──
    // The worker reads libzune's answer for a failed send: what is left on
    // the Zune decides whether the sync goes on.
    {
        DeviceWorker worker;
        QVariantList done;
        QObject::connect(&worker, &DeviceWorker::sendDone, &app,
            [&](const QString &, bool ok, quint32 id, const QString &, const QString &error, int outcome) {
                done = {ok, id, error, outcome}; });
        auto send = [&](int rc, const char *error, uint16_t code, bool aborted = false, bool live = true) {
            HdArtworkWorkerTestAccess::attach(worker, live);
            fakeRc = rc; fakeError = error; fakeCode = code; fakeAborted = aborted; fakeItem = 4242; done.clear();
            worker.doSendTrack("entry", root + "/song.mp3", "Song", "Artist", "Album", "", 1, 1000);
            return done.value(3).toInt();
        };
        check(send(0, "", 0x2001) == DeviceWorker::SendSent && done.value(0).toBool() && done.value(1).toUInt() == 4242,
              "a sent song reports its object");
        check(send(-1, "Failed to send track (InvalidObjectFormatCode 0x200B): /a.mp3", 0x200B) == DeviceWorker::SendRefused
              && done.value(1).toUInt() == 0, "a refused format is a clean refusal");
        check(send(-1, "Failed to send track (StoreFull 0x200C): /a.mp3", 0x200C) == DeviceWorker::SendStoreFull,
              "a full Zune is reported as full");
        check(send(-1, "Failed to send track (IncompleteTransfer 0x2007): /a.mp3; new object 777 could not be removed, "
                       "inspect it before retrying", 0x2007) == DeviceWorker::SendUncertain && done.value(1).toUInt() == 777,
              "a partial object libzune could not remove is uncertain and keeps its handle for recovery");
        check(send(-1, "Failed to send track (NoResponse 0x0000): /a.mp3; the device gave no usable answer and may "
                       "hold an incomplete object", 0) == DeviceWorker::SendUncertain,
              "an unanswered creation is uncertain");
        check(send(-1, "Failed to send track (Transport 0x02FF): /a.mp3", 0x02ff) == DeviceWorker::SendTransport,
              "a dead connection (object removed) stops the sync");
        check(send(-1, "Cannot send track: /a.mp3 is missing, unreadable or changed size", 0x2001) == DeviceWorker::SendRefused,
              "a file that could not be read is refused before anything reached the Zune");
        check(send(-1, "Aborted: /a.mp3", 0x2001, true) == DeviceWorker::SendAborted, "a clean cancel is reported as such");
        check(send(-1, "", 0x2001) == DeviceWorker::SendUncertain, "a failure with nothing to show for it is treated as uncertain");
        check(send(0, "", 0x2001, false, false) == DeviceWorker::SendNoDevice && !done.value(0).toBool(),
              "no Zune: nothing attempted");
    }

    // The engine with a fake worker: each send answers from a script.
    struct Step { bool ok; int outcome; const char *autopsy; const char *error; };
    const Step sent{true, DeviceWorker::SendSent, "OK", ""};
    const Step refused{false, DeviceWorker::SendRefused, "InvalidObjectFormatCode",
                       "Failed to send track (InvalidObjectFormatCode 0x200B): song"};
    const Step full{false, DeviceWorker::SendStoreFull, "StoreFull", "Failed to send track (StoreFull 0x200C): song"};
    const Step uncertain{false, DeviceWorker::SendUncertain, "NoResponse",
                         "Failed to send track: the device gave no usable answer and may hold an incomplete object"};
    const Step transport{false, DeviceWorker::SendTransport, "Transport", "Failed to send track (Transport 0x02FF): song"};
    const Step aborted{false, DeviceWorker::SendAborted, "OK", "Aborted: song"};
    const Step legacy{false, -1, "InvalidObjectFormatCode", ""};
    // Five MPEG-1 Layer III frames: a real song as far as the sniff and the
    // damaged-file check go.
    QByteArray mp3;
    for (int i = 0; i < 5; ++i) mp3 += QByteArray("\xFF\xFB\x90\x64", 4) + QByteArray(413, '\0');
    const auto marker = data + "/inflight-send";
    struct Outcome {
        QVariantList buckets; QStringList sent; QHash<QString, QString> rows; bool summary = false;
        int summaryTracks = -1, summaryFailed = -1; QString error; QVariantMap last;
        double atForge = -1, midForge = -1; bool completed = false; bool sleepWanted = false, sleepAfterSever = false;
    };
    SleepInhibitor inhibitor;   // ZUUNED_SLEEP_INHIBIT=off: no logind call
    auto runSync = [&](const QList<Step> &script, int tracks = 6) {
        Outcome out;
        QFile::remove(store); QFile::remove(marker);
        auto device = DeviceSpokenTestAccess::create();
        SyncEngine engine;
        engine.clearQueue();
        engine.attachDevice(device.get(), device->worker());
        engine.attachSleepInhibitor(&inhibitor);
        QStringList ids;
        for (int i = 0; i < tracks; ++i) {
            const QString path = root + QStringLiteral("/sync-%1.mp3").arg(i);
            QFile f(path); if (!f.open(QIODevice::WriteOnly)) return out; f.write(mp3); f.close();
            ids.append(engine.queue()->addTrack(path, QStringLiteral("Song %1").arg(i), "Artist", "Artist",
                                                i < tracks / 2 ? "First" : "Second", "", i + 1, 60000, -1, 1000));
        }
        QObject::connect(&engine, &SyncEngine::workerSendTrack, &app,
            [&](const QString &entryId, const QString &, const QString &title, const QString &, const QString &,
                const QString &, int, int) {
                const Step step = script.value(out.sent.size(), sent);
                out.sent.append(title);
                const quint32 item = 1000 + quint32(out.sent.size());
                QTimer::singleShot(0, &engine, [&engine, entryId, step, item] {
                    engine.onSendDone(entryId, step.ok, step.ok ? item : 0, step.autopsy, step.error, step.outcome); });
            });
        QObject::connect(&engine, &SyncEngine::workerForgeAlbums, &app, [&](const QVariantList &buckets) {
            out.buckets = buckets;
            out.atForge = engine.overallProgress();
            const QString token = buckets.value(0).toMap().value("_forgeRunToken").toString();
            QTimer::singleShot(0, &engine, [&, token] {
                engine.onForgeProgress(1, 2);
                out.midForge = engine.overallProgress();
                engine.onForgeBatchDone(token, int(out.buckets.size()), 0);
            });
        });
        QObject::connect(&engine, &SyncEngine::syncSummary, &app,
            [&](double, int t, int, int, int, int failed, int, int) { out.summary = true; out.summaryTracks = t; out.summaryFailed = failed; });
        QEventLoop loop;
        QObject::connect(&engine, &SyncEngine::syncStateChanged, &loop, [&] { if (!engine.isSyncing()) loop.quit(); });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        engine.startSync();
        if (engine.isSyncing()) loop.exec();
        out.completed = engine.syncCompleted();
        out.error = engine.lastError();
        out.last = engine.lastSync();
        out.sleepWanted = inhibitor.wanted();
        for (const auto &e : engine.queue()->entries()) out.rows.insert(e.title, e.status + "|" + e.statusNote);
        // The worker severs after finalize and the session close.
        emit device->worker()->severDone();
        QCoreApplication::processEvents();
        out.sleepAfterSever = inhibitor.wanted();
        return out;
    };
    auto trackIds = [](const QVariantList &buckets) {
        int n = 0;
        for (const auto &b : buckets) n += b.toMap().value("trackIds").toList().size();
        return n;
    };
    {
        const auto out = runSync({sent, refused});
        check(out.sent.size() == 6 && out.completed && out.summary && out.summaryTracks == 5 && out.summaryFailed == 1,
              "one refused song is marked failed and the sync goes on to the end");
        check(out.rows.value("Song 1").startsWith("failed|the zune doesn't accept this file format"),
              "the refused song keeps the human reason in its row");
        check(trackIds(out.buckets) == 5 && out.buckets.size() == 2 && !QFile::exists(marker),
              "the album step gets every sent song and no recovery marker is left");
        check(out.atForge > 0.66 && out.atForge < 0.67 && out.midForge > 0.83 && out.midForge < 0.84,
              "the album step has its own share of the bar (6 songs, 2 albums, 1 artist: 6/9, then 7.5/9)");
        check(out.sleepWanted, "the computer stays awake until the worker has finalized and closed the session");
        check(!out.sleepAfterSever, "and may sleep once the worker severs");
    }
    {
        const auto out = runSync({sent, sent, full});
        check(out.sent.size() == 3 && out.completed && out.summaryTracks == 2 && trackIds(out.buckets) == 2,
              "a full Zune stops the sending; the songs sent get their albums and the sync ends normally");
        check(out.rows.value("Song 2").startsWith("failed|the zune is full")
              && out.rows.value("Song 5").startsWith("failed|not sent: the zune is full"),
              "the rest stay queued, marked not sent");
        check(out.last.value("stoppedEarly").toString() == "the zune is full" && out.error.contains("Sending stopped"),
              "the last sync says why it stopped");
    }
    {
        const auto out = runSync({sent, refused, refused, refused});
        check(out.sent.size() == 4 && out.completed && trackIds(out.buckets) == 1
              && out.last.value("stoppedEarly").toString().contains("3 songs in a row"),
              "three refusals in a row stop the sending, then albums and the normal end");
    }
    {
        const auto out = runSync({refused, sent, refused, sent, refused, sent});
        check(out.sent.size() == 6 && out.completed && out.summaryTracks == 3 && out.last.value("stoppedEarly").isNull(),
              "refusals that are not in a row never stop the sync");
    }
    {
        const auto out = runSync({sent, uncertain});
        check(out.sent.size() == 2 && !out.completed && out.buckets.isEmpty() && QFile::exists(marker),
              "a possibly incomplete object stops everything and keeps the recovery marker");
        check(!out.sleepWanted, "a stopped sync lets the computer sleep at once");
        QFile::remove(marker);
    }
    {
        const auto out = runSync({sent, legacy});
        check(out.sent.size() == 2 && !out.completed && QFile::exists(marker),
              "a failure without an outcome is treated as possibly incomplete");
        QFile::remove(marker);
    }
    {
        const auto out = runSync({sent, transport});
        check(out.sent.size() == 2 && !out.completed && out.buckets.isEmpty() && !QFile::exists(marker),
              "a dead connection stops everything; libzune removed the object, so no marker");
    }
    {
        const auto out = runSync({sent, aborted});
        check(out.sent.size() == 2 && !out.completed && !QFile::exists(marker),
              "a clean cancel leaves no recovery marker");
    }

    // Capacity estimates: an MP3 goes as it is; anything else is 320 kbps.
    check(SyncEngine::estimateMusicBytes(240000, 5000000, "/m/a.MP3") == 5000000 + 65536,
          "an MP3 counts its own size plus tag room");
    check(SyncEngine::estimateMusicBytes(240000, 30000000, "/m/a.flac") == 240LL * 40000 + 65536,
          "a FLAC counts as its 320 kbps transcode");
    check(SyncEngine::estimateMusicBytes(0, 0, "/m/a.m4a") == 10LL * 1000 * 1000, "nothing known: 10 MB");
    {
        QFile::remove(store);
        auto device = DeviceSpokenTestAccess::create();
        SyncEngine engine;
        engine.clearQueue();
        engine.attachDevice(device.get(), device->worker());
        const QString path = root + "/estimate.mp3";
        QFile f(path); if (!f.open(QIODevice::WriteOnly)) return 2; f.write(QByteArray(3 * 1000 * 1000, 'x')); f.close();
        engine.addTracks({QVariantMap{{"filepath", path}, {"title", "Estimate"}, {"artist", "A"}, {"album", "B"},
                                      {"durationMs", 240000}}});
        check(engine.queue()->pendingEstimatedBytes() == 3 * 1000 * 1000 + 65536,
              "queued MP3s are estimated from the file, not 320 kbps (the library rows carry no size)");
    }

    // Temporaries: the entry on its way is removed at every end; a killed
    // run's retag/transcode files go at the next start, nobody else's.
    {
        SyncEngine engine;
        const QString temp = root + "/zuuned_retag_on-the-way_1_1.mp3";
        QFile f(temp); if (!f.open(QIODevice::WriteOnly)) return 2; f.write("x"); f.close();
        SyncIdentityTestAccess::tempOnTheWay(engine, temp);
        SyncIdentityTestAccess::finish(engine, false);
        check(!QFile::exists(temp), "a stopped sync removes the temp of the entry it was sending");
    }
    {
        const QString dir = root + "/tmp";
        QDir().mkpath(dir);
        int dead = 4194303;
        while (dead > 1000 && (::kill(dead, 0) == 0 || errno != ESRCH)) --dead;
        const auto make = [&](const QString &name) {
            QFile f(dir + "/" + name); if (f.open(QIODevice::WriteOnly)) f.write("x"); return dir + "/" + name; };
        const auto gone = make(QStringLiteral("zuuned_audio_Song_with_9_digits_%1_3.mp3").arg(dead));
        const auto goneRetag = make(QStringLiteral("zuuned_retag_Other_%1_1.mp3").arg(dead));
        const auto mine = make(QStringLiteral("zuuned_retag_Mine_%1_2.mp3").arg(::getpid()));
        const auto video = make(QStringLiteral("zuuned_vid_Show_%1_1.mp4").arg(dead));
        const auto other = make(QStringLiteral("unrelated_%1_1.mp3").arg(dead));
        QFile::link(gone + ".target", dir + QStringLiteral("/zuuned_audio_link_%1_4.mp3").arg(dead));
        check(SyncEngine::sweepStaleTemps(dir) == 2 && !QFile::exists(gone) && !QFile::exists(goneRetag)
              && QFile::exists(mine) && QFile::exists(video) && QFile::exists(other)
              && QFileInfo(dir + QStringLiteral("/zuuned_audio_link_%1_4.mp3").arg(dead)).isSymLink(),
              "the startup sweep removes only audio/retag temps of processes that are gone");
    }
    printf("Music sync identity: %d checks, %d failures; no USB constructed\n", checks, failed);
    return failed ? 1 : 0;
}
