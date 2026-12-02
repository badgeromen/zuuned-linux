// Season/episode names with a separator ("S02 E11") and the one-time re-read
// of video names stored under the old rules. Real scanner, LibraryDb,
// VideoNaming and libzune decoder; temporary files only, no network.
#include "library/LibraryDb.h"
#include "library/LibraryScanner.h"
#include "library/VideoNaming.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <sqlite3.h>
#include <cstdio>

// libzune's util.c is linked on its own here. Its public calls clear the
// thread-local error on entry; that buffer lives in device.c, not linked.
extern "C" void zune_clear_error(void) {}

static int checks, failures;
static void check(bool ok, const char *name) {
    ++checks;
    if (!ok) { ++failures; printf("FAIL: %s\n", name); }
}

static bool sql(const QString &path, const QString &query) {
    sqlite3 *db = nullptr;
    char *error = nullptr;
    bool ok = sqlite3_open(path.toUtf8().constData(), &db) == SQLITE_OK
        && sqlite3_exec(db, query.toUtf8().constData(), nullptr, nullptr, &error) == SQLITE_OK;
    if (!ok) fprintf(stderr, "SQL failed: %s\n", error ? error : sqlite3_errmsg(db));
    sqlite3_free(error);
    sqlite3_close(db);
    return ok;
}

// "season|episode|episode_title|description|tmdb_cached|lookup_attempts|tmdb_id"
static QString row(const QString &path, const QString &file) {
    sqlite3 *db = nullptr;
    sqlite3_stmt *st = nullptr;
    QString out;
    if (sqlite3_open(path.toUtf8().constData(), &db) == SQLITE_OK
        && sqlite3_prepare_v2(db, "SELECT season||'|'||episode||'|'||episode_title||'|'||description"
                                  "||'|'||tmdb_cached||'|'||lookup_attempts||'|'||tmdb_id"
                                  " FROM videos WHERE filename=?", -1, &st, nullptr) == SQLITE_OK) {
        const QByteArray name = file.toUtf8();
        sqlite3_bind_text(st, 1, name.constData(), name.size(), SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW)
            out = QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(st, 0)));
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return out;
}

