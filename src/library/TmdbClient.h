#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>

class QNetworkAccessManager;

// Blocking TMDB client — TMDBService.swift port. Designed for WORKER
// threads (the matcher's QThread): each call runs a request through a
// thread-local QEventLoop and returns the decoded result. Never call
// from the UI thread.
//
// Throttle: 100ms between API requests (TMDB allows ~50/s; 10/s is
// polite). Image CDN downloads are NOT throttled.
//
// API key: Settings "tmdbApiKey" override, else the bundled key (same
// key the mac app ships).

struct TmdbResult {
    int id = 0;
    QString title;
    QString year;
    QString posterPath;  // TMDB path like "/abc.jpg", "" if none
    QString overview;
    double popularity = 0;
    int voteCount = 0;
};

struct TmdbEpisode {
    int seasonNumber = 0;  // TMDB's own season of this episode
    int episodeNumber = 0;
    QString name;
    QString overview;
    QString airDate;
    int tmdbId = 0;        // the episode's own id
    QString stillPath;     // "" when none
    double rating = 0;
    int runtime = 0;       // minutes
};

struct TmdbDetails {
    int id = 0;
    QString title;
    QString year;
    QString overview;
    QString posterPath;
    QString cast;          // top 5, comma-separated
    QString director;      // movie director / TV creators
    double rating = 0;
    QString genres;        // up to 5, comma-separated
    // TV only: season number → episode count (absolute-numbered anime
    // mapping). Empty for movies.
    QHash<int, int> seasonEpisodeCounts;
};

// One of a show's episode groups: TMDB's other orderings of the same
// episodes (TV seasons, DVD sets, story arcs). Types: 1 original air date,
// 2 absolute, 3 DVD, 4 digital, 5 story arc, 6 production, 7 TV.
struct TmdbEpisodeGroupInfo {
    QString id;
    QString name;
    int type = 0;
    int groupCount = 0;
    int episodeCount = 0;
};

// One group of an episode group (a "season" in that ordering), its
// episodes in the group's order.
struct TmdbEpisodeGroup {
    int order = 0;
    QString name;
    QVector<TmdbEpisode> episodes;
};

struct TmdbPoster {
    QString filePath;
    QString language;
    int width = 0;
    int height = 0;
    double voteAverage = 0;
};

class TmdbClient {
public:
    TmdbClient();
    ~TmdbClient();

    // Once *stop is true every request fails at once (ok=false), without
    // waiting on the network or the rate limit: the owner is quitting.
    void setStopFlag(const std::atomic<bool> *stop) { m_stop = stop; }

    // ok=false means transient failure (network/HTTP) — callers must NOT
    // treat it as "no results".
    QVector<TmdbResult> searchMovie(const QString &query, bool *ok = nullptr);
    QVector<TmdbResult> searchTV(const QString &query, bool *ok = nullptr);
    bool movieDetails(int tmdbId, TmdbDetails *out);
    bool tvDetails(int tmdbId, TmdbDetails *out);
    QVector<TmdbEpisode> seasonEpisodes(int showId, int season, bool *ok = nullptr);
    QVector<TmdbEpisodeGroupInfo> episodeGroups(int showId, bool *ok = nullptr);
    // Groups sorted by order, episodes by their order within each group.
    QVector<TmdbEpisodeGroup> episodeGroup(const QString &groupId, bool *ok = nullptr);

    // The JSON decoders behind the two calls above (offline tests use them).
    static QVector<TmdbEpisodeGroupInfo> parseEpisodeGroups(const QByteArray &json);
    static QVector<TmdbEpisodeGroup> parseEpisodeGroup(const QByteArray &json);
    // Fanart.tv needs TVDB ids for TV; 0 when absent. Cached per client.
    int tvdbIdFor(int tmdbId);
    QVector<TmdbPoster> moviePosters(int tmdbId, bool *ok = nullptr);
    QVector<TmdbPoster> tvPosters(int tmdbId, bool *ok = nullptr);

    // Image CDN (unthrottled). w500 posters / w300 stills — the sizes the
    // mac ships.
    bool downloadPoster(const QString &posterPath, const QString &destPath);
    bool downloadStill(const QString &stillPath, const QString &destPath);
    // Absolute-URL download (Fanart posters ride through here too).
    bool downloadUrl(const QString &url, const QString &destPath);

private:
    QByteArray fetch(const QString &url, bool *ok, bool throttled = true,
                     const QByteArray &apiKeyHeader = QByteArray());
    QString apiKey() const;

    QNetworkAccessManager *m_nam = nullptr;
    QElapsedTimer m_lastRequest;

    QHash<int, int> m_tvdbCache;
    const std::atomic<bool> *m_stop = nullptr;

    friend class FanartClient;
};

// Blocking Fanart.tv client — FanartTVService.swift port. Shares the
// TmdbClient's network manager and thread rules.
class FanartClient {
public:
    explicit FanartClient(TmdbClient *tmdb) : m_tmdb(tmdb) {}

    // Best-first poster URLs (English preferred, then by likes).
    QStringList moviePosterUrls(int tmdbId, bool *ok = nullptr);
    QStringList tvPosterUrls(int tvdbId, bool *ok = nullptr);

private:
    QStringList posterUrls(const QString &path, const char *jsonKey, bool *ok);
    TmdbClient *m_tmdb;
};
