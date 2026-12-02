// TMDB episode groups and title matching (src/library/EpisodeGroups,
// TmdbClient's group decoders). Invented show and episode names; no network.
#include "library/EpisodeGroups.h"
#include "library/TmdbClient.h"

#include <QCoreApplication>
#include <cstdio>

static int checks, failures;
static void check(bool ok, const char *name) {
    ++checks;
    if (!ok) { ++failures; printf("FAIL: %s\n", name); }
}

static TmdbEpisode episode(int number, const char *name, int season = 1) {
    TmdbEpisode e;
    e.seasonNumber = season;
    e.episodeNumber = number;
    e.name = QString::fromUtf8(name);
    e.tmdbId = 1000 + number;
    return e;
}

static QVector<TmdbEpisode> run(int first, const QStringList &names) {
    QVector<TmdbEpisode> out;
    for (int i = 0; i < names.size(); ++i)
        out.append(episode(first + i, names[i].toUtf8().constData()));
    return out;
}

static TmdbEpisodeGroup group(int order, const QVector<TmdbEpisode> &episodes) {
    TmdbEpisodeGroup g;
    g.order = order;
    g.episodes = episodes;
    return g;
}

static void decoders() {
    const QByteArray list = R"({"results":[
        {"id":"aa01","name":"Arcs","type":5,"group_count":9,"episode_count":20},
        {"id":"","name":"No id","type":7,"group_count":3,"episode_count":20},
        {"id":"bb02","name":"TV","type":7,"group_count":3,"episode_count":20}]})";
    const auto infos = TmdbClient::parseEpisodeGroups(list);
    check(infos.size() == 2 && infos[1].id == "bb02" && infos[1].type == 7 && infos[1].groupCount == 3,
          "group list: fields read, entries without an id dropped");

    const QByteArray detail = R"({"groups":[
        {"order":2,"name":"Two","episodes":[
            {"order":1,"season_number":1,"episode_number":5,"name":"Fifth","id":15},
            {"order":0,"season_number":1,"episode_number":4,"name":"Fourth","id":14,"still_path":"/s.jpg"}]},
        {"order":1,"name":"One","episodes":[
            {"order":0,"season_number":1,"episode_number":1,"name":"First","id":11}]}]})";
    const auto groups = TmdbClient::parseEpisodeGroup(detail);
    check(groups.size() == 2 && groups[0].order == 1 && groups[1].order == 2,
          "groups sorted by their order");
    check(groups[1].episodes.size() == 2 && groups[1].episodes[0].name == "Fourth"
              && groups[1].episodes[0].episodeNumber == 4 && groups[1].episodes[0].seasonNumber == 1
              && groups[1].episodes[0].stillPath == "/s.jpg" && groups[1].episodes[1].tmdbId == 15,
          "episodes sorted by their order within a group, TMDB season and number kept");
    check(TmdbClient::parseEpisodeGroup("not json").isEmpty()
              && TmdbClient::parseEpisodeGroups("").isEmpty(),
          "invalid answers decode to nothing");
}

