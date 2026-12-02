// Library-scale probe, compiled into an instrumented copy of main.cpp by
// build.py (README.md). Drives the real app — LibraryService, scanner,
// models and QML pages — and records how long each step blocks the UI
// thread. Nothing here changes product behavior.
#include "LibraryService.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QTimer>
#include <functional>
#include <cstdlib>
#include <sys/prctl.h>

namespace scale {

// SCALE_PTRACE=1: let any process of this user attach (eu-stack -p, gdb -p),
// which kernel.yama.ptrace_scope=1 otherwise allows only to an ancestor.
// Sampling the window's thread this way shows where a freeze goes.
inline const bool allowTracer = [] {
    if (std::getenv("SCALE_PTRACE")) prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
    return true;
}();
// Started before main(): startup is measured from process start.
inline QElapsedTimer &clock() {
    static QElapsedTimer c;
    return c;
}
struct ClockStart {
    ClockStart() { clock().start(); }
} inline g_clockStart;

inline void say(const QString &line) {
    std::fprintf(stderr, "[scale] %.1fs %s\n", clock().elapsed() / 1000.0, qUtf8Printable(line));
}

inline qint64 procKb(const char *key) {
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith(key))
            return line.mid(qstrlen(key)).trimmed().split(' ').value(0).toLongLong();
    return -1;
}

class Probe : public QObject {
public:
    Probe(QQmlApplicationEngine &engine) : m_engine(engine) {
        m_lib = engine.singletonInstance<LibraryService *>("Zuuned", "LibraryService");
        m_window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        connect(m_window, &QQuickWindow::frameSwapped, this, [this] { ++m_frames; });
        // A heartbeat on the UI thread: any gap between beats is a freeze.
        m_beat.setInterval(10);
        m_beat.setTimerType(Qt::PreciseTimer);
        connect(&m_beat, &QTimer::timeout, this, [this] {
            const qint64 now = clock().elapsed();
            const qint64 gap = now - m_lastBeat;
            m_lastBeat = now;
            m_maxGap = qMax(m_maxGap, gap);
            if (gap > 50) {
                m_stalled += gap;
                m_lastStallAt = now;
            }
            if (gap >= 1000)
                say(QStringLiteral("UI thread was frozen for %1 ms").arg(gap));
        });
        connect(m_lib, &LibraryService::scanChanged, this, [this] {
            const QString stage = m_lib->scanStage();
            if (stage != m_stage) {
                m_stage = stage;
                say(QStringLiteral("scan stage '%1' scanning=%2 %3/%4").arg(stage).arg(m_lib->scanning())
                        .arg(m_lib->scanCurrent()).arg(m_lib->scanTotal()));
            }
        });
    }

    void run() {
        m_lastBeat = clock().elapsed();
        m_beat.start();
        const QString mode = qEnvironmentVariable("SCALE_MODE"); // import | reopen
        m_window->setProperty("showOnboarding", false);
        record(QJsonObject{{"step", "startup"}, {"firstFrameMs", m_firstFrameMs}, {"mode", mode}});
        if (mode == QLatin1String("import")) {
            importLibrary();
        } else {
            QJsonObject ready{{"step", "library-ready"}};
            const qint64 t0 = clock().elapsed();
            const int expect = qEnvironmentVariableIntValue("SCALE_EXPECT_TRACKS");
            // Until the import's song count is back, or the launch scan has
            // run and ended short of it (recorded: expectedTracks vs trackCount).
            bool sawScan = false;
            waitUntil([&] {
                if (expect <= 0 || m_lib->trackCount() >= expect) return true;
                if (m_lib->scanning()) sawScan = true;
                return sawScan && !m_lib->scanning();
            }, 3600000);
            ready.insert("expectedTracks", expect);
            ready.insert("msFromProcessStart", clock().elapsed());
            ready.insert("waitedMs", clock().elapsed() - t0);
            ready.insert("settleMs", settle());
            ready.insert("trackCount", m_lib->trackCount());
            record(withMemory(ready));
        }
        browse();
        if (mode == QLatin1String("import"))
            rescan();
        record(withMemory(QJsonObject{{"step", "end"}}));
        write();
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    }

