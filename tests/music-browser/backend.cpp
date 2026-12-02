// Music browser at scale (2026-11-15): the native Songs model and lookups
// give MusicPage's JavaScript results, a scan publishes a few coalesced
// refreshes instead of one per 64 songs, and a stopped video matcher
// writes nothing. Real app objects, disposable profile, no network.
#include "LibraryService.h"
#include "library/ArtworkHttp.h"
#include "library/LibraryDb.h"
#include "library/LocalTrackModel.h"
#include "library/SongListModel.h"
#include "library/VideoMatcher.h"

#include <QCollator>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLocale>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>

static int failed = 0;
static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failed;
}

static LibTrack track(qint64 id, QString title, QString artist, QString albumartist, QString album,
                      QString genre, int durationMs) {
    LibTrack t;
    t.id = id;
    t.filepath = QStringLiteral("/music/%1.mp3").arg(id);
    t.title = title; t.artist = artist; t.albumartist = albumartist; t.album = album;
    t.genre = genre; t.durationMs = durationMs; t.trackNumber = int(id % 20);
    return t;
}

// MusicPage's computeSongs + applyLetter, written out directly: filter on
// title/artist/album ignoring case, stable sort comparing through the
// collator, letter of the sort field ("#" for non-letters and empty).
static QVector<qint64> reference(const QVector<LibTrack> &rows, const QString &q, const QString &field,
                                 bool ascending, const QString &letter) {
    QVector<LibTrack> out;
    for (const auto &t : rows)
        if (q.isEmpty() || t.title.contains(q, Qt::CaseInsensitive) || t.artist.contains(q, Qt::CaseInsensitive)
            || t.album.contains(q, Qt::CaseInsensitive)) out.append(t);
    QCollator collator{QLocale()};
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    auto value = [&](const LibTrack &t, const QString &f) {
        return f == "artist" ? t.artist : f == "album" ? t.album : t.title;
    };
    std::stable_sort(out.begin(), out.end(), [&](const LibTrack &a, const LibTrack &b) {
        const int c = field == "duration" ? (a.durationMs < b.durationMs ? -1 : a.durationMs > b.durationMs)
                                          : collator.compare(value(a, field), value(b, field));
        return ascending ? c < 0 : c > 0;
    });
    QVector<qint64> ids;
    const QString key = field == "duration" ? "title" : field;
    for (const auto &t : out) {
        const QString v = value(t, key);
        const QChar c = v.isEmpty() ? QChar() : v.at(0).toLower();
        const QString l = (c >= QLatin1Char('a') && c <= QLatin1Char('z')) ? QString(c) : QStringLiteral("#");
        if (letter.isEmpty() || l == letter) ids.append(t.id);
    }
    return ids;
}

static QVector<qint64> shownIds(const SongListModel &model) {
    QVector<qint64> ids;
    for (const auto &row : model.items()) ids.append(row.toMap().value("libraryId").toLongLong());
    return ids;
}

static bool writeWave(const QString &path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream out(&file); out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4); out << quint32(196);
    out.writeRawData("WAVEfmt ", 8); out << quint32(16) << quint16(1) << quint16(1);
    out << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4); out << quint32(160);
    // Distinct audio per file: identical audio would fold into verified copies.
    QByteArray samples(160, '\0');
    const QByteArray stamp = path.toUtf8();
    for (int i = 0; i < samples.size(); ++i) samples[i] = stamp.at(stamp.size() - 1 - i % qMin<int>(40, stamp.size()));
    out.writeRawData(samples.constData(), samples.size());
    return out.status() == QDataStream::Ok;
}