static void choosing() {
    QVector<TmdbEpisodeGroupInfo> infos;
    auto info = [&](const char *id, int type, int count) {
        TmdbEpisodeGroupInfo i;
        i.id = id;
        i.type = type;
        i.groupCount = count;
        infos.append(i);
    };
    info("absolute", 2, 1);
    info("air", 1, 5);
    info("arcs", 5, 9);
    info("dvd", 3, 5);
    info("tv-short", 7, 3);
    info("tv", 7, 5);
    info("digital", 4, 6);
    info("production", 6, 5);
    const auto picked = EpisodeGroups::candidates(infos, 5, 10);
    QStringList ids;
    for (const auto &i : picked) ids << i.id;
    check(ids == QStringList({"tv", "dvd", "digital", "production", "air"}),
          "candidates: TV, DVD, digital, production, air date; never absolute or arcs; enough groups");
    check(EpisodeGroups::candidates(infos, 5).size() == 3, "at most three candidates fetched");

    // Local seasons 1..3 of 4, 3, 3 episodes (highest numbers).
    const QHash<int, int> local = {{1, 4}, {2, 3}, {3, 3}};
    const auto a = run(1, {"A1", "A2", "A3", "A4"});
    const auto b = run(5, {"B1", "B2", "B3"});
    const auto c = run(8, {"C1", "C2", "C3"});
    const auto seasons = EpisodeGroups::bestSeasons({{group(1, a), group(2, b), group(3, c)}}, local);
    check(seasons.size() == 3 && seasons.value(2).first().name == "B1",
          "orders 1..3 are local seasons 1..3");
    const auto zeroBased = EpisodeGroups::bestSeasons({{group(0, a), group(1, b), group(2, c)}}, local);
    check(zeroBased.value(1).first().name == "A1" && zeroBased.value(3).first().name == "C1",
          "orders 0..2 are local seasons 1..3 too");
    const auto specials = EpisodeGroups::bestSeasons(
        {{group(0, run(90, {"S1", "S2"})), group(1, a), group(2, b), group(3, c)}}, local);
    check(specials.value(1).first().name == "A1", "a specials group at order 0 is not season 1");
    const auto closer = EpisodeGroups::bestSeasons(
        {{group(1, run(1, {"X", "X", "X", "X", "X", "X"})), group(2, b), group(3, c)},
         {group(1, a), group(2, b), group(3, c)}},
        local);
    check(closer.value(1).first().name == "A1", "the group closest to the local seasons wins");
    const auto tie = EpisodeGroups::bestSeasons(
        {{group(1, run(1, {"P1", "P2", "P3", "P4"})), group(2, b), group(3, c)},
         {group(1, a), group(2, b), group(3, c)}},
        local);
    check(tie.value(1).first().name == "P1", "a tie keeps the earlier (preferred) group");
    check(EpisodeGroups::bestSeasons({{group(1, a), group(2, b)}}, local).isEmpty(),
          "a group without every local season does not fit");
    check(EpisodeGroups::bestSeasons({}, local).isEmpty(), "no groups, nothing");

    // TMDB lists one season of 10 for local seasons 1..3.
    const QHash<int, int> tmdbOne = {{1, 10}};
    check(EpisodeGroups::seasonsFromGroup(local, tmdbOne, seasons) == QSet<int>({1, 2, 3}),
          "every season from the group when it fits better than TMDB's own");
    const QHash<int, int> tmdbExact = {{1, 4}, {2, 3}};
    check(EpisodeGroups::seasonsFromGroup(local, tmdbExact, seasons) == QSet<int>({3}),
          "only the unlisted season when TMDB's own seasons fit as well");
    check(EpisodeGroups::seasonsFromGroup(local, tmdbOne, {}).isEmpty(), "no group, no seasons from it");

    check(EpisodeGroups::numbersOnward(run(53, {"x", "y"})) && !EpisodeGroups::numbersOnward(a)
              && !EpisodeGroups::numbersOnward({}),
          "a season whose numbers start after 1 numbers on");
}

