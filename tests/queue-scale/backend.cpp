// Queue scale gate: order/dedup parity with the pre-index rules, timing of
// 5000-row adds and restores, view notifications and the panel's display
// model. No app services, library, device or USB.
#include "QueueDisplayModel.h"
#include "SyncQueueModel.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <cstdio>
#include <functional>

namespace {
int checks = 0, failures = 0;
void check(bool ok, const char *what) {
    ++checks;
    if (!ok) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", what);
    }
}

// The queue rules before indexing, verbatim (order and duplicate checks).
struct Reference {
    QVector<SyncQueueEntry> entries;
    int serial = 0;
    void insertGrouped(SyncQueueEntry e) {
        e.entryId = QStringLiteral("ref-%1").arg(++serial);   // singles group by id
        const QString key = SyncQueueModel::groupKeyFor(e);
        int at = entries.size();
        for (int i = entries.size() - 1; i >= 0; i--) {
            if (SyncQueueModel::groupKeyFor(entries[i]) == key) { at = i + 1; break; }
        }
        if (e.type == QLatin1String("track") && !e.album.isEmpty()) {
            for (int i = 0; i < at; ++i) {
                const auto &other = entries[i];
                if (SyncQueueModel::groupKeyFor(other) != key) continue;
                const int disc = e.discNumber > 0 ? e.discNumber : 1;
                const int otherDisc = other.discNumber > 0 ? other.discNumber : 1;
                if (disc < otherDisc || (disc == otherDisc && e.trackNumber > 0
                    && other.trackNumber > 0 && e.trackNumber < other.trackNumber)) { at = i; break; }
            }
        }
        entries.insert(at, e);
    }
    bool addTrack(const QString &filepath, const QString &title, const QString &artist,
                  const QString &albumartist, const QString &album, int trackNumber,
                  qint64 libraryId, int discNumber) {
        if (filepath.isEmpty()) return false;
        for (const SyncQueueEntry &e : std::as_const(entries)) {
            if (libraryId >= 0 && e.type == QStringLiteral("track") && e.libraryId == libraryId) return false;
            if (e.filepath == filepath) return false;
            if (e.type == QStringLiteral("track") && !title.isEmpty() && !artist.isEmpty()
                && (libraryId < 0 || e.libraryId < 0) && e.album == album && e.discNumber == discNumber
                && e.trackNumber == trackNumber && e.title == title && e.artist == artist) return false;
        }
        SyncQueueEntry e;
        e.type = "track"; e.filepath = filepath; e.title = title; e.artist = artist;
        e.albumartist = albumartist.isEmpty() ? artist : albumartist; e.album = album;
        e.trackNumber = trackNumber; e.discNumber = qMax(0, discNumber); e.libraryId = libraryId;
        insertGrouped(e);
        return true;
    }
    bool addVideo(const QString &filepath, const QString &series, int season, int episode) {
        for (const auto &e : std::as_const(entries)) if (e.filepath == filepath) return false;
        SyncQueueEntry e;
        e.type = "video"; e.filepath = filepath; e.videoSeries = series;
        e.videoSeason = season; e.videoEpisode = episode;
        insertGrouped(e);
        return true;
    }
    bool addPhoto(const QString &filepath, const QString &album) {
        for (const auto &e : std::as_const(entries)) if (e.filepath == filepath) return false;
        SyncQueueEntry e;
        e.type = "photo"; e.filepath = filepath; e.album = album;
        insertGrouped(e);
        return true;
    }
};

QStringList order(const QVector<SyncQueueEntry> &entries) {
    QStringList out;
    for (const auto &e : entries) out << e.type + '|' + e.filepath;
    return out;
}

// What QueueEntryView shows, from the queue alone.
QStringList expectedListing(const SyncQueueModel &queue, const QSet<QString> &expanded) {
    QHash<QString, int> count;
    QHash<QString, QString> first;
    const auto entries = queue.entries();
    for (const auto &e : entries) {
        const QString key = SyncQueueModel::groupKeyFor(e);
        if (!count.contains(key)) first.insert(key, e.entryId);
        ++count[key];
    }
    QStringList out;
    for (int i = 0; i < entries.size(); ++i) {
        const auto &e = entries[i];
        const QString key = SyncQueueModel::groupKeyFor(e);
        const QString status = queue.statusAt(i);
        const bool grouped = count.value(key) >= 2;
        const bool inFlight = status == "preparing" || status == "transcoding"
            || status == "syncing" || status == "removing";
        const bool header = grouped && first.value(key) == e.entryId;
        const bool row = e.type == "podcast-removal" || !grouped || expanded.contains(key) || inFlight;
        if (header || row) out << e.entryId;
    }
    return out;
}