static void modelChecks() {
    // Equal values ("Alpha" twice, "Beta"/"beta") keep library order both ways.
    QVector<LibTrack> rows{
        track(1, "bravo", "Zed", "", "Alpha", "Rock", 3000),
        track(2, "Alpha", "Ann", "", "Beta", "Rock", 1000),
        track(3, "charlie", "Ann", "Various Artists", "Mix", "Pop", 5000),
        track(4, "Échelon", "bob", "", "Gamma", "", 2000),
        track(5, "", "Zed", "", "", "Jazz", 4000),
        track(6, "9 Lives", "Cat", "", "Alpha", "Pop", 1500),
        track(7, "beta blues", "ann", "", "beta", "Rock", 2500),
        track(8, "Delta", "Dee", "Ann", "Solo", "Rock", 3500),
    };
    LocalTrackModel tracks;
    tracks.setRows(rows);
    SongListModel songs;
    songs.setSource(&tracks);
    struct Case { const char *q, *field; bool asc; const char *letter; };
    const Case cases[] = {
        {"", "title", true, ""}, {"", "title", false, ""}, {"", "artist", true, ""},
        {"", "album", false, ""}, {"", "duration", true, ""}, {"", "duration", false, ""},
        {"b", "title", true, ""}, {"ANN", "artist", true, ""}, {"", "title", true, "b"},
        {"", "title", true, "#"}, {"", "duration", true, "#"}, {"a", "album", true, "a"},
    };
    bool same = true;
    for (const auto &c : cases) {
        songs.setSearch(c.q); songs.setSortField(c.field); songs.setSortAscending(c.asc); songs.setLetter(c.letter);
        const auto want = reference(tracks.displayRows(), c.q, c.field, c.asc, c.letter);
        if (shownIds(songs) != want || songs.count() != want.size()) {
            same = false;
            printf("  mismatch q=%s field=%s asc=%d letter=%s\n", c.q, c.field, c.asc, c.letter);
        }
    }
    check(same, "Songs: search, every sort field both ways and the letter filter match MusicPage's JavaScript");
    songs.setSearch(""); songs.setSortField("title"); songs.setSortAscending(true); songs.setLetter("");
    check(songs.availableLetters() == QStringList({"a", "b", "c", "d", "#"}),
          "Songs: letters offered are those of the sort field, '#' for digits and accents, none for empty");
    songs.setLetter("b");
    check(songs.availableLetters() == QStringList({"a", "b", "c", "d", "#"}) && songs.count() == 2,
          "Songs: the letter filter narrows the rows but keeps every letter offered");
    songs.setLetter("");
    const QVariant first = songs.get(0);
    check(first.toMap().value("libraryId").toLongLong() == 5 && first.toMap().contains("filepath")
          && songs.data(songs.index(1), Qt::UserRole + 1).toMap().value("title") == "9 Lives",
          "Songs: rows carry the rowsSnapshot keys through the model's one role");

    rows.append(track(9, "Aardvark", "New", "", "Zoo", "Rock", 100));
    tracks.setRows(rows);
    check(songs.count() == 9 && shownIds(songs).at(2) == 9, "Songs: a library refresh recomputes the list");

    auto ids = [](const QVariantList &list) {
        QVector<qint64> out;
        for (const auto &v : list) out.append(v.toMap().value("libraryId").toLongLong());
        return out;
    };
    check(ids(tracks.artistRows("Ann")) == QVector<qint64>({2, 3, 8}),
          "Lookups: an artist's songs are those it owns or performs, in library order");
    check(ids(tracks.artistRows("Various Artists")) == QVector<qint64>({3})
          && ids(tracks.artistRows("Unknown Artist")).isEmpty(),
          "Lookups: an album artist owns its album's songs");
    check(ids(tracks.genreRows("Rock")) == QVector<qint64>({1, 2, 7, 8, 9}) && ids(tracks.genreRows("")) == QVector<qint64>({4}),
          "Lookups: a genre's songs, the empty genre included");
    check(ids(tracks.albumRows("BETA", "ann")) == QVector<qint64>({2, 7}) && ids(tracks.albumRows("Unknown Album", "Zed")) == QVector<qint64>({5}),
          "Lookups: an album's songs match owner and title ignoring case, 'Unknown Album' for none");
    const auto refs = tracks.genreAlbumRefs("Rock", 2);
    check(refs.size() == 2 && refs.at(0).toMap().value("album") == "Alpha" && refs.at(1).toMap().value("album") == "Beta",
          "Lookups: a genre tile shows its first distinct albums");
    check(!tracks.rowById(404).isValid() && tracks.rowById(7).toMap().value("title") == "beta blues"
          && ids(tracks.rowsByIds({8, 404, 1})) == QVector<qint64>({8, 1}),
          "Lookups: rows by ID, absent IDs skipped");
}

static void scanChecks(const QString &root) {
    // Enough songs for many 64-song chunks in a scan of a few seconds.
    const int songs = 4800;
    for (int i = 0; i < songs; ++i)
        if (!writeWave(root + QStringLiteral("/music/Artist %1/Album %2/Song %3.wav").arg(i / 160).arg(i / 16).arg(i))) {
            check(false, "write the scan fixture");
            return;
        }
    LibraryService service;
    int refreshes = 0, published = -1;
    bool listsReadyAtEnd = false;
    QObject::connect(&service, &LibraryService::libraryChanged, [&] { ++refreshes; });
    QEventLoop loop;
    QTimer timeout; timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    bool started = false;
    QObject::connect(&service, &LibraryService::scanChanged, &loop, [&] {
        if (service.scanning()) { started = true; return; }
        if (!started) return;
        published = service.trackCount();
        listsReadyAtEnd = published == songs && service.albumsList().size() == songs / 16
            && service.hasLocalTrack("Artist 9", "Album 99", "Song 1599");
        loop.quit();
    });
    timeout.start(90000);
    QElapsedTimer clock; clock.start();
    service.addWatchFolder(root + QStringLiteral("/music"), QStringLiteral("music"));
    loop.exec();
    printf("  scan of %d songs: %lld ms, %d library refreshes (one per chunk would be %d)\n",
           songs, clock.elapsed(), refreshes, songs / 64);
    check(listsReadyAtEnd, "Scan: 'scanning' turns false only once every song and album is published");
    check(refreshes > 0 && refreshes <= 3 + int(clock.elapsed() / 1000) && refreshes < songs / 64 / 4,
          "Scan: refreshes are merged and spaced (at most about one a second while scanning)");
}

