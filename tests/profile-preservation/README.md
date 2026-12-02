# Copied-profile customization preservation

Run `bash tests/profile-preservation/run.sh` with Bash and SQLite installed.
The fixture sources the actual runtime comparison helper without launching the
application, touching USB or opening a user profile.

The runtime gate preserves every original customization row ID/key, artwork path
and manual JSON field. Only `_artworkDiscovery` is auxiliary provider state.
New rows are accepted only for artist/album discovery objects without manual
fields or artwork. Other library tables retain their strict runtime comparisons.

The 23 fixtures include unchanged data, legitimate cache writes, equivalent JSON
formatting, manual identity/art/provider-pin/revision loss, key and row-ID changes,
array reordering, invalid additions and malformed JSON/schema. Each case also
checks unchanged database hashes and reports free of fixture private values.
Runtime evidence is bounded counts in `upgrade-customizations.txt`, not a copy
of the profile or its customization JSON. A real packaged runtime pass is still
required separately; these fixtures do not establish successful profile upgrade.

## Audio-copy cache invalidation

Run `bash tests/profile-preservation/tracks.sh`. The scanner intentionally clears
verified audio evidence when a source disappears, ceases to be a regular file,
or changes size or nanosecond mtime/ctime. The runtime gate allows only that
nonempty-to-empty transition after checking the original source's current stat.
It rejects replacement hashes and clearing evidence for an unchanged file.
Every other track column, identity and row count still uses strict preservation.

Eleven focused cases cover missing/nonregular sources, exact stat changes,
unchanged symlink targets, invalid paths and disallowed hash changes. Four cases
exercise the actual upgrade-table loop and prove that path, ID, membership and
probe-metadata changes remain failures. Reports contain only reason counts in
`upgrade-track-fingerprints.txt`; source paths and media bytes are not retained.

## One-time video passes

Run `bash tests/profile-preservation/videos.sh`. The scanner makes two
one-time passes over stored videos (see `docs/VIDEO_TITLES.md`):

- `video_names_v2` re-reads stored names. A row whose series, season or
  episode changes loses its episode details and is requeued.
- `video_episode_lookup_v1` requeues every matched episode
  (`tmdb_cached` 1 to 0). Its details stay until a lookup replaces them.

The runtime gate allows exactly that:

- each pass only for an input without its marker;
- never for a user-edited row or a row matched to no show;
- `sync_state` may gain only those two markers.

24 fixture cases cover:

- both passes, only the newer one, and the markers alone;
- kept titles on renumbered rows, and lost or replaced details on requeued
  rows;
- a queued row settled offline;
- user edits, a second run of either pass, and other `sync_state` changes.

Seven runs of the actual upgrade-table loop check that it accepts the passes
and still rejects show-match, watched, path, row-count and detail changes
outside them. Reports in `upgrade-video-reread.txt` contain counts only.