QStringList listing(const QueueDisplayModel &display) {
    QStringList out;
    for (int i = 0; i < display.rowCount(); ++i)
        out << display.data(display.index(i), SyncQueueModel::EntryIdRole).toString();
    return out;
}

QVariantMap expandedMap(const QSet<QString> &keys) {
    QVariantMap out;
    for (const auto &k : keys) out.insert(k, true);
    return out;
}

// 5000 songs in 400 albums, in album/track order like a library drag.
struct Song { QString path, title, artist, album; int track; };
QVector<Song> library(int songs, int albums) {
    QVector<Song> out;
    for (int i = 0; i < songs; ++i) {
        const int album = i * albums / songs;
        out.append({QStringLiteral("/music/a%1/t%2.flac").arg(album).arg(i),
                    QStringLiteral("Song %1").arg(i), QStringLiteral("Artist %1").arg(album % 37),
                    QStringLiteral("Album %1").arg(album), 1 + i % 13});
    }
    return out;
}

void addSongs(SyncQueueModel &queue, const QVector<Song> &songs, bool batch) {
    if (batch) queue.beginBatch();
    for (int i = 0; i < songs.size(); ++i) {
        const auto &s = songs[i];
        queue.addTrack(s.path, s.title, s.artist, QString(), s.album, "Genre", s.track, 1000, i, 4000000, 1, 2001);
    }
    if (batch) queue.endBatch();
}