static void busyWriterChecks(const QString &root) {
    // Another connection mid-write (the video probes, the matcher): the
    // scanner's transaction waits for it instead of failing, so no song is
    // silently left out of an import.
    const QString path = root + QStringLiteral("/busy.db");
    { LibraryDb db; if (!db.open(path)) { check(false, "open the busy fixture"); return; } }
    LibraryDb db;
    db.open(path);   // opening stamps the schema version: a write of its own
    std::atomic<bool> holding{false}, gaveUp{false};
    std::thread other([&] {
        LibraryDb writer;
        if (!writer.open(path) || !writer.begin()) { gaveUp = true; return; }
        holding = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        writer.commit();
    });
    while (!holding && !gaveUp) std::this_thread::yield();
    QElapsedTimer clock; clock.start();
    const bool began = db.begin();
    LibTrack t = track(1, "Waited", "Artist", "", "Album", "Rock", 1000);
    t.id = -1;
    const bool saved = began && db.upsertTrack(t) && db.commit();
    other.join();
    if (!saved || clock.elapsed() < 300)
        printf("  began=%d saved=%d waited=%lld ms error=%s\n", began, saved, clock.elapsed(), qPrintable(db.lastError()));
    check(!gaveUp && saved && clock.elapsed() >= 300 && db.allTracks().size() == 1,
          "Database: a write waits for another connection's transaction instead of failing");
}

static void matcherChecks(const QString &root) {
    const QString path = root + QStringLiteral("/matcher.db");
    qint64 id = -1;
    {
        LibraryDb db;
        if (!db.open(path)) { check(false, "open the matcher fixture"); return; }
        LibVideo v;
        v.filepath = root + QStringLiteral("/videos/Some Movie (2001).mkv");
        v.filename = QStringLiteral("Some Movie (2001).mkv");
        v.filesize = 1000; v.category = QStringLiteral("movie");
        db.insertVideo(v);
        for (const auto &row : db.allVideos()) id = row.id;
    }
    VideoMatcher matcher(path);
    int finished = 0;
    QObject::connect(&matcher, &VideoMatcher::matchBatchFinished, [&] { ++finished; });
    matcher.requestStop();
    LibVideo video;
    {
        LibraryDb db; db.open(path);
        for (const auto &row : db.allVideos()) if (row.id == id) video = row;
    }
    QElapsedTimer clock; clock.start();
    matcher.matchBatch({video, video, video}, QStringLiteral("tmdb"));
    LibraryDb db; db.open(path);
    int attempts = -1; qint64 last = -1;
    for (const auto &row : db.allVideos()) if (row.id == id) { attempts = row.lookupAttempts; last = row.lastLookupAt; }
    check(finished == 1 && attempts == 0 && last == 0 && clock.elapsed() < 2000,
          "Matcher: a stopped batch ends at once and records no lookup attempt");
}

int main(int argc, char **argv) {
    // As in the app's main: hold Qt's OpenSSL provider for the whole run, or
    // a worker's temporary hash can unload it while another uses it.
    QCryptographicHash cryptoProviderLifetime(QCryptographicHash::Sha256);
    if (cryptoProviderLifetime.result().size() != 32) return 2;
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("ZuunedMusicBrowserFixture"));
    app.setApplicationName(QStringLiteral("MusicBrowser"));
    const QString root = qEnvironmentVariable("MUSIC_BROWSER_ROOT");
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!root.startsWith(QLatin1String("/tmp/zuuned-music-browser-")) || !data.startsWith(root + QLatin1Char('/')))
        return 2;
    QDir().mkpath(data);
    // No provider lookups for the fixture's invented albums: artwork HTTP
    // refuses every request from the start (the app does this at quit).
    ArtworkHttp::beginShutdown();
    modelChecks();
    busyWriterChecks(root);
    matcherChecks(root);
    scanChecks(root);
    QThreadPool::globalInstance()->waitForDone();
    printf("Music browser: %s (%d failures)\n", failed ? "FAILED" : "ALL PASS", failed);
    return failed ? 1 : 0;
}
