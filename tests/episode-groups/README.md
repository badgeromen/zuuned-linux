# Episode groups and title matching

Run `bash tests/episode-groups/run.sh` (Qt 6 Core and Network, a C++20
compiler; built with AddressSanitizer and UBSan). Offline: invented show and
episode names, no TMDB requests, no library.

`src/library/EpisodeGroups` decides which TMDB episodes a show's files are
matched against when TMDB's own seasons do not fit the local ones. It also
matches a file by the episode title in its name. The 42 checks cover:

- TmdbClient's decoders for a show's episode groups and one group's
  episodes (orders sorted, TMDB season and number kept, bad JSON);
- which groups are fetched: TV, DVD, digital, production and air-date
  orderings with enough groups; never absolute numbering or story arcs;
- the best fitting group, with order 0 or 1 as the first season, a specials
  group, ties and groups that miss a season;
- when every season comes from the group, and when only the seasons TMDB
  does not list;
- seasons TMDB numbers on from the ones before (53, 54, …);
- the title in a filename: separators, release tags, dotted release names,
  double episodes and names without a title;
- title keys: part forms, apostrophes, articles and accents;
- matching: exact title over a shifted number, part numbers, close titles
  only when allowed and only with the same part, duplicates, ties, and
  position only for a season that fits.

The matcher's use of these, and the one-time requeue of matched episodes
(`video_episode_lookup_v1`), are covered by `tests/video-names/run.sh`. The
live-TMDB check on a copy of a real library is recorded in
`docs/VIDEO_TITLES.md`.
