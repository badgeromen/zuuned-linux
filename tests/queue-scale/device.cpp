// One synced song must reach QML as one device-library notification: no
// stateChanged, no video/photo/storage signal, no full index rebuild. The
// incremental music index must equal a full rebuild. No USB: the worker is
// cut off before anything runs (same seam as tests/device-spoken).
#include "DeviceService.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QStandardPaths>

#include <cstdio>
#include <memory>

struct DeviceSpokenTestAccess {
    static std::unique_ptr<DeviceService> create() {
        auto service = std::unique_ptr<DeviceService>(new DeviceService(nullptr, false));
        QObject::disconnect(service.get(), nullptr, service->m_worker, nullptr);
        return service;
    }
    static void connect(DeviceService &s) { s.m_connected = true; s.m_family = 0x06; s.m_serial = "fixture"; }
    static void tracks(DeviceService &s, QVector<TrackRow> rows) {
        s.m_tracks.setRows(std::move(rows));
        s.m_trackCount = s.m_tracks.rowCount();
        s.rebuildOnDeviceKeys();
    }
    static QVariantMap keys(DeviceService &s) { return s.m_onDeviceKeys; }
    static void rebuild(DeviceService &s) { s.rebuildOnDeviceKeys(); }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("QueueScaleDeviceFixture");
    app.setApplicationName("QueueScaleDevice");
    const auto root = qEnvironmentVariable("QUEUE_SCALE_DEVICE_ROOT");
    if (!root.startsWith("/tmp/zuuned-queue-scale-device-")
        || !QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).startsWith(root + '/')) return 2;
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *message) {
        ++checks; failures += !ok; printf("%s %s\n", ok ? "PASS" : "FAIL", message);
    };

    auto s = DeviceSpokenTestAccess::create();
    DeviceSpokenTestAccess::connect(*s);
    QVector<TrackRow> rows;
    for (int i = 0; i < 5000; ++i) {
        TrackRow row;
        row.itemId = quint32(1000 + i);
        row.title = QStringLiteral("Song %1").arg(i % 4000);   // repeats: shared keys
        row.artist = QStringLiteral("Artist %1").arg(i % 50);
        row.album = QStringLiteral("Album %1").arg(i % 300);
        row.trackNumber = 1 + i % 12;
        row.discNumber = 1 + (i % 7 == 0);
        row.trackNumberReliable = i % 3 != 0;
        rows.append(row);
    }
    DeviceSpokenTestAccess::tracks(*s, rows);

    int state = 0, music = 0, storage = 0, videos = 0, photos = 0;
    QObject::connect(s.get(), &DeviceService::stateChanged, &app, [&] { ++state; });
    QObject::connect(s.get(), &DeviceService::musicLibraryChanged, &app, [&] { ++music; });
    QObject::connect(s.get(), &DeviceService::storageChanged, &app, [&] { ++storage; });
    QObject::connect(s.get(), &DeviceService::videosListChanged, &app, [&] { ++videos; });
    QObject::connect(s.get(), &DeviceService::photosListChanged, &app, [&] { ++photos; });

    // What MusicPage's album badge binding depends on.
    // Each evaluation appends to a log array (in place: no dependency loop).
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("device", s.get());
    QQmlComponent component(&engine);
    component.setData(R"qml(
        import QtQml
        QtObject {
            property var badgeLog: []
            property var videoLog: []
            property bool albumBadge: { void device.musicIdentityRevision; void device.connected; badgeLog.push(1); return true }
            property int videoCount: { videoLog.push(1); return device.videosList.length }
        }
    )qml", QUrl());
    std::unique_ptr<QObject> bindings(component.create());
    if (!bindings) { fprintf(stderr, "%s\n", qPrintable(component.errorString())); return 2; }
    const auto evaluations = [&](const char *log) { return bindings->property(log).toList().size(); };
    const auto badgeBefore = evaluations("badgeLog"), videoBefore = evaluations("videoLog");

    const quint64 revision = s->musicIdentityRevision();
    s->noteSyncedTrack("New song", "Artist 1", "Album 1", 99999, 1, 5, 200000);
    s->noteBytesWritten(5'000'000);
    check(music == 1 && state == 0, "a synced song is one music-library notification, no stateChanged");
    check(storage == 1 && videos == 0 && photos == 0,
          "its bytes notify storage only; videos and photos are untouched");
    check(evaluations("badgeLog") == badgeBefore + 1, "the album badge binding runs once per synced song");
    check(evaluations("videoLog") == videoBefore, "the device video list binding does not run for a song");
    check(s->musicIdentityRevision() == revision + 1 && s->trackCount() == 5001
          && s->hasDeviceTrack({{"title", "New song"}, {"artist", "Artist 1"}, {"album", "Album 1"},
                               {"discNumber", 1}, {"trackNumber", 5}}),
          "the synced song is on-device at once");

    // Incremental keys equal a full rebuild, including songs that make an
    // existing key ambiguous (same artist/album/title, another disc).
    for (int i = 0; i < 300; ++i) {
        s->noteSyncedTrack(QStringLiteral("Song %1").arg(i * 7 % 4000), QStringLiteral("Artist %1").arg(i % 50),
                           QStringLiteral("Album %1").arg(i * 7 % 300), quint32(200000 + i), 1 + i % 3, 1 + i % 12, 1000);
    }
    const auto incremental = DeviceSpokenTestAccess::keys(*s);
    DeviceSpokenTestAccess::rebuild(*s);
    check(incremental == DeviceSpokenTestAccess::keys(*s) && !incremental.isEmpty(),
          "incremental on-device keys equal a full rebuild");

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 1000; ++i)
        s->noteSyncedTrack(QStringLiteral("Bulk %1").arg(i), "Artist 2", "Album 2", quint32(300000 + i), 1, 1, 1000);
    const double perSong = timer.nsecsElapsed() / 1e6 / 1000;
    // For comparison: what each song used to cost (a snapshot of every
    // device track as maps, identities built from them, a full rebuild).
    timer.start();
    for (int i = 0; i < 5; ++i) {
        for (const auto &row : s->deviceTrackRows()) (void)MusicIdentity::fromMap(row.toMap());
        DeviceSpokenTestAccess::rebuild(*s);
    }
    const double fullRebuild = timer.nsecsElapsed() / 1e6 / 5;
    printf("timing: %.3f ms per synced song with a 6300-song device library (snapshot + full rebuild: %.1f ms)\n",
           perSong, fullRebuild);
    check(perSong < 1.0, "noting a synced song stays well under a millisecond");

    printf("%s %d device notification checks\n", failures ? "FAIL" : "PASS", checks);
    return failures ? 1 : 0;
}