static void titles() {
    using EpisodeGroups::filenameTitle;
    using EpisodeGroups::titleKey;
    check(filenameTitle("S05 E01 - The Long Road (Pt. 1).mp4") == "The Long Road (Pt. 1)",
          "title after a separated marker, part kept");
    check(filenameTitle("Show_S02E01_The Return.mkv") == "The Return", "underscore separators");
    check(filenameTitle("Show (2005) - S04E12 - The Hearing (1080p BluRay x265 Group).mkv") == "The Hearing",
          "parenthesized release tags dropped");
    check(filenameTitle("Show.2023.S03E05.Clean.Part.2.1080p.NF.WEB-DL.DDP5.1.H.264-Grp.mkv")
              == "Clean Part 2",
          "dotted release name cut at the first release tag");
    check(filenameTitle("Show S01E01E02 - Double [Grp].mkv") == "Double", "double episode, brackets");
    check(filenameTitle("Show - 05 - Title.mkv").isEmpty() && filenameTitle("S01E01.mkv").isEmpty()
              && filenameTitle("Show EP1176 1080p.mkv").isEmpty(),
          "no season marker or nothing after it: no title");
    check(filenameTitle("Show S01E02 - Dr. Odd.mkv") == "Dr. Odd", "a dot inside the title stays");

    check(titleKey("Let the Games Begin  (Pt. 1)") == titleKey("Let the Games Begin! (1)")
              && titleKey("Let the Games Begin! (1)") == "let games begin 1",
          "part forms and punctuation compare equal");
    check(titleKey("Child’s Play") == titleKey("Child's Play") && titleKey("Child's Play") == "childs play",
          "curly and straight apostrophes are dropped");
    check(titleKey("A Fight in Small Town (Pt. 2)") == titleKey("A Fight in a Small Town (2)"),
          "articles do not count");
    check(titleKey("Café, Part 3") == "cafe 3" && titleKey("Goodbye, Friend") == titleKey("Goodbye Friend"),
          "accents and commas dropped, \"Part 3\" is part 3");
}

static void matching() {
    using EpisodeGroups::matchEpisode;
    using EpisodeGroups::matchTitle;
    // A season where a double episode counted once shifts the numbers.
    const auto season = run(1, {"Opening Night", "The Hearing", "Night Out", "Village Feud (1)",
                                "Village Feud (2)", "The Long Road Home", "Echo", "Echo"});
    const auto *byTitle = matchTitle(season, "Show - S04E04 - Night Out.mkv", 4, false);
    check(byTitle && byTitle->episodeNumber == 3, "exact title beats a shifted number");
    const auto *part = matchTitle(season, "S01 E05 - Village Feud (Pt. 2).mp4", 9, false);
    check(part && part->episodeNumber == 5, "part numbers decide between parts");
    check(!matchTitle(season, "S01E06 - The Long Road Home Again.mkv", 6, false),
          "exact only: a close title is not enough");
    const auto *close = matchTitle(season, "S01E06 - The Long Road Home Again.mkv", 6, true);
    check(close && close->episodeNumber == 6, "close title (0.6 or more) when allowed");
    check(!matchTitle(season, "S01E04 - Village Feud (Pt. 3).mkv", 4, true),
          "a close title with another part number never matches");
    const auto *dup = matchTitle(season, "S01E08 - Echo.mkv", 8, false);
    check(dup && dup->episodeNumber == 8, "the same title twice: the one at this position");
    const auto *dupFirst = matchTitle(season, "S01E02 - Echo.mkv", 2, false);
    check(dupFirst && dupFirst->episodeNumber == 7, "the same title twice elsewhere: the first");
    const auto ambiguous = run(1, {"Red Fox Hunt", "Red Fox Run"});
    check(!matchTitle(ambiguous, "S01E01 - Red Fox Chase.mkv", 1, true),
          "two equally close titles: no match");
    check(!matchTitle(season, "S01E03.mkv", 3, true), "no title in the name: no title match");

    check(matchEpisode(season, "S01E03.mkv", 3, true)->name == "Night Out",
          "group season: a name without a title takes its position when the season fits");
    check(!matchEpisode(season, "S01E03.mkv", 3, false), "never by position when the season does not fit");
    check(!matchEpisode(season, "S01E09 - Elsewhere.mkv", 9, true),
          "a title not in the season and beyond its end: nothing");
    check(!matchEpisode(season, "S01E03 - Not On The List.mkv", 3, false),
          "a title not in a season that does not fit: nothing, never a wrong title");
    check(matchEpisode(season, "S01E07 - The Hearing.mkv", 7, true)->episodeNumber == 2,
          "group season: the title before the position");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    decoders();
    choosing();
    titles();
    matching();
    printf("Episode groups: %d checks, %d failures; no network\n", checks, failures);
    return failures ? 1 : 0;
}