double ms(const QElapsedTimer &t) { return t.nsecsElapsed() / 1e6; }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto songs = library(5000, 400);

    // ── Order and duplicate checks match the pre-index rules ──
    for (quint32 seed : {7u, 11u, 1234u}) {
        QRandomGenerator rng(seed);
        SyncQueueModel queue;
        QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::Fatal);
        Reference ref;
        bool same = true, sameResults = true;
        for (int op = 0; op < 1500 && same; ++op) {
            const int kind = rng.bounded(100);
            const bool batch = rng.bounded(4) == 0;
            if (batch) queue.beginBatch();
            const int n = batch ? 1 + rng.bounded(30) : 1;
            for (int k = 0; k < n; ++k) {
                if (kind < 70) {
                    const int album = rng.bounded(25);
                    const QString path = QStringLiteral("/m/%1").arg(rng.bounded(900));
                    const QString title = QStringLiteral("t%1").arg(rng.bounded(40));
                    const QString artist = rng.bounded(10) ? QStringLiteral("ar%1").arg(rng.bounded(5)) : QString();
                    const QString albumartist = rng.bounded(3) ? QString() : QStringLiteral("aa%1").arg(album % 4);
                    const QString albumName = album < 3 ? QString() : QStringLiteral("al%1").arg(album);
                    const int track = rng.bounded(12), disc = int(rng.bounded(4)) - (rng.bounded(20) ? 0 : 1);
                    const qint64 libraryId = rng.bounded(3) ? qint64(rng.bounded(700)) : -1;
                    const bool added = !queue.addTrack(path, title, artist, albumartist, albumName, "g",
                                                       track, 1000, libraryId, 10, disc, 0).isEmpty();
                    sameResults &= added == ref.addTrack(path, title, artist, albumartist, albumName,
                                                         track, libraryId, disc);
                } else if (kind < 85) {
                    const QString path = QStringLiteral("/v/%1").arg(rng.bounded(300));
                    const QString series = rng.bounded(4) ? QStringLiteral("s%1").arg(rng.bounded(6)) : QString();
                    const int season = rng.bounded(3), episode = rng.bounded(5);
                    const bool added = !queue.addVideo(path, QString(), QString(), QString(), series,
                                                       season, episode, "tv", -1, 10).isEmpty();
                    sameResults &= added == ref.addVideo(path, series, season, episode);
                } else if (kind < 93) {
                    const QString path = QStringLiteral("/p/%1").arg(rng.bounded(300));
                    const QString album = rng.bounded(3) ? QStringLiteral("pa%1").arg(rng.bounded(4)) : QString();
                    const bool added = !queue.addPhoto(path, QString(), album, -1, 10).isEmpty();
                    sameResults &= added == ref.addPhoto(path, album);
                } else if (!ref.entries.isEmpty()) {
                    const int i = rng.bounded(int(ref.entries.size()));
                    if (kind < 97) {
                        queue.removeEntry(queue.entries().at(i).entryId);
                        ref.entries.removeAt(i);
                    } else {
                        // Same rows on both sides (single entries key by their own ids).
                        const auto entries = queue.entries();
                        const QString key = SyncQueueModel::groupKeyFor(entries.at(i));
                        for (int r = entries.size() - 1; r >= 0; --r)
                            if (SyncQueueModel::groupKeyFor(entries.at(r)) == key) ref.entries.removeAt(r);
                        queue.removeGroup(key);
                    }
                }
            }
            if (batch) queue.endBatch();
            same = order(queue.entries()) == order(ref.entries) && queue.rowCount() == ref.entries.size();
            if (!same && qEnvironmentVariableIsSet("QUEUE_SCALE_DEBUG")) {
                const auto a = order(queue.entries()), b = order(ref.entries);
                fprintf(stderr, "seed %u op %d kind %d batch %d sizes %lld/%lld rows %d\n", seed, op, kind, batch,
                        (long long)a.size(), (long long)b.size(), queue.rowCount());
                for (int i = 0; i < qMax(a.size(), b.size()); ++i)
                    if (a.value(i) != b.value(i)) { fprintf(stderr, " %d: %s vs %s\n", i, qPrintable(a.value(i)), qPrintable(b.value(i))); }
            }
        }
        check(same, "random adds/removals keep the exact pre-index queue order");
        check(sameResults, "duplicate checks accept and refuse exactly as before");
    }

    // ── 5000-row adds and restores are fast ──
    {
        QElapsedTimer timer;
        Reference ref;
        timer.start();
        for (int i = 0; i < songs.size(); ++i)
            ref.addTrack(songs[i].path, songs[i].title, songs[i].artist, {}, songs[i].album, songs[i].track, i, 1);
        const double before = ms(timer);

        SyncQueueModel batched;
        QSignalSpy inserted(&batched, &QAbstractItemModel::rowsInserted);
        QSignalSpy reset(&batched, &QAbstractItemModel::modelReset);
        QSignalSpy counted(&batched, &SyncQueueModel::countChanged);
        timer.start();
        addSongs(batched, songs, true);
        const double batchedMs = ms(timer);
        check(batched.count() == 5000 && order(batched.entries()) == order(ref.entries),
              "5000 batched adds land in the same order");
        check(batchedMs < 500, "5000 batched adds take well under a second");
        check(inserted.count() == 1 && reset.count() == 0 && counted.count() == 1
              && inserted.at(0).at(1).toInt() == 0 && inserted.at(0).at(2).toInt() == 4999,
              "a batch of new albums reaches views as one insert of 5000 rows");

        SyncQueueModel single;
        timer.start();
        addSongs(single, songs, false);
        const double singleMs = ms(timer);
        check(singleMs < 500 && single.count() == 5000, "5000 one-by-one adds take well under a second");

        // SyncEngine::restoreQueue: saved entries back, verbatim, in a batch.
        const auto saved = batched.entries();
        SyncQueueModel restored;
        QSignalSpy restoredRows(&restored, &QAbstractItemModel::rowsInserted);
        timer.start();
        restored.beginBatch();
        for (const auto &e : saved) restored.restoreEntry(e);
        restored.endBatch();
        const double restoreMs = ms(timer);
        check(restoreMs < 500 && order(restored.entries()) == order(saved)
              && restored.entries().first().entryId == saved.first().entryId,
              "a 5000-entry restore keeps order and ids and takes well under a second");
        check(restoredRows.count() == 1, "a restore reaches views as one insert");

        timer.start();
        const auto groups = batched.groupSummary();
        const double summaryMs = ms(timer);
        check(groups.size() == 400 && groups.first().toMap().value("count").toInt() == 13
              && groups.first().toMap().value("entryIds").toList().size() == 13,
              "group summary: one per album with every entry id");
        check(summaryMs < 100, "the group summary of 5000 entries is quick");
        const auto firstAlbum = batched.entries().mid(0, 13);
        batched.setStatus(firstAlbum.at(0).entryId, "failed", "Device refused the file");
        for (int i = 1; i < 4; ++i) batched.setStatus(firstAlbum.at(i).entryId, "failed", "not sent: the zune is full");
        const auto stopped = batched.groupInfo(SyncQueueModel::groupKeyFor(firstAlbum.at(0)));
        check(stopped.value("failedCount").toInt() == 4 && stopped.value("notSentCount").toInt() == 3,
              "rows left unsent by an early stop count apart from failures");
        printf("timing: 5000 adds before %.0f ms (reference scan, no views); batched %.1f ms; "
               "one by one %.1f ms; restore %.1f ms; group summary %.1f ms\n",
               before, batchedMs, singleMs, restoreMs, summaryMs);
    }

    // ── View notifications for adds into earlier groups ──
    {
        SyncQueueModel queue;
        QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::Fatal);
        addSongs(queue, songs, true);
        QSignalSpy inserted(&queue, &QAbstractItemModel::rowsInserted);
        QSignalSpy reset(&queue, &QAbstractItemModel::modelReset);
        queue.beginBatch();
        for (int a = 0; a < 3; ++a)
            queue.addTrack(QStringLiteral("/extra/%1").arg(a), "Extra", QStringLiteral("Artist %1").arg(a % 37), {},
                           QStringLiteral("Album %1").arg(a), "g", 1, 1000, -1, 10, 0, 0);
        queue.endBatch();
        check(inserted.count() == 3 && reset.count() == 0, "a few adds into earlier albums insert row by row");
        inserted.clear();
        queue.beginBatch();
        for (int a = 0; a < 400; ++a)
            queue.addTrack(QStringLiteral("/more/%1").arg(a), "More", QStringLiteral("Artist %1").arg(a % 37), {},
                           QStringLiteral("Album %1").arg(a), "g", 1, 1000, -1, 10, 0, 0);
        queue.endBatch();
        check(reset.count() == 1 && inserted.count() == 64 && queue.count() == 5403,
              "many adds into earlier albums become one reset");
        // Status changes inside a batch reach views only for announced rows.
        queue.beginBatch();
        const QString added = queue.addTrack("/late/x", "Late", "Artist", {}, "New album", "g", 1, 1000, -1, 10, 0, 0);
        queue.setStatus(added, "failed", "note");
        queue.setStatus(queue.entries().first().entryId, "failed", "note");
        queue.endBatch();
        check(queue.statusAt(queue.rowOfEntry(added)) == "failed", "a status set inside a batch is kept");

        for (const auto &e : queue.entries()) queue.setStatus(e.entryId, "verified");
        QSignalSpy removed(&queue, &QAbstractItemModel::rowsRemoved);
        queue.removeCompleted();
        check(queue.count() == 0 && removed.count() == 1, "a finished sync leaves the queue in one removal");
    }

    // ── Restore keeps entries of offline folders ──
    {
        QTemporaryDir root;
        const QString base = root.path();
        QDir().mkpath(base + "/Album");
        QDir().mkpath(base + "/offline");        // an unmounted share: an empty mount point
        QDir().mkpath(base + "/emptymount");
        QFile(base + "/Album/kept.flac").open(QIODevice::WriteOnly);
        SyncQueueModel::SourceCheck sources;
        check(!sources.provenGone(base + "/Album/kept.flac"), "an existing file is kept");
        check(sources.provenGone(base + "/Album/deleted.flac"), "a file gone from a present folder is dropped");
        check(!sources.provenGone(base + "/offline/Artist/Album/a.flac"), "a file under an offline mount is kept");
        check(!sources.provenGone(base + "/emptymount/a.flac"), "a file in an empty mount point is kept");
        check(!sources.provenGone(base + "/gone/Album/b.flac"), "a file whose folder is missing is kept");
        check(sources.provenGone(QString()), "an entry without a file is dropped");
    }

    // ── Display model: what the panel draws ──
    {
        SyncQueueModel queue;
        QueueDisplayModel display;
        display.setSource(&queue);
        QAbstractItemModelTester queueTester(&queue, QAbstractItemModelTester::FailureReportingMode::Fatal);
        QAbstractItemModelTester displayTester(&display, QAbstractItemModelTester::FailureReportingMode::Fatal);
        QElapsedTimer timer;
        timer.start();
        addSongs(queue, songs, true);
        const double fillMs = ms(timer);
        check(display.rowCount() == 400, "5000 songs in 400 collapsed albums list 400 rows");
        check(fillMs < 1000, "filling a watched queue takes under a second");
        const auto info = display.data(display.index(0), QueueDisplayModel::GroupInfoRole).toMap();
        check(info.value("count").toInt() == 13 && info.value("kind") == "album"
              && info.value("firstEntryId") == queue.entries().first().entryId, "a header carries its album summary");

        // Read group summaries the way a view does, from inside each
        // notification: the queue's indexes must already be current.
        bool readsCurrent = true;
        const auto readNow = [&](int first, int last) {
            QHash<QString, int> counts;
            for (const auto &e : queue.entries()) ++counts[SyncQueueModel::groupKeyFor(e)];
            for (int r = first; r <= last && r < display.rowCount(); ++r) {
                if (r > first + 4 && r < last - 4) r = last - 4;
                const QModelIndex at = display.index(r);
                const QString key = display.data(at, SyncQueueModel::GroupKeyRole).toString();
                readsCurrent &= display.data(at, QueueDisplayModel::GroupInfoRole).toMap()
                                    .value("count").toInt() == counts.value(key);
            }
        };
        QObject::connect(&display, &QAbstractItemModel::rowsInserted, &app,
                         [&](const QModelIndex &, int first, int last) { readNow(first, last); });
        QObject::connect(&display, &QAbstractItemModel::dataChanged, &app,
                         [&](const QModelIndex &top, const QModelIndex &bottom) { readNow(top.row(), bottom.row()); });
        QObject::connect(&display, &QAbstractItemModel::rowsRemoved, &app,
                         [&] { readNow(0, display.rowCount() - 1); });

        QSet<QString> expanded;
        QRandomGenerator rng(99);
        bool same = true;
        const QStringList statuses{"pending", "preparing", "transcoding", "syncing", "verified", "failed", "skipped"};
        for (int op = 0; op < 600 && same; ++op) {
            const auto entries = queue.entries();
            const int kind = rng.bounded(100);
            if (kind < 50 && !entries.isEmpty()) {
                queue.setStatus(entries.at(rng.bounded(int(entries.size()))).entryId,
                                statuses.at(rng.bounded(int(statuses.size()))));
            } else if (kind < 70 && !entries.isEmpty()) {
                const QString key = SyncQueueModel::groupKeyFor(entries.at(rng.bounded(int(entries.size()))));
                if (expanded.contains(key)) expanded.remove(key); else expanded.insert(key);
                display.setExpandedGroups(expandedMap(expanded));
            } else if (kind < 80 && !entries.isEmpty()) {
                queue.removeEntry(entries.at(rng.bounded(int(entries.size()))).entryId);
            } else if (kind < 85 && !entries.isEmpty()) {
                queue.removeGroup(SyncQueueModel::groupKeyFor(entries.at(rng.bounded(int(entries.size())))));
            } else if (kind < 90) {
                queue.setArtistCompletion(entries.isEmpty() ? QString() : entries.first().entryId, "artist", false);
                queue.clearArtistCompletions();
            } else {
                queue.beginBatch();
                for (int k = 0; k < 1 + int(rng.bounded(80)); ++k) {
                    const int album = rng.bounded(450);
                    queue.addTrack(QStringLiteral("/r/%1").arg(rng.bounded(100000)), "R", QStringLiteral("Artist %1").arg(album % 37), {},
                                   QStringLiteral("Album %1").arg(album), "g", rng.bounded(14), 1000, -1, 10, 0, 0);
                }
                queue.endBatch();
            }
            same = listing(display) == expectedListing(queue, expanded);
        }
        check(same, "listed rows always match QueueEntryView's visibility rule");
        check(readsCurrent, "group summaries read during a notification are already current");

        // A sync of every entry: three status changes each.
        SyncQueueModel synced;
        QueueDisplayModel shown;
        shown.setSource(&synced);
        addSongs(synced, songs, true);
        QSignalSpy shownInserted(&shown, &QAbstractItemModel::rowsInserted);
        timer.start();
        for (const auto &e : synced.entries()) {
            synced.setStatus(e.entryId, "syncing");
            synced.setProgress(e.entryId, 0.5);
            synced.setStatus(e.entryId, "verified");
        }
        const double syncMs = ms(timer);
        check(shown.rowCount() == 400 && shownInserted.count() <= 5000, "in-flight rows show and leave again");
        check(syncMs < 1000, "15000 status/progress changes with the panel model take under a second");
        printf("timing: watched 5000-row fill %.1f ms; 5000-song status run %.1f ms\n", fillMs, syncMs);
    }

    printf("%s %d queue scale checks\n", failures ? "FAIL" : "PASS", checks);
    return failures ? 1 : 0;
}