    qint64 m_firstFrameMs = -1;

private:
    // ---------------------------------------------------------------- waiting
    bool waitUntil(const std::function<bool()> &done, qint64 capMs) {
        QElapsedTimer t;
        t.start();
        while (!done()) {
            if (t.elapsed() > capMs)
                return false;
            QTest::qWait(20);
        }
        return true;
    }
    // Waits until the UI thread has run 750 ms without a freeze; returns
    // how long the busy part lasted.
    qint64 settle(qint64 capMs = 1800000) {
        const qint64 t0 = clock().elapsed();
        m_lastStallAt = t0;
        waitUntil([&] { return clock().elapsed() - m_lastStallAt >= 750; }, capMs);
        return qMax<qint64>(0, m_lastStallAt - t0);
    }
    bool nextFrame(qint64 capMs = 600000) {
        const int seen = m_frames;
        m_window->update();
        return waitUntil([&] { return m_frames != seen; }, capMs);
    }
    void resetStalls() {
        m_maxGap = 0;
        m_stalled = 0;
    }
    QJsonObject withMemory(QJsonObject o) {
        o.insert("rssMB", procKb("VmRSS:") / 1024);
        o.insert("peakRssMB", procKb("VmHWM:") / 1024);
        return o;
    }
    // One user action: its own time, the time to the next frame, and how
    // long the UI thread stayed busy afterwards.
    void act(const QString &step, const std::function<void()> &action) {
        resetStalls();
        const qint64 t0 = clock().elapsed();
        action();
        const qint64 callMs = clock().elapsed() - t0;
        const bool framed = nextFrame();
        const qint64 frameMs = clock().elapsed() - t0;
        const qint64 busyMs = settle();
        QJsonObject o{{"step", step}, {"callMs", callMs}, {"frameMs", framed ? frameMs : -1},
                      {"busyAfterFrameMs", busyMs}, {"maxFreezeMs", m_maxGap}, {"frozenMs", m_stalled}};
        record(withMemory(o));
    }
    void record(const QJsonObject &o) {
        m_results.append(o);
        say(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    }
    void write() {
        QFile f(qEnvironmentVariable("SCALE_OUT"));
        if (f.open(QIODevice::WriteOnly))
            f.write(QJsonDocument(m_results).toJson());
    }

    // ---------------------------------------------------------------- items
    static QList<QQuickItem *> items(QQuickItem *root) {
        QList<QQuickItem *> out{root};
        for (QQuickItem *child : root->childItems())
            out.append(items(child));
        return out;
    }
    static bool isA(QObject *o, const char *type) {
        return QString::fromLatin1(o->metaObject()->className()).startsWith(QLatin1String(type));
    }
    QQuickItem *find(QQuickItem *within, const char *type,
                     const std::function<bool(QQuickItem *)> &ok = {}) {
        for (QQuickItem *i : items(within))
            if (isA(i, type) && (!ok || ok(i)))
                return i;
        return nullptr;
    }
    QQuickItem *page(const char *type) {
        return find(m_window->contentItem(), type, [](QQuickItem *i) {
            return !i->property("deviceSource").toBool();
        });
    }
    // The tallest visible list or grid on a page.
    QQuickItem *mainList(QQuickItem *within) {
        QQuickItem *best = nullptr;
        for (QQuickItem *i : items(within)) {
            if (!i->inherits("QQuickFlickable") || !i->isVisible() || i->height() < 100)
                continue;
            if (!best || i->property("contentHeight").toReal() > best->property("contentHeight").toReal())
                best = i;
        }
        return best;
    }
    void scroll(const QString &step, QQuickItem *within) {
        QQuickItem *list = mainList(within);
        if (!list) {
            record(QJsonObject{{"step", step}, {"error", "no list"}});
            return;
        }
        const qreal range = list->property("contentHeight").toReal() - list->height();
        // Every list the tiers scroll holds thousands of rows. One that fits
        // on the screen is empty or unfiltered wrongly, and timing it would
        // measure nothing (December 1: Movies listed none of 9,801 movies).
        if (range <= 0) {
            record(withMemory(QJsonObject{{"step", step}, {"contentHeight", list->property("contentHeight").toReal()},
                                          {"error", "the list has nothing to scroll"}}));
            return;
        }
        QJsonArray frames;
        qint64 worst = 0;
        resetStalls();
        const qint64 t0 = clock().elapsed();
        for (int k = 1; k <= 12; ++k) {
            const qint64 s = clock().elapsed();
            list->setProperty("contentY", list->property("originY").toReal() + range * k / 12);
            nextFrame();
            const qint64 ms = clock().elapsed() - s;
            worst = qMax(worst, ms);
            frames.append(ms);
        }
        record(withMemory(QJsonObject{{"step", step}, {"contentHeight", list->property("contentHeight").toReal()},
                                      {"stepFrameMs", frames}, {"worstFrameMs", worst},
                                      {"totalMs", clock().elapsed() - t0}, {"maxFreezeMs", m_maxGap},
                                      {"frozenMs", m_stalled}}));
        list->setProperty("contentY", list->property("originY").toReal());
        nextFrame();
    }
    // Every finished TMDB lookup round republishes the video list, for as
    // long as lookups run (an hour or more for 40,000 videos). Measures the
    // window from that signal through VideoBrowserModel's 300 ms throttle
    // and the pages rebinding. The database read before it is not included.
    void refreshVideos(const QString &step) {
        resetStalls();
        const qint64 t0 = clock().elapsed();
        QMetaObject::invokeMethod(m_lib, "videosChanged");
        QTest::qWait(1500);
        record(withMemory(QJsonObject{{"step", step}, {"maxFreezeMs", m_maxGap}, {"frozenMs", m_stalled},
                                      {"totalMs", clock().elapsed() - t0}}));
    }
    // Leaves the window alone: what a user feels while background work
    // (the TMDB lookup rounds) runs.
    // Counts how often the video list was republished meanwhile: a lookup
    // round that found nothing should not republish it.
    void idle(const QString &step, int ms) {
        int republished = 0;
        const auto counter = connect(m_lib, &LibraryService::videosChanged, this, [&] { ++republished; });
        resetStalls();
        QTest::qWait(ms);
        disconnect(counter);
        record(withMemory(QJsonObject{{"step", step}, {"maxFreezeMs", m_maxGap}, {"frozenMs", m_stalled},
                                      {"videoListRepublished", republished}}));
    }
    void search(const QString &prefix, QQuickItem *target, const QString &word) {
        for (int n = 1; n <= word.size(); ++n)
            act(prefix + "/search '" + word.left(n) + "'", [&] { target->setProperty("searchText", word.left(n)); });
        act(prefix + "/search cleared", [&] { target->setProperty("searchText", QString()); });
    }

    // ---------------------------------------------------------------- steps
    void importLibrary() {
        QVariantList folders;
        for (const QString &pair : qEnvironmentVariable("SCALE_FOLDERS").split(';', Qt::SkipEmptyParts)) {
            const qsizetype eq = pair.indexOf('=');
            folders.append(QVariantMap{{"type", pair.left(eq)}, {"path", pair.mid(eq + 1)}});
        }
        resetStalls();
        qint64 peakRss = 0;
        const qint64 t0 = clock().elapsed();
        m_lib->addWatchFolders(folders);
        const qint64 callMs = clock().elapsed() - t0;
        waitUntil([&] { return m_lib->scanning(); }, 30000);
        waitUntil([&] {
            peakRss = qMax(peakRss, procKb("VmRSS:"));
            return !m_lib->scanning();
        }, 6 * 3600000LL);
        const qint64 scanMs = clock().elapsed() - t0;
        const qint64 busyMs = settle();
        record(withMemory(QJsonObject{
            {"step", "import"}, {"callMs", callMs}, {"scanMs", scanMs}, {"busyAfterScanMs", busyMs},
            {"maxFreezeMs", m_maxGap}, {"frozenMs", m_stalled}, {"trackCount", m_lib->trackCount()},
            {"albums", m_lib->albumsList().size()}, {"artists", m_lib->artistsList().size()},
            {"videoCount", m_lib->videoCount()}, {"photoCount", m_lib->photoCount()},
            {"scanPeakRssMB", peakRss / 1024}}));
    }
    void rescan() {
        resetStalls();
        const qint64 t0 = clock().elapsed();
        m_lib->rescan();
        waitUntil([&] { return m_lib->scanning(); }, 30000);
        waitUntil([&] { return !m_lib->scanning(); }, 6 * 3600000LL);
        const qint64 scanMs = clock().elapsed() - t0;
        record(withMemory(QJsonObject{{"step", "rescan (nothing changed)"}, {"scanMs", scanMs},
                                      {"busyAfterScanMs", settle()}, {"maxFreezeMs", m_maxGap},
                                      {"frozenMs", m_stalled}}));
    }
    void browse() {
        act("page music", [&] { m_window->setProperty("currentPage", "music"); });
        QQuickItem *music = page("MusicPage");
        QQuickItem *pivots = music ? find(music, "PivotBar") : nullptr;
        if (!music || !pivots) {
            record(QJsonObject{{"step", "music"}, {"error", "MusicPage or its PivotBar not found"}});
        } else {
            for (const char *tab : {"Artists", "Albums", "Songs", "Genres", "Albums"})
                act(QStringLiteral("music/%1").arg(tab), [&] { pivots->setProperty("current", tab); });
            scroll("music/Albums scroll to end", music);
            search("music/Albums", music, "night");
            act("music/Songs", [&] { pivots->setProperty("current", "Songs"); });
            scroll("music/Songs scroll to end", music);
            search("music/Songs", music, "night");
            act("music/Artists", [&] { pivots->setProperty("current", "Artists"); });
            scroll("music/Artists scroll to end", music);
        }
        act("page videos", [&] { m_window->setProperty("currentPage", "videos"); });
        if (QQuickItem *videos = page("LibraryVideosView")) {
            for (const char *tab : {"Movies", "TV Shows", "Anime", "Movies"})
                act(QStringLiteral("videos/%1").arg(tab), [&] { videos->setProperty("currentTab", tab); });
            scroll("videos/Movies scroll to end", videos);
            search("videos/Movies", videos, "night");
            refreshVideos("videos list republished, Movies on screen");
        }
        act("page photos", [&] { m_window->setProperty("currentPage", "photos"); });
        if (QQuickItem *photos = page("LibraryPhotosView"))
            scroll("photos scroll to end", photos);
        act("page music again", [&] { m_window->setProperty("currentPage", "music"); });
        refreshVideos("videos list republished, Music on screen");
        idle("Music on screen 25 s, video lookups running", 25000);
    }

    QQmlApplicationEngine &m_engine;
    LibraryService *m_lib = nullptr;
    QQuickWindow *m_window = nullptr;
    QTimer m_beat;
    qint64 m_lastBeat = 0, m_maxGap = 0, m_stalled = 0, m_lastStallAt = 0;
    int m_frames = 0;
    QString m_stage;
    QJsonArray m_results;
};

// Called from main just before app.exec().
inline void start(QQmlApplicationEngine &engine) {
    auto *probe = new Probe(engine);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    auto first = std::make_shared<QMetaObject::Connection>();
    *first = QObject::connect(window, &QQuickWindow::frameSwapped, probe, [probe, first] {
        probe->m_firstFrameMs = clock().elapsed();
        QObject::disconnect(*first);
        QTimer::singleShot(0, probe, [probe] { probe->run(); });
    });
}
} // namespace scale
