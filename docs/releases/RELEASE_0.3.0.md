# Zuuned Linux 0.3.0

Draft, December 1, 2026. Includes libzune 0.3.0. Checksums, the exact binary's
tests and the final download list belong to the release manifest; this draft
describes the intended scope.

## Install this one by hand

0.3.0 is the first release that can update itself. People on 0.2.1 or earlier
download it once like any release; later releases can then arrive through
Settings → Health → Updates.

## Changes

- **Automatic updates, only with your agreement.** Zuuned asks once whether it
  may check GitHub for new releases, then checks once a day; "check now" always
  works. An update is offered only when its description is signed with the
  release key built into Zuuned and the download matches it. Install, later or
  skip this version; automatic installs are a separate opt-in. The update is
  applied on the next restart, never while a sync runs.
- **Zune HD artist pictures.** A music sync now gives each artist on the Zune HD
  the pictures behind Now Playing: found online first, else the artist picture
  you have in Zuuned, else the cover of the artist's first album. Artists
  already on the HD without pictures can be repaired from the device panel. The
  Zune island shows the artists and pictures delivered during a sync.
- **Very large syncs.** Syncs of 5,000+ songs no longer fail as a whole: a song
  the Zune refuses is marked failed and the sync goes on, albums are still made
  for every song sent, and the computer does not sleep during a sync. Tested
  with 5,500 songs on a Zune HD and on a Zune 30: no failed sends, every song in
  exactly one album with the right artist.
- **Albums with the same title.** Two artists' albums with one title (every
  "Greatest Hits") stay separate on every model. On a Zune 30/80/120, syncing an
  artist's album could put the songs into another artist's album with that
  title and relabel it.
- **Very large libraries.** Libraries of 100,000 songs import without the window
  freezing, reopen in seconds and search quickly. Album and artist pages read
  their artwork on demand.
- **Movies are listed at once.** Every movie appears under its file name as soon
  as it is scanned, then fills in from TMDB; a large or offline library no
  longer shows an empty Movies page.
- **TV episodes.** Names like "S02 E11" are read correctly, episodes are matched
  by the title in their file name, and seasons TMDB lists differently are
  matched through its episode orderings.
- **Damaged files** whose start is not audio are never added as songs; Settings
  lists them and sync refuses them.
- The Settings toggle knobs are centered (issue #2).

## Downloads

The 0.3.0 AppImages target x86_64 and experimental aarch64 Linux, glibc 2.41 or
newer, X11/XWayland and OpenGL. Each bundles libzune and keeps embedded Zune
authentication. Public source omits private credentials and the private
visualizer. See BUILDING.md and docs/BUILD_WITH_MTPZ.md.

## Validation and limits

To be completed from the exact AppImages. Results so far, on a private candidate
and on development builds:

- Private x86_64 candidate `5fef033` (December 1, built as BUILDING.md says,
  without an update feed): the bundle inventory (334 program files) and the
  isolated runtime, photo and copied-profile gates passed; a copied real profile
  reopened with every row kept. On a Zune 30 with a throwaway profile it
  authenticated with its embedded keys, synced 4 test songs (one FLAC converted
  to MP3) and a 90-second movie (converted to WMV) in 9 s with 0 failed, made
  their album with its cover, and removed them again; the Zune then matched its
  baseline exactly.
- Zune 30 (December 1): the libzune hardware pass ended exact after every step;
  a 5,500-song Zuuned sync with one unreadable song sent the other 5,499 and
  made all 556 albums; two syncs of one album title by two artists kept them
  apart.
- Zune HD (November 14): the same 5,500-song sync, 0 failed; HD artist pictures
  delivered to every artist in one music sync (October 27).
- 100,000 songs, 40,000 videos and 50,000 photos (synthetic, software): import
  about 9 minutes, reopen ready in 3.2 s.

Known limitations:

- The Zune 80/120 has not been tested with this release's sync changes.
- Libraries above 100,000 songs are untested. While TMDB lookups run, the video
  list still pauses the window briefly when a lookup round finds something.
- The Zune HD does not show a percentage on its own screen during a sync.
- Importing videos already held locally produces duplicate episode cards and an
  inflated on-device count (from 0.2.1, still open).
- Scorpius (Zune 4/8/16) is untested.

For problems, use Settings → Health → export debug report, review it, and attach
it to a GitHub issue with your distribution, desktop, Zune model and steps.

Application: https://github.com/badgeromen/zuuned-linux

Library: https://github.com/badgeromen/libzune
