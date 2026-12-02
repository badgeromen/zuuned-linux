# Clean video titles and quiet background scans

The device's `Name` is display text. `ObjectFileName` is the transfer filename.
Movies use their library title; episodes use their episode title (or `Episode N`
when unknown). Series, season and episode remain independent MTP properties.
Filename sanitization and the playable `.wmv`/`.mp4` suffix never alter `Name`.
Music already sends track titles separately from album metadata.

The app uses libzune's new `zune_smuggle_video_named` API. Legacy entry points
remain available for the Mac app. Readback has explicit title, filename and
format fields; a missing ZMDB filename stays unknown. Downloads reconstruct a
safe filename from metadata and format when needed. Episode duplicate detection
uses show/season/episode, never the globally ambiguous episode title.

An uploaded video whose metadata or readback failed is retained as `sent` with
a visible warning. It is persisted but never automatically re-uploaded. Old
warning rows do not count as new uploads in a later sync summary.

Interrupted video recovery stores a typed marker with both filename and title.
The recovery action resolves the actual filename through the serialized worker,
deletes only one exact matching video object, and keeps the marker on failure
or ambiguity. Previous plain-text video markers remain supported.

In the device video browser, **titles… → use library titles** previews existing
device title changes. Only unambiguous library identities are offered; every
selected row is checked again before its serialized Name-only rename. Filenames,
media bytes and series metadata remain intact. The app reports actual rename
completion; a disconnect or newly active device operation stops the remaining
work. No automatic mass rename occurs at connect.

The redundant scan strip above the video gallery was removed. Background
watcher/periodic scans continue, detailed progress remains in Settings, and
scan completion notifications still announce newly added content.

## Verification

- `bash tests/actions/video-run.sh`: production gallery stays in place while
  scanning starts, progresses and finishes; existing video actions remain wired.
- `node tests/video-titles/run.mjs`: native title/filename/dedup contracts,
  interrupted marker compatibility, and warning queue persistence.
- `node tests/video-titles/run-repair.mjs`: actual repair controller, isolated
  library and recording device, including ambiguity, stale state, failed renames,
  connection/operation guards and production sheet rendering.
- `bash libzune/tests/run-video-named.sh`: real MTP encoding/decoding against a
  recording transport with ASan, UBSan and LeakSanitizer.
- `libzune/zunetool video-title-test <short-wmv>`: hardware gate creates two tiny
  fixtures, reads back title/filename/episode properties, verifies a Name-only
  rename, deletes its own returned object IDs and finalizes.

Hardware gate **passed 2026-09-07 on the connected Zune 30 (Keel)**. A 13,699-byte
WMV was uploaded as movie object 33555819 and TV object 33555820. Name,
ObjectFileName, category, byte size/format, and TV series/season/episode read back
correctly. A Name-only rename preserved the filename, metadata and bytes. Both
fixture objects were deleted successfully; CleanDataStore finalized successfully.
Existing library objects were not renamed or deleted by this gate. Physical menu
appearance still requires looking at the Zune; protocol readback does not observe
its screen. Local run log: `/tmp/zuuned-title-hardware.log`.

## 2026-11-03: "S02 E11" names and the one-time re-read

