# Video season/episode names

Run `bash tests/video-names/run.sh` from the repository root. It builds the
real scanner, LibraryDb, VideoNaming and libzune's filename decoder into a
disposable program under `/tmp`, with isolated XDG directories. No network,
no USB, no app launch.

Before 2026-11-03, a name like `S02 E11 - Title.mp4` (a space between season
and episode) decoded as season 1: libzune only read `S02E11`, so the
episode-only ` E11` pattern matched instead, and every season of a show was
filed as season 1 with season 1's TMDB titles. The checks cover:

- `S02 E11`, `S05 E52`, `S03.E04` and unchanged `S01E05` names in TV/anime
  folders; search titles drop a separated `S02 E03`;
- `namesSeason`: a name that gives its season is never remapped as an
  absolute episode number (`S01e26` beyond TMDB's season 1, the special
  `S00E06`), while `Show - 27 - Title` and `Show - 1043` still can be;
- the one-time re-read of stored names (`sync_state` key `video_names_v2`):
  an unchanged file is read again once, its old episode details cleared and
  queued for a new lookup while the show's match stays; a row whose numbers
  did not change keeps its details; a user's edit, a video under no watch
  folder and later unchanged scans are left alone; a stored video whose file
  is offline is read from its path;
- a changed file is read again as before and now also clears its old
  episode details.

libzune's own separator cases are in `libzune/tests/shrink-giants.c`
(`bash libzune/tests/run-shrink-giants.sh`).