static void parsing() {
    using VideoNaming::parseIdentity;
    const auto second = parseIdentity("/anime/Show/Season 2/S02 E11 - Title (Pt. 1).mp4", "anime");
    check(second.category == "tv" && second.series == "Show" && second.season == 2 && second.episode == 11,
          "\"S02 E11\" in an anime folder is season 2, episode 11");
    const auto fifth = parseIdentity("/tv/Show/Season 5/S05 E52 - Title.mp4", "tv");
    check(fifth.season == 5 && fifth.episode == 52, "\"S05 E52\" is season 5, episode 52");
    const auto dotted = parseIdentity("/tv/Show/Show.S03.E04.720p.mkv", "tv");
    check(dotted.season == 3 && dotted.episode == 4, "\"S03.E04\" is season 3, episode 4");
    const auto first = parseIdentity("/tv/Show/Season 1/S01E05 - Title.mkv", "tv");
    check(first.season == 1 && first.episode == 5, "\"S01E05\" is unchanged");
    check(VideoNaming::namesSeason("Show.S01e26.The.Title.mkv") && VideoNaming::namesSeason("S00E06.Special.mkv")
          && VideoNaming::namesSeason("Show - S1-E01 - Title.mkv") && VideoNaming::namesSeason("S02 E11 - Title.mp4"),
          "names with a season are never absolute episode numbers");
    check(!VideoNaming::namesSeason("[Group] Show - 27 - Title [1080p].mkv")
          && !VideoNaming::namesSeason("Show - 1043.mkv") && !VideoNaming::namesSeason("Show Episode 12.mkv")
          && !VideoNaming::namesSeason("Mass Effect S3 Edition.mkv"),
          "absolute and episode-only names can still be mapped to TMDB seasons");
    const QString title = VideoNaming::cleanFilenameForSearch("Show S02 E03 1080p.mkv");
    check(!title.contains("S02", Qt::CaseInsensitive) && !title.contains("E03", Qt::CaseInsensitive),
          "search titles drop a separated \"S02 E03\"");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("ZuunedVideoNamesTest");
    app.setApplicationName("Isolated");
    parsing();

    QTemporaryDir fixture("/tmp/zuuned-video-names.XXXXXX");
    if (!fixture.isValid()) return 2;
    const QString root = fixture.path() + "/anime", path = fixture.path() + "/library.db";
    auto video = [&](const QString &relative) {
        const QString file = root + "/" + relative;
        QDir().mkpath(QFileInfo(file).absolutePath());
        QFile out(file);
        // Sparse: above the 5 MB tv/anime floor without writing it.
        if (!out.open(QIODevice::WriteOnly) || !out.resize(6 * 1024 * 1024)) qFatal("fixture write failed");
    };
    video("Show/Season 1/S01 E01 - Pilot.mp4");
    video("Show/Season 2/S02 E11 - Title (Pt. 1).mp4");
    video("Show/Season 3/S03 E04 - Edited.mp4");
    {
        LibraryDb db;
        if (!db.open(path) || !db.addWatchFolder(root, "anime")) return 2;
    }
    LibraryScanner scanner;
    scanner.setDbPath(path);
    scanner.scan();
    check(row(path, "S02 E11 - Title (Pt. 1).mp4").startsWith("2|11|"), "a new scan stores season 2");

    // The rows as the old rules left them: every season stored as season 1,
    // with season 1's TMDB details, already looked up.
    const QString old = "UPDATE videos SET season=1, tmdb_cached=1, lookup_attempts=3, tmdb_id=902,"
                        " episode_title='Old', description='Old'";
    check(sql(path, old + " WHERE filename LIKE 'S0%'")
          && sql(path, "UPDATE videos SET season=7, user_edited=1 WHERE filename LIKE 'S03%'")
          && sql(path, "INSERT INTO videos(filepath, filename, category, series, season, episode,"
                       " tmdb_cached, episode_title) VALUES('" + root + "/Show/Season 4/S04 E02 - Offline.mp4',"
                       " 'S04 E02 - Offline.mp4', 'tv', 'Show', 1, 2, 1, 'Old')")
          && sql(path, "INSERT INTO videos(filepath, filename, category, series, season, episode,"
                       " tmdb_cached, episode_title) VALUES('/elsewhere/S05 E06 - Outside.mp4',"
                       " 'S05 E06 - Outside.mp4', 'tv', 'Show', 1, 6, 1, 'Old')")
          && sql(path, "DELETE FROM sync_state WHERE key='video_names_v2'"),
          "rows set up as the old rules stored them");

    scanner.scan();
    check(row(path, "S02 E11 - Title (Pt. 1).mp4") == "2|11|||0|0|902",
          "an unchanged file is read again once: season 2, old details cleared, queued, show kept");
    check(row(path, "S01 E01 - Pilot.mp4") == "1|1|Old|Old|1|3|902",
          "a row whose numbers did not change keeps its details and is not looked up again");
    check(row(path, "S03 E04 - Edited.mp4").startsWith("7|4|"), "a user's edit is never re-read");
    check(row(path, "S04 E02 - Offline.mp4").startsWith("4|2|||0|"),
          "a stored video whose file is offline is read again from its path");
    check(row(path, "S05 E06 - Outside.mp4").startsWith("1|6|Old|"),
          "a video under no watch folder is left as it is");
    {
        LibraryDb db;
        check(db.open(path) && db.hasSyncMarker("video_names_v2"), "the re-read is recorded");
    }

    // Once only: an unchanged file is not read again.
    check(sql(path, "UPDATE videos SET season=1 WHERE filename LIKE 'S02%'"), "row reset");
    scanner.scan();
    check(row(path, "S02 E11 - Title (Pt. 1).mp4").startsWith("1|11|"),
          "the next scan does not read unchanged files again");

    // A changed file is read again as before, and now queued for new details.
    check(sql(path, old + ", season=4 WHERE filename LIKE 'S01%'"), "row moved");
    const QString pilot = root + "/Show/Season 1/S01 E01 - Pilot.mp4";
    QFile touched(pilot);
    check(touched.open(QIODevice::ReadWrite)
          && touched.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime),
          "file modified");
    touched.close();
    scanner.scan();
    check(row(path, "S01 E01 - Pilot.mp4") == "1|1|||0|0|902",
          "a changed file is read again and its old details cleared");

    // Every matched episode is looked up once more (video_episode_lookup_v1):
    // its details stay until the lookup replaces them.
    check(sql(path, "UPDATE videos SET tmdb_cached=1, lookup_attempts=5, tmdb_id=902,"
                    " episode_title='Kept', description='Kept' WHERE filename LIKE 'S0%'")
          && sql(path, "UPDATE videos SET tmdb_id=0 WHERE filename LIKE 'S04%'")
          && sql(path, "DELETE FROM sync_state WHERE key='video_episode_lookup_v1'"),
          "matched episodes set up as already looked up");
    scanner.scan();
    check(row(path, "S01 E01 - Pilot.mp4") == "1|1|Kept|Kept|0|0|902",
          "a matched episode is queued again and keeps its details meanwhile");
    check(row(path, "S03 E04 - Edited.mp4") == "7|4|Kept|Kept|1|5|902",
          "a user's edit is never queued again");
    check(row(path, "S04 E02 - Offline.mp4") == "4|2|Kept|Kept|1|5|0",
          "a video matched to no show is not queued again");
    {
        LibraryDb db;
        check(db.open(path) && db.hasSyncMarker("video_episode_lookup_v1"), "the new lookup is recorded");
    }
    check(sql(path, "UPDATE videos SET tmdb_cached=1 WHERE filename LIKE 'S01%'"), "looked up again");
    scanner.scan();
    check(row(path, "S01 E01 - Pilot.mp4").endsWith("|1|0|902"), "the next scan queues nothing again");

    printf("Video names: %d checks, %d failures; no network\n", checks, failures);
    return failures ? 1 : 0;
}
