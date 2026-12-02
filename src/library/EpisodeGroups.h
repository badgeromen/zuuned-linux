#pragma once

#include "TmdbClient.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

// Local seasons TMDB does not list. Some shows keep every episode in one
// TMDB season (Yu-Gi-Oh! style: 224 episodes in season 1) while the files
// use the TV seasons. TMDB's episode groups hold those other orderings; one
// of them supplies the local seasons' episodes. Pure functions, no network:
// VideoMatcher fetches, tests/episode-groups/ feeds fixtures.
namespace EpisodeGroups {

// The groups worth fetching, best first: TV, DVD, digital, production and
// air-date orderings with at least maxLocalSeason groups (never absolute
// numbering or story arcs). At most `limit`.
QVector<TmdbEpisodeGroupInfo> candidates(const QVector<TmdbEpisodeGroupInfo> &infos,
                                         int maxLocalSeason, int limit = 3);

// localSeasons: local season (> 0) → its highest episode number. Of the
// fetched candidates (same order as candidates()), the one whose group sizes
// are closest to the local seasons, as local season → that group's episodes.
// A group's first season may be order 0 or 1; both alignments are tried.
// Every local season needs a group. Empty when none fits.
QHash<int, QVector<TmdbEpisode>> bestSeasons(
    const QVector<QVector<TmdbEpisodeGroup>> &fetched, const QHash<int, int> &localSeasons);

// Which local seasons take the group's episodes (bestSeasons() result):
// the ones TMDB does not list, and every one when the group's sizes are
// closer to the listed local seasons than TMDB's own (tmdbCounts: TMDB
// season -> episode count). Empty when grouped is.
QSet<int> seasonsFromGroup(const QHash<int, int> &localSeasons,
                           const QHash<int, int> &tmdbCounts,
                           const QHash<int, QVector<TmdbEpisode>> &grouped);

// TMDB numbers this season on from the ones before (its first episode is
// 53, not 1): its episodes also answer to their place in the season.
bool numbersOnward(const QVector<TmdbEpisode> &season);

// The episode title a filename carries after its season/episode marker
// ("S05 E01 - Unwanted Guest (Pt. 1).mp4" -> "Unwanted Guest (Pt. 1)"),
// without bracketed or parenthesized release tags ("(1080p BluRay x265)").
// Empty when the name has no marker or nothing after it.
QString filenameTitle(const QString &filename);

// Comparable form of a title: lowercase, accents and apostrophes dropped,
// "(Pt. 1)", "Part 1" and "(1)" all end in " 1", articles and release tags
// dropped.
QString titleKey(const QString &title);

// The season's episode whose title is the filename's: the same key (the
// same title twice: the one at this episode's position), else, with
// allowClose, the single clearly closest one (similarity 0.6 or more) with
// the same part number. nullptr when the name has no title or none matches.
const TmdbEpisode *matchTitle(const QVector<TmdbEpisode> &season, const QString &filename,
                              int episode, bool allowClose);

// An episode of a group's season: by title (exact or close), else by
// position when positionAllowed (the local season fits in the group's).
const TmdbEpisode *matchEpisode(const QVector<TmdbEpisode> &season, const QString &filename,
                                int episode, bool positionAllowed);

} // namespace EpisodeGroups