**Problem (user report: a show's episodes were not arranged correctly).**
libzune's `zune_decode_filename` read a season only when `E` followed its
digits (`S02E11`). In `S02 E11 - Title.mp4` the episode-only ` E11` pattern
matched instead and the season stayed at its default of 1, so all five
seasons of a 236-file show filed as season 1 (187 rows wrong) and took
season 1's TMDB titles. Another show with the same naming had 26 of 39 wrong,
and `S1-E01` names decoded as episode 0 (76 rows).

**Fix.**
- libzune: up to three spaces, tabs, dots, underscores or dashes may separate
  season and episode (`S02 E11`, `S02.E11`, `S02 - E11`). The one golden
  change is `Show S1 E1.mkv` (series `Show`, was `Show S1`).
  `tests/shrink-giants.c` has 14 separator cases.
- `VideoNaming`'s title-cleaning and episode-folder patterns accept the same
  separators.
- The scanner re-reads only changed files, so stored rows would never see a
  new rule. Once per rule revision (`sync_state` key `video_names_v2`,
  `kVideoNamesRevision` in `LibraryScanner.cpp`) it re-parses every stored
  video from its path and its watch folder's type: unchanged and offline
  files included, rows under no watch folder and user edits left alone.
- `LibraryDb::updateVideoParse`: when the series, season or episode changes
  (this pass or a changed file), the row's episode TMDB details are cleared
  and it is queued for a new lookup; the show's match stays until replaced.
- `VideoMatcher`: the absolute-number remap (`Show - 1043` as S1E1043 walked
  through TMDB's season counts) no longer applies to a name that gives its
  season (`VideoNaming::namesSeason`). Before, `S01E26` beyond TMDB's 25 (a
  two-part pilot counted once) became season 2's first episode with its
  title, and specials `S00E06` were filed into season 2.

**Limits.** A show TMDB lists as one season (the 236-file show above) has no
TMDB details for local seasons 2 and later: those episodes now sort by their
own numbers and show their filename, never another episode's title. Where
the files and TMDB number a season differently (a two-part pilot as one), the
titles of that season may still be one off; the order follows the files.

**Verification.** `tests/video-names/run.sh` (20 checks, real scanner and
decoder) and libzune `tests/run-shrink-giants.sh`, both in `ci/check.sh`. On
a backup copy of the user's library (9,394 videos), the real scanner changed
339 rows: every affected season renumbered from its filename, absolute
anime rows remapped back by TMDB, the mis-remapped specials and `S01E26` /
`S01E16` rows kept at their own numbers. No other row changed.

## 2026-11-11: episode titles from the filename, episode groups

**Problem (user: the show of the November 3 report still showed filenames
for seasons 2 to 5).** Four causes. The case counts below come from a backup
copy of the user's library; no titles are named here.

- **One TMDB season for several local ones.** TMDB lists that show as one
  season of 224 episodes. Requests for seasons 2 to 5 answered 404, and the
  rows were settled without details. Another show has TMDB seasons of 20 for
  local seasons of 10: local seasons 4 and 5 got nothing, and 2 and 3 got
  another season's titles.
- **Numbering on from earlier seasons.** TMDB numbers some shows' later
  seasons on from the ones before (season 2 starts at 53). `S02E01` found
  nothing: 168 rows of one show.
- **Shifted numbers.** A double episode that TMDB counts once shifts every
  number after it. 39 rows of one show carried the title of an episode
  up to four places later.
- **Transient failures.** A season that failed to download was settled
  without details, never to be asked again.

**Fix.**

- **Episode groups (`src/library/EpisodeGroups`, `TmdbClient::episodeGroups`
  and `episodeGroup`).** These are TMDB's other orderings of a show's
  episodes. They are fetched when a local season is not listed on TMDB:
  - candidates are TV, DVD, digital, production and air-date orderings, at
    most three;
  - the group whose sizes are closest to the local seasons wins (highest
    episode number per season, with order 0 or 1 as the first season);
  - its seasons replace TMDB's own for every season when it fits the listed
    ones better, otherwise only for the unlisted ones;
  - unlisted seasons are no longer requested.
- **Matching order.** In TMDB's own season: the exact title in the
  filename, then the number, then a close title. In a group's season: the
  title (exact or close), then the position, but only when the local season
  fits in the group's. A file whose title is not in that season gets no
  details rather than a wrong title.
  - Titles are compared as keys: part forms, apostrophes, articles,
    accents and release tags don't count.
  - A close title needs similarity of at least 0.6, a clear best, and the
    same part number.
- **Numbering on.** A TMDB season whose first episode number is above 1 also
  answers to each episode's place in the season.
- **Retries.** A failed season or group download counts as an attempt; the
  row stays queued (up to the usual 8 attempts).
- **One-time requeue (`video_episode_lookup_v1`).** Every matched episode
  (`tmdb_id > 0`, season and episode above 0, no user edit) is looked up
  once more. Its details stay until the lookup replaces them. On the
  user's library that is 7,708 rows of 75 shows, about 39 lookup rounds.
- **Copied-profile gate.** It allows this requeue and its marker
  (`tests/profile-preservation/videos.sh`).

**Verification.**

- `tests/episode-groups/run.sh`: 42 checks under ASan/UBSan, invented
  names.
- `tests/video-names/run.sh`: 27 checks, the requeue added.
- The copied-profile fixtures: 24 checks plus 7 runs of the upgrade loop.
- **Live run.** The real scanner and matcher ran with live TMDB on a backup
  copy of the user's library. Every one of the 7,708 requeued rows was
  looked up:
  - 160 wrong titles were replaced by the filename's own;
  - 319 rows without a title got one;
  - no row lost its title, and none moved from its filename's title to
    another.
  - The first show of the report has 224 of 236 titled. The other 12 are
    episodes TMDB does not list under that show, and they stay without
    details.
- **Re-resolved shows.** Two shows were matched again to another TMDB entry:
  - a 1985 miniseries to the 2018 series whose four seasons the files use;
  - two anime files from a live-action series to the anime.
- **Unchanged.** One show's TMDB titles are numerals in a different order
  from its files; it follows TMDB's numbering as before.
- **Offline gate check.** Run on a scan-only copy (no network, like the
  runtime gate), it counted 7,708 requeued rows and no other change.

**Limits.**

- Titles in another language than TMDB's fall back to numbers, as before.
- A show whose files and TMDB both list every season, but split them
  differently, is not regrouped: groups are consulted only when a local
  season is missing from TMDB.
