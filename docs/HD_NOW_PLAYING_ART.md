# Zune HD Now Playing artist backgrounds

## November 11: the session deadline, waiting and partial artists (fixed in software)

The October 31 issues below, as the user asked ("Lets fix the last 5").

- **libzune `43b42bb`.** A session is kept open while the HD keeps
  requesting: 20 s after its last request, at most three durations (12 min
  for the app's 240 s) or 15 min, the outbound budget growing with it. A
  stream whose link is not up 30 s after opening ends early in order and is
  retried after 5/10/20/40 s like a busy open. After a session ended by its
  deadline or without a link, the next waits 10 s before its open. See the
  November 11 section of libzune `docs/HD_ARTWORK_API.md`.
- **A set the HD took only part of is recorded as waiting**
  (`hd-art-pending/`, with the catalog ID the entry carries). Before, an
  artist like Artist V had a catalog ID and no receipt, so it counted as
  "unconfirmed" and nothing finished it.
- **Sessions of their own.** After the album step (and after repaired
  artists' sessions), every waiting artist that had no session in this sync
  gets one of its own, each answering every other artist:
  - at most four per sync;
  - none after two that never start;
  - and none once the HD asks for nothing.
  - A read-only inspection first checks that the entry is still on the HD
    with that catalog ID; otherwise it stops waiting, without a session.
  - A delivered set clears the record and saves the receipt.
- **Nothing queued.** The device panel shows "N artists wait for pictures ·
  sync finishes them" (`SyncEngine.hdPicturesWaiting`: waiting artists on the
  HD that still carry their catalog ID). "Sync now" is enabled, and a sync
  with nothing queued sends one marker carrying their pictures.
- **Tests:**
  - `tests/hd-artist-art-worker/` (172 checks, 12 new);
  - libzune network probe (314) and public API (171).

**Hardware, November 12 (the user's first HD, dev build `3de93da`).**

- **libzune session changes.** Proven with synthetic test artists: see
  libzune `docs/HD_ARTWORK_API.md`. In brief:
  - a link that did not come up was ended after 30 s and the retry worked;
  - sessions completed while held up to 109 s against a 40 s budget.
- **The app path.** Adele was marked waiting on this HD (her entry carries
  her catalog ID, and the HD already has her pictures).
  - The panel showed "1 artist waits for pictures · sync finishes them".
  - After the auto-queued podcast row was removed for that connection, "sync
    now" ran with nothing queued: one marker, no album objects, then her
    session of its own (READY after the read-only check).
  - The HD asked for nothing in 240 s, so she stayed waiting. The usual
    finalize followed, and the exact 1,169-object baseline held afterwards.
  - The waiting record was restored to its earlier empty state.
- **Changed after that run.** An artist the HD never asks for would have had
  a 240 s session in every sync. Now:
  - a waiting artist's own session has a 90 s budget (the hold extends it
    while the HD requests);
  - after two sessions of its own in which the HD asked for nothing, it gets
    no more of its own (`sessions` in its waiting record, `kPendingOwnSessions`),
    stays answered by every other session, and leaves the panel count;
  - a new partial delivery resets the count.

The second HD's case (Artist V) still needs a sync with enough answered
artists to pass 240 s. Artist V (partial before this change) has
no waiting record, because it ended before records were written for partial
sets. A repair from the review, or a resync of that artist, gives it one.

## October 31: a second Zune HD; two open issues (to fix)

The user synced a second Zune HD with the AppImage of `55c7e4c` (normal
profile; log `zuuned-20261031T165909771Z-1769956-…`). Before the sync it held
288 songs, 17 albums and 13 artists. The user approved 13 artist repairs, then
synced 772 songs and 3 podcasts in 1 h 51 min. That covered 51 albums, with 0
failures and 30 HD artist sets delivered. Two artists ended with warnings:

- **Artist V: "The HD did not request the complete artist set."** The first
  album-step session (Artist V's own, 18:45:58 to 18:49:54) was also answering
  the 13 just-repaired artists. The HD fetched every picture of all 13, 202
  requests, then the session hit the fixed 240 s album-step deadline
  (`outcome=deadline`) before Artist V's own set was complete. Result:
  PARTIAL, no receipt. Afterwards Artist V has a catalog ID and no receipt,
  so it counts as "unconfirmed": the hint no longer counts it, and nothing
  finishes it.
- **Avenged Sevenfold: "Pictures are waiting: the Zune HD stayed busy …"** It
  was the very next session. The stream open answered `0x2001(0,0,2)`, but the
  HD never started PPP (`ppp=1 lcp=0/0 ipcp=0/0`, 0 requests) and the session
  sat the full 240 s. The artist was organized with its catalog ID and recorded
  as waiting. Every later session in that sync completed. This matches the
  October 27 harness finding: a session cut by its deadline mid-transfer leaves
  the HD unable to start the next one.
- Waiting artists are only answered inside other sessions. Correction
  (November 11, from the same log): the HD asked for Avenged Sevenfold in
  the very next session (18:55:33, "pictures delivered when the HD
  refreshed it"); its waiting record was cleared. The warning shown during
  the sync was right when shown. Artist V, PARTIAL without a record, was the
  case nothing finished.

Planned fixes (week of November 2):

1. Keep an album-step session open while the HD is still requesting: extend
   the deadline on activity, with a generous hard cap, or scale it by the
   number of other artists the session answers. Never cut mid-transfer if
   avoidable. When PPP has not started after about 30 s, end the session
   early instead of waiting 240 s, and pause before the next session, as for
   busy opens.
2. Give waiting artists (`hd-art-pending/`) and partially delivered artists
   their own session at the next sync, even with an empty queue, as repaired
   artists already get. A partial set should be finished, or offered again,
   rather than left "unconfirmed".
3. Test on this second HD: Artist V and Avenged Sevenfold are the cases to
   finish.

Also seen in this sync: in the third session the HD fetched catalogs of 7
other artists and got every image for 1 (catalog refreshes; receipts kept).

## October 27 (night): full music sync test

At the user's request ("do a full music sync test"), with build `e87b87d`, on
the HD as the repairs left it (182 songs, 12 albums, 7 artists, all with
catalog IDs; nothing cleared): Music → "+ all music" queued 804 songs (the 145
library songs already on the HD were recognized and left out; the user's
starred-podcast episodes were taken off the queue for this connection so the
test stayed music only). The 11 damaged FLAC files of one album stay excluded as
damaged; a second copy of that album added to the library the same day passes
`flac -t` for all its files and was synced. MusicBrainz answered 503 now and
then during the run; it cost nothing, since every artist's set was already
saved.

- 804 songs sent, 0 failed, 0 skipped (02:08 to 03:00 UTC); 51 albums, 0
  failed (48 new, 3 existing albums gained songs).
- 25 artist sessions, every one complete (open and close `0x2001(0,0,2)`), 139
  images acknowledged, 14–53 s each; 2 artists already on the HD (with their
  pictures) only gained songs. Various Artists, which never had pictures, got
  its first album's cover (the October 27 fallback). In the first session the
  HD also fetched the catalogs of 3 artists it already had pictures for, without
  their images; their receipts stay.
- Whole sync 68 minutes; summary 804 songs, 25 HD artist sets.
- Afterwards (app closed, read-only): 1,169 objects, of which exactly 877 are
  new (804 songs, 48 albums, 25 artist entries) and none of the 292 before is
  missing; 986 songs, each in exactly one album, none "Unknown Artist"; 60
  albums; 32 artist entries, all with catalog IDs and a delivery receipt, and
  the HD's ZMDB artist table lists all 32; all 1,046 artist links point at a
  live entry with a matching name. 2.86 GB free.

## October 27 (night): the first album's cover for artists nobody knows

User decision: "on the artists that are not recognized as real artists.... use
the image they have for their first album cover." The picture order is now:
pictures found online; else the user's library artist picture; else the cover
of the artist's first album. The cover is used only when the providers do not
know the artist or have no pictures for it (`needsMatch`, `noArtwork`); a
provider outage, or a recognized artist whose downloads fail, waits for the
provider, so a real artist never keeps a cover by accident. Explicit Find
pictures looks again, as for the portrait fallback.

- **Which cover.** The artist's albums in the library, earliest year first,
  then title, albums without a year last; the first that has a cover (the one
  Zuuned shows and sends, custom covers included). An artist whose music is not
  in the library (only on the Zune) gets the same choice from the HD's own
  albums: after the artist list, the worker reads, read-only, the cover of the
  first such album (`doReadHdAlbumCovers`: one ZMDB read, then
  `zune_grab_thumb` per artist) into owner-only
  `hd-art-device-covers/<sha256(serial)>/`. Only artists with no portrait, no
  library cover and no saved set are read, so a big HD costs no reads after the
  first connection; an unchanged cover keeps its file.
- **Nothing else changes.** The cover stays out of the discovery key, so every
  artist that already has a set keeps it (and the HD's receipt for it). A set
  made from a cover records the cover's revision (size and time for a library
  file, content hash for one read from the Zune) and is made again, with the
  same catalog, set and slot IDs, when the cover changes. A cover that arrives
  after a failed lookup does not wait out the five-minute retry delay.
  Customize → Zune HD says "Using the cover of <album>".
- **Gates.** Discovery 117 checks (22 new), worker 157 (7 new: first-album
  choice by year and name rule, owner-only file, unchanged file kept, no
  temporary file left, nothing written to the Zune, never another Zune),
  Customize QML 73, full `ci/check.sh` 57 of 57.
- **Hardware (the user's HD, real profile, same night).** The seventh artist
  (no songs in the library, no provider match) got a set from its album's
  cover as read from the Zune (480×480 background and thumbnail); the hint
  showed "1 artist on the zune is missing pictures", the review 37 songs and 1
  album. The sync moved 38 links in 4 s, and a session of its own delivered
  both pictures in 17 s, clean close; "Sync completed in 25s · 1 HD artist set
  received". Afterwards (app closed, read-only): 292 objects, 7 artist entries
  with catalog IDs (exactly the seven old ones replaced, nothing else added or
  missing), all 194 song and album links on a live entry with a matching name,
  and the HD's ZMDB artist table lists all 7 again. The next connection read no
  cover and offered nothing.

## October 27: pictures for artists already on the HD (repair)

The HD asks for an artist's pictures only when its artist entry is created
with the catalog ID, so a picture set never reached artists synced before HD
artwork, synced while a session failed, or whose pictures changed later. At
the user's request ("app keeps the plan, skip undo for now, build it") Zuuned
now repairs such artists with libzune's `zune_hd_art_replace_*` (libzune
`docs/HD_ARTWORK_API.md`, October 27): a new same-named entry with the catalog
ID, the artist's albums and songs moved to it, nothing deleted or sent again;
the HD drops the old entry when it next connects.

- **Hint** (device panel, HD only): after each connection the worker lists
  the HD's artist entries (`zune_hd_art_list_artists`, read-only, 0.2 s for 11
  entries). An entry is offered when Zuuned has pictures for it (manual set,
  pictures found online or the user's Zuuned art) and the HD has none from it:
  no catalog ID ("no pictures on the zune"), a catalog ID with no delivery
  receipt and not waiting ("may show older pictures"), or a receipt for an
  older revision ("pictures changed"). Placeholders, duplicate names, artists
  already in a repair and waiting artists are never offered. Artists without a
  prepared set get a background lookup, so the count fills in.
- **Review** (`HdArtistRepairSheet`): the worker plans every offered artist
  with one read of the HD (`zune_hd_art_replace_plan_many`, read-only) and the
  sheet lists each with its exact songs and albums; refusals show libzune's
  reason. Artists with no pictures on the HD start ticked, the others are the
  user's call. The new entry gets the set's own catalog ID unless another
  entry carries it (then a fresh one).
- **Confirm** saves one owner-only record per artist in
  `hd-art-repair/<sha256(serial)>/` with the exact plan, written with file and
  directory fsync before any run (`src/artwork/HdArtistRepairRecords.h`).
- **Sync** runs at the album step before any album is linked
  (`DeviceWorker::runHdRepairs`, `src/DeviceWorkerHdRepair.cpp`): unfinished
  runs first, then artists with music in this sync, then the oldest, at most
  24 per sync (every later session must answer every waiting artist, 63 at
  most). Each record is marked running before the batch
  (`zune_hd_art_replace_run_many`); a complete repair records the new entry
  and makes the artist waiting (`hd-art-pending/`, so every session answers
  its catalog); then one CleanDataStore. A sync may run for repairs alone.
  - Albums of a repaired artist link to its new entry. An artist whose repair
    has not completed (approved and not yet run, a refused write, or a refused
    plan after an earlier write) gets no album links until it does; its songs
    keep their album repair record. Unreadable records hold every album.
  - A lost answer (transport uncertain) stops the album step, closes the
    connection and asks for a reconnect; the next sync finishes the repair.
  - While the old entry is still there, the repaired artist has no session of
    its own; every session answers it first among the others. Afterwards the
    worker opens sessions for repaired artists not yet served (earliest entry
    first, 360 s, READY proves the new entry from the artist list), each
    answering every other waiting artist, while they bring new pictures; at
    most two sessions per artist in all. Every picture taken: the delivery
    receipt is saved and the record is removed. After that the artist only
    waits to be asked in other sessions, without a report each sync.
  - A repaired artist whose new entry is gone while the old one is there is
    held for review; one with neither entry left ends its record.

Hardware (HD, `hwtest replace-*`, test objects only, same day): a batch of two
survived two killed runs; on the same connection as a repair, a session for a
new artist that also answered two repaired artists delivered all 8 images to
each. The HD asks for each new entry once, in order, in the following sessions;
an artist answered "not found" is lost (it needed a second repair), and one cut
off partway mostly stays partial. The exact baseline was restored after each
test.

**Through the app (HD, same day, a throwaway profile whose library knew only
two ordinary test artists' manual sets, so none of the user's artists could be
offered):** the panel showed "2 artists on the zune are missing pictures ·
review"; the review listed exactly x (3 songs, 1 album) and y (2 songs, 1
album), ticked; "repair 2 artists at next sync" saved two owner-only records.
"sync now" with an empty queue: the batch moved all 7 links in 7 s ("Giving
artists new entries for their pictures"), then one session of x's own, which
answered y as well: all 8 images of each, 34 requests, clean close, 114 s.
Both records were removed, nothing waited, both receipts were saved; "Sync
completed in 2m 2s · 2 HD artist sets received". After reconnecting nothing
was offered and the old entries were gone (9 artist entries: the user's 7 and
the two new ones). Cleanup and verify: the exact baseline (292 objects, ZMDB
counts and field digests).

**The user's own artists (HD, same evening, the real profile, at the user's
request):** the HD held 182 songs, 12 albums and 7 artist entries, none with a
catalog ID; Zuuned had pictures for six (three found online, three from the
user's library artist art). The hint read "6 artists on the zune are missing
pictures"; the review listed the six with their exact counts (145 songs, 11
albums in all), ticked. The saved queue held only a podcast meant for another
Zune; it was set aside for this sync and put back afterwards. "sync now": the
batch moved all 156 links in 4 s, then one session of the first artist's own
answered the other five as well: every image of all six (27 in all), 101
requests, clean close, 136 s. All six records were removed; "Sync completed in
2m 28s · 6 HD artist sets received"; after reconnecting nothing was offered.
Read-only checks afterwards: still 292 objects, exactly six artist entries
replaced (six new ones with catalog IDs, the six old ones gone) and nothing else
added or missing; every song and album points at a live artist entry whose name
matches its own artist, with the per-artist counts the review showed; the
seventh artist (no pictures in Zuuned, its music not in the library) kept its
entry, 37 songs and its album untouched.

**Finding: the HD's database lists only artists with a catalog ID once any
has one.** With the two repaired test artists on the HD, its ZMDB artist table
held only those two; the user's 7 artists (no catalog ID) and a further
ordinary test artist made afterwards were not in it, though every album kept
its artist name and no song read "Unknown Artist". With the test artists
removed it listed all 7 again. On October 23 the same table held 29 of 30
artists (Various Artists, the one without an ID, was missing). After the
user's six were repaired the table held exactly those six: the seventh, which
has no catalog ID, is not in it, though its album still names it. Whether the
HD's own Artists screen follows this table is not yet checked on the screen;
if it does, an artist without a catalog ID disappears from it as soon as
another artist has one, and every artist would need one.

Gates: worker suite (`tests/hd-artist-art-worker/`, with the repair cases:
repair with the artist's own music, repair-only sync, refused plan, lost
answer, refused write, unreadable records, the 24-artist limit, a missing new
entry, an artist removed from the Zune, two sessions at most, the review jobs,
and the engine's hint, review, confirm and marker); libzune
`tests/run-hd-artist-replace.sh` (11,868 checks).

## October 24: the same build on a Zune 120 (Classic)

At the user's request this branch was checked on the Zune 120 (Draco; earlier
records call this unit the Zune 80). Nothing HD-specific ran on it:

- libzune harness pass (reads, writes, album, playlist, partial references,
  photos, gates, podcast and audiobook, torture, abort, 400 MB stream,
  reconnects): every step passed and the device matched its baseline exactly
  after each. The one failure is the by-design `zune_forge_artist` (Classics
  have no artist objects).
- App sync of a four-song album: `album check: 0 songs on the Zune without an
  album`, four songs sent, the album created with its cover, no artwork
  session; removed through the app, exact baseline afterwards.
- Album repair on a Classic: two test songs uploaded without an album object
  were filed by the firmware under its own album object, named from their
  album tag (GetObjectInfo 0x2002; the device database counts it). The connect
  reported both as without a real album and rebuildable; the repair-only sync
  created the album under the same name (accepted) and restored one song's
  genre and track number. After the re-index the firmware's album was gone (no
  duplicate) and a fresh check found 0. Test objects removed, exact baseline.
- Fixed: the queue's "last sync" line showed the last sync of any Zune (here
  the HD's "29 HD artist sets received"). The record now carries the Zune's
  serial and the line shows only while that Zune is connected; records written
  before this change show as before.

## October 23 (evening): the whole library in one sync, every artist's pictures

At the user's request ("clear the zune run the test again") the HD's music was
cleared again: 868 songs, 52 albums and 30 artist objects, every song mapped
to a library file first; podcasts and videos were kept. Then the whole library
went through the app in one sync (Music → "+ all music", sync now), with the
afternoon build:

- 868 songs sent, 0 failed, 0 skipped (about 50 minutes); 52 albums, 0 failed.
- 29 artist sessions, every one complete (status OK, open and close
  `0x2001(0,0,2)`), 156 images acknowledged in 13–49 s per artist (sessions
  28–54 s): 19 artists with pictures found online (3–8 images), Adele's manual
  set (7) and 10 artists with the user's Zuuned artist image.
- One busy refusal, the sixteenth session: its stream open answered
  `(0,65536,2)` 0.41 s after the previous close, the reply that stopped the
  morning sync. libzune closed the stream, waited 5 s, and the reopened session
  delivered all of that artist's images. This is the in-session retry's first
  hardware run.
- Readback after the re-index: 29 of 30 album artists carry their set's
  catalog ID (DA97); every song sits in exactly one album and links to its
  album artist; no song reads "Unknown Artist" or "Unknown Genre". The ZMDB
  artist count equals the artists that have a catalog ID (29; 13 after the
  morning sync).
- The HD asked for no other artist in these sessions (no refresh), so the
  multi-catalog answers were not exercised.

**Picture rule (user, confirmed again):** pictures found online first;
when none can be found, the artist art the user has in Zuuned (the custom or
cached library portrait, `_localArtistPortrait`), as background and thumbnail.

**Limit: Various Artists** (the compilations, 161 songs) has neither: no
provider match and no Zuuned image, so its artist object was created without a
catalog ID and the sync reports "Various Artists: Artist needs a match". An
image assigned later reaches the HD only with a new artist object (the HD
never fetches an artist enrolled after creation): those albums would have to
be removed and synced again.

## October 23 (afternoon): a busy HD no longer costs the rest of the sync

**What failed.** The re-sync after the music wipe gave 13 artists their
pictures and 17 none. The ninth session's stream open was answered
`(0,196608,2)`; the worker took that as "the network did not start", skipped
every later session and organized those artists with ordinary objects (no
catalog ID). Nothing in the app asked for their pictures again.

**Root cause (hardware, `hwtest hdart`, synthetic artists only).** The reply
is the HD still being busy after the previous session; Zuuned reopened within
0.2–0.6 s. The harness reproduced `(0,196608,2)` after 14 clean sessions (112
images, 6.05 MB, no sync notices), and the same session opened normally after
a 10 s pause. It is not an image, byte or session limit (the app failed after
8 and 10 sessions). Details: libzune `docs/HD_ARTWORK_API.md`.

**Now:**
- libzune retries a busy open after 5, 10, 20 and 40 s inside the session.
- A session that still cannot start no longer skips the rest: the next artist
  tries again; only two failed sessions in a row skip later artists' sessions.
- An artist whose session never started is organized with its catalog ID
  (`zune_hd_art_ensure_artist` outside a session) and recorded as waiting in
  `hd-art-pending/<sha256(serial)>.json` (`src/artwork/HdArtworkRecords.h`).
- Every session answers the catalogs of the other artists this sync has, plus
  every artist this Zune was offered or is waiting for (SyncEngine pins their
  current sets as `_hdOtherCatalogs`; the worker reuses their advertised IDs)
  through `zune_hd_art_serve_with`. The HD refreshes artists it already has in
  some sessions (alphabetically, seven catalog endpoints each) and asks for an
  artist created without pictures then; a single-artist session answered all
  of those 404. A waiting artist whose pictures are all acknowledged that way
  stops waiting (and gets a receipt when its identity reads back).
- Each session logs its open, mode-end and close replies; HTTP request lines
  log at WHISPER.

**Limits.** The HD alone decides when it refreshes artists: in the harness it
asked for an artist created without pictures in the next session after its
creation, and never again on a plain reconnect or after CleanDataStore. A
waiting artist is answered only in a sync whose album step runs at least one
artwork session. The 17 artists organized this morning without catalog IDs
are not waiting artists. Enrollment does not bring their pictures: a test
artist made the same way (ordinary object), then enrolled and re-indexed, got
no request in the next three sessions nor in a new connection's first session
(240 s). Only an artist object created with its catalog ID is fetched (in its
own session, or in the next one when created outside a session). Those 17
need new artist objects: a fresh sync, or a repair that replaces each artist
object inside a session and relinks its albums and songs (research "B",
October 21: 8/8 images, audio unchanged); neither is automatic.

**Damaged files are never songs** (one album's FLACs: their first
8.8–512 KB zeroed, so FFmpeg opened them by extension alone and decoded from
the first frame it found; four synced without their start or tags). The
scanner's parser version 2 requires an audio container at the start of the
file after any ID3v2 tags (`src/library/AudioHeader.h`: FLAC, Ogg, MP4, WAV,
AIFF, ASF, APE, WavPack, Musepack, TTA, MPEG/ADTS; an MP3/MP2/AAC with junk
before its first frame still plays if the probe found a duration). A damaged
file is recorded with its reason; an unchanged one an older parser accepted
loses its song row, while a file that changed keeps its song (a rewrite may
be in progress) until it reads as audio. Settings → Library lists "Damaged
songs" separately, and sync preparation refuses a damaged file whatever the
queue holds. Unchanged diagnostics are no longer logged on every scan.

**Unknown Artist.** libzune's ZMDB reader now reports the HD's own placeholder
key (16 spaces and `{09316835-3188-481c-a359-0f8d2a937ac8}`) as "Unknown
Artist", "Unknown Genre" or "Unknown Album", as MTP does; on the real HD that
was 4 song artists and 180 song genres.

Gates: worker 116, music import 61 (new damaged-file cases), libzune public
API 157, image server 2,682, ZMDB 62 checks.

## October 23 artwork never stops music; album repair; stable picture IDs

**Outcome of the October 22 606-song reproduction** (listed as pending below):
the HD did not freeze. Every song uploaded; the album step then opened one
network session per artist. Ten sessions opened and closed normally: nine new
artists acknowledged every picture in 25–45 s each, and Billie Eilish (already
cached) requested none of hers and used the whole 240 s. The eleventh open
(Artist S) was answered `0x2001` with parameters `(0,65536,2)` instead of
`(0,0,2)`, 0.39 s after the previous close (other gaps were 0.22–0.61 s). libzune
classified that as uncertain transport, sent no close, and the worker stopped:
21 of 33 album buckets (347 songs) were never created. The app kept showing the
Zune as connected until an eject three hours later, and closing the app eight
seconds after the next connect aborted it (`QThread: Destroyed while thread ''
is still running`: the device thread was still reading). A 12-cycle soak the
same evening opened every session with `(0,0,2)`, so eleven is not a fixed
limit; the reply's meaning is unknown. Evidence:
`build/hd-art-evidence/root-check/reproduction-2026-10-22/` (private).

Changes, software-tested and not yet run on hardware:

- **libzune:** a complete OK reply to the stream open with an unseen shape is
  `tunnel-open-unexpected`, not uncertain transport. Only the stream close is
  sent (the stream mode never started). An accepted close keeps
  `safe_to_continue` and `network_closed` true; a refused close is unclean; an
  odd close reply stays uncertain. The error text carries `reply=0,65536,2`.
- **Worker:** once a session fails before READY with the transport still
  usable, later artists in the run skip their sessions (report status
  `skipped`, a warning) and their albums are created the ordinary way. A cached
  artist that requests nothing does not count as a network failure.
- **Album repair (revised after the hardware tests below):** the Zune HD
  files any song without an album object under its own "Unknown Album" the
  moment it arrives: an album object whose GetObjectInfo it refuses (`0x2002`).
  The song then reads back AlbumName "Unknown Album" and Artist "Unknown
  Artist", and a later re-index also resets Genre and Track ("Unknown Genre",
  0). The device therefore cannot say which album such a song belongs to.
  `zune_get_orphan_tracks` ignores references from album objects that refuse
  GetObjectInfo (a lost answer fails the check), and `zune_rewire_track`
  restores Genre and Track. Zuuned records every song it sends (item ID,
  title, album artist, album, genre, track, disc) in
  `album-repair/<sha256(serial)>.jsonl`, owner-only, until a later check finds
  the song in a real album. Each sync's start-of-sync check rebuilds only songs
  whose item ID and exact title match a record (IDs can be reused), restores
  genre and track number where they differ (genre compared without case: the
  HD stores it in lower case) and leaves unrecorded songs alone. Albums go
  through the normal forge, older songs first in handle (upload) order. At
  connect, when the lenient album list leaves songs unmapped, the worker runs
  the strict check and `DeviceService.albumRepairHint` counts only recorded
  songs; the queue then shows "N songs on the zune have no album · sync
  rebuilds them" and Sync runs for that alone. The last-sync report and line
  add `albumsRebuilt`, `songsGivenAlbums`, `songsWithoutAlbumUnrecorded` and
  `albumCheckWarning`. Albums and artists are only created or merged, never
  deleted.
- **Connection state:** a worker-initiated sever (uncertain HD transport) now
  clears the connected state: "Disconnected after a device error — reconnect
  the Zune".
- **Closing:** while a sync or another device operation runs, closing the
  window asks first (`QuitGuardSheet`); "stop sync and close" cancels and closes
  once the device is free. On exit DeviceService requests abort and waits for
  the device thread (30 s, then until it finishes) instead of aborting the
  process after 5 s.
- **Stable picture IDs:** thumbnail and gallery IDs belong to their slot and
  survive new pictures, rediscovery (downloads land in fresh temporary paths,
  which used to mint new gallery IDs every time), identity corrections and the
  portrait fallback. `galleryIds` keeps every slot ID a set has given out. The
  first manual edit of an automatic artist takes the automatic set's catalog
  and IDs (it used to mint all new ones). The worker records the IDs each Zune
  was offered per catalog GUID in `hd-art-advertised/` (owner-only, keyed by a
  serial hash) after any session that reached READY, and serves those IDs
  again. Replacing a slot's bytes under its ID is how TEST 03/04 reached cached
  artists; new IDs for a cached catalog only produce 404s.

Gates: libzune network probe 306, public HD API 137, orphan tracks and
`rewire_track` 21 (ASan/UBSan), exported symbols 119, API reference and TOC
current, enrollment 115, image server 2533; app HD worker/engine 106, artwork
store 70, discovery 95, Customize Apply, spoken native 238 and the full
`ci/check.sh` (57 steps) pass.

**Hardware, October 23 (Zune HD, this build, the user asleep and the device
left attached for testing):**

- Read-only baseline: 1,014 objects. The strict check found the
  reproduction's 340 songs in the HD's own Unknown Album (handle `0x060004D4`,
  GetObjectInfo `0x2002`) with placeholder tags; only titles, durations and
  sizes survived. Connect with the first design counted them as repairable
  but the sync could not rebuild them, so the record above replaced it.
- Two test songs uploaded without an album were filed under that album in the
  same session; one given a real album left it. Cleanup restored the exact
  baseline.
- Rehearsal through the GUI: two recorded test songs, a repair-only Sync from
  an empty queue, one album rebuilt with both songs, their album tags, artist
  link and track numbers correct; cleanup restored the exact baseline.
- The 340-song record was built from the reproduction's send log: handles are
  assigned in upload order, and all 340 device titles matched exactly. The
  repair-only Sync rebuilt all 21 albums (`forge done: 21 ok, 0 failed`): 340
  of 340 songs are in exactly one real album with the right album tag and an
  artist link, 227 of 227 recorded genres and 319 of 319 track numbers were
  restored, and the firmware then removed its Unknown Album. Inventory: 1,041
  objects (21 albums and 7 artists added, the firmware album gone, no baseline
  object lost, no artist name repeated); ZMDB 918 songs, 58 albums, 35 artists. Six new artists received
  their complete picture sets; an existing artist that requested nothing used
  the full 240 s. The HD reconnected normally afterwards.
- Closing the window during a connect showed "ZUNE IN USE"; "close when done"
  waited for the device thread and exited cleanly.
- Cost: the connect-time check read every unalbumed song's tags, about 10 s
  for 342 songs.

Still to prove on hardware: the stream close after an unexpected open, the
network-failure skip, and whether cached artists re-request pictures under
kept IDs.

## October 22 standalone research resume point

Read the [HD artwork session handoff](../libzune/docs/HD_ARTWORK_HANDOFF_2026-10-22.md)
for the current device state, scoped fixtures, exact original-art backups,
multi-catalog/refresh findings and safe next steps. The current user target is
the **artist background behind Now Playing**. Album covers were changed through
an assistant misunderstanding and restored; do not continue that cover test.
The isolated hardware results do not certify the app freeze or completion UI
issues below as fixed, and do not imply the prototype is integrated into Zuuned.

## October 22 post-sync frozen HD incident: unresolved

Recovery update: holding the top Power button restored the player. The user
then explicitly requested a remaining-library reproduction. The same executable
was relaunched without code or setting changes. Normal app inventory succeeded;
the GUI's + all music action admitted 606 music rows, approximately 6.1 GB, with
5.6 GB projected free. Sync began at 07:28 CDT. Timestamped app output and a
device-address-filtered USB capture are recording under
`build/hd-art-evidence/root-check/reproduction-2026-10-22/`. The capture is private,
uses 4096-byte packet snapshots (large payloads may be truncated), and is bounded
to eight 64 MiB files and two hours. No simultaneous CLI device access is used.
The local read-only watcher preserves the final report and flags transport
failures. Reproduction outcome: no freeze; the album step stopped at the
eleventh artist session (see October 23 above). Physical-screen health after
that run was not separately checked.

The user reports a black screen and no response to physical buttons after the
latest sync. Do not treat the faster artwork completion as hardware-certified.
The retained GUI log and last-sync report show 93 songs, five albums, zero
reported transfer failures, and full artwork/biography acknowledgments for Jelly
Roll (5 images), Artist M (3), and Post Malone (8). Idle-proxy closure ran for
each artist. A subsequent storage read succeeded, CleanDataStore returned OK,
and the session closed. On reconnect, MTPZ confirmation timed out after 60 seconds;
device-info, property, storage and library requests then failed. The app still
displayed an unknown connected device, which is misleading after transport loss.

At 07:06 CDT, host enumeration still identified VID/PID 045e:063e while Zuuned
was closed. No additional device commands, reset, deletion or sync were initiated
for this investigation. Normal Power-button restart was recommended; recovery
outcome is pending. The recent tunnel-closure changes, content processing and
re-indexing remain hypotheses, not established causes. Protocol ACKs and a clean
host session do not establish firmware UI health or persisted-content validity.

Private immutable evidence copies are under
`build/hd-art-evidence/root-check/frozen-hd-2026-10-22/`. Preserve device content
for inspection after recovery. Do not launch another automatic artwork test to
reproduce this until the player is responsive and the next test is scoped.

## October 22 artist completion and repeat-sync receipts

Music queue rows remain visibly unfinished while their artist's HD artwork is
being delivered. The underlying audio outcome stays verified for recovery and
deduplication; artwork warnings never re-arm uploaded songs. Collapsed albums
show `finishing artist sync`, and incomplete artwork remains visible for review.
The overall bar reserves completion until organization finishes and pulses
during artwork work. Image counts mean acknowledged images, not final sync success.

Successful, safely closed artwork sessions now save a private delivery receipt
under the profile's `hd-art-delivery/`. Before skipping a later artwork session,
the worker reads the live artist snapshot and compares device serial, handle,
persistent ID, exact wire names, storage, format, DA99 and DA97, plus the local
revision and a fingerprint of every prepared image and biography. Music album
and track linking still runs. A DA97 binding alone is not cache evidence. Missing
or malformed receipts, changed content, recreated artists and enrollment recovery
do not qualify. A replacement attempt invalidates the previous receipt, even if
that replacement only partially transfers. Receipts require a nonzero persistent
ID and are never created from partial, cancelled or uncertain delivery.

This cannot detect arbitrary pre-existing firmware artwork from another app or
an earlier build without a receipt. Unknown cache state stays unknown. No artist
or song is deleted to force artwork requests.

libzune also closes an idle established proxy connection after every configured
image and optional biography has been acknowledged and the existing three-second
quiet period has elapsed. It uses normal TCP FIN/ACK handling before PPP teardown;
partial requests and outstanding responses are not interrupted. This addresses
the idle proxy that could otherwise hold an 8/8 session until the 240-second
budget. The no-request timeout is unchanged. Faster closure remains a hardware
retest gate, not a claim based solely on fixtures.

Verification: native worker/engine fixtures pass 85 checks, including repeat skip,
recreated identity, edited content, failed replacement, queue completion and stale
result rejection. Production queue QML passes 14 cases and artwork status passes
13. Libzune API/enrollment/image server suites pass 133/115/2533 sanitizer checks.

## October 22 physical HD sync percentage candidate

The user confirms on-device percentages work on the 30, 80 and 120. HD Windows
captures use zero-based indices, while the app previously sent one-based values
to every model. libzune now translates its one-based API index only for the HD;
Classic packets and app queue ordering are unchanged. Added normal-verbosity
`[sync-notify]` response logs and 48 sanitizer checks. See libzune's
[wire investigation](../libzune/docs/ZUNE_VENDOR_OPS.md#october-22-hd-only-notification-candidate).
This is separate from the app island's artwork status. The user's subsequent
real sync still showed no HD-screen percentage despite `0x2001` acknowledgments
for all notifications, including wire indices 0 through 10 of an 11-song sync.
The encoding correction is therefore insufficient to restore the physical
display. The cause remains unresolved; Classic behavior is unchanged.

## October 21 artwork progress in the sync island

The existing Zune sync island now shows the current artist and a wrapped status
for preparation, checking, connecting, organizing, waiting for device requests,
sending images, optional biography, finishing and cancellation. Image counts
reflect distinct HTTP acknowledgments only. An activity pulse means the operation
is still running, not that bytes are being received. Full image counts do not
imply the device session has finished. Cancel stays available in the normal sync
controls. No artwork queue entry, extra Sync action or timeout change was added.

Native notifications retain serial, connection-generation and forge-run guards.
Cancelled work cannot replace the cancelling display; result/finish clears live
state. Preparation is shown before the worker takes over. Libzune emits the
post-READY progress snapshot even before the first HTTP request, keeping the
existing public ABI. The buildable public example now prints progress too.

The preceding user GUI sync passed: 23 tracks, four albums, zero failures;
Avenged Sevenfold 8/8 images, Artist R 2/2, Artist C 6/6. Each artwork session
closed safely with status OK. The user confirmed the sync worked well. Existing
cached-artist refresh remains limited, and automatic biographies remain planned.
Verification: 120 libzune API, 115 enrollment, 294 tunnel and 69 native worker/
engine checks pass. The production status component passes 13 QtTest cases,
including all phases and long artist names at 180 logical pixels. All public C
examples build; generated API reference and TOC checks pass. The next live-sync
visual check remains separate from those prior hardware results.

## October 21 missing artist-folder correction

A normal Zweihänder sync uploaded 79 tracks, but artist artwork initialization
rejected the device because it had no `Artists` association. The missing folder
was incorrectly classified as uncertain transport, stopping all seven album
buckets. Live read-only inventory confirmed only two podcast associations.

libzune now uses its ordinary storage-root artist location after complete,
unambiguous proof that no Artists folder exists. Existing verified Artists
folders retain their prior behavior. Read failures and ambiguity still prevent
creation; actual transport errors still stop the session. Fresh artist readback
checks its parent, storage, format, name and catalog GUID. Error text identifies
the failing stage and preserves any returned handle/write evidence. No shared
folder creation or automatic content deletion was added.

Software gates: 115 public HD API sanitizer checks, 115 enrollment checks and
61 production worker checks passed. The native app builds. The native worker hardware repair reused the exact 79 uploaded handles after a
read-only match of the complete unique-title/track-number set against the upload
log. It restored all seven albums and their covers without uploading/deleting
audio. A fresh scan reports 79 tracks, seven albums and one artist; handles,
file sizes, titles and track numbers are unchanged. This scoped recovery is not
a title-only general dedup rule.

The first repair connection did not reach network READY, but closed safely and
completed ordinary music organization. A controlled idle USB reset allowed the
next session to reach READY, verify the root-level artist, journal its catalog
binding and accept re-indexing. That session received one catalog HTTP request
but zero image requests/acknowledgments. It is partial, not delivered. An
unready session now reports IO_ERROR with handshake diagnostics instead of
misleadingly suggesting cached content. Repeated connection/image behavior and
on-screen presentation remain separate from the folder-validation fix.

Fresh-artist hardware gate passed with Adele / Skyfall through the production
native transcode and DeviceWorker methods. The root-level artist was created and
read back strictly; the HD acknowledged the background, thumbnail and all six
gallery images (8/8). Public status OK, network closed, no reconnect required.
The two new MP3s were extracted byte-for-byte with matching SHA-256 hashes.
The final scan reports 81 tracks, eight albums and two artists, preserving the
original 79 tracks. Biography text was empty; endpoint acknowledgment does not
prove automatic biography content. Visual presentation on the HD remains the
user's check. Zweihänder cache refresh was not achieved and is not implied.

## October 21 portrait fallback and additional provider pictures

An unresolved or unavailable HD lookup can now use the original artist portrait
already cached for the local library, including a custom portrait. This fallback
is prepared as the HD background and thumbnail using the normal crop/encoding
profile. It does not use album covers, placeholders or desktop print effects.
The source is read off-thread as a bounded regular file, with revision/inode/time
checks before and after reading. Original library bytes remain unchanged.

`fallbackSource=libraryArtistImage` and `discoveryStatus` preserve the distinction
between a usable picture and a confirmed online match. Customize explains that
it is using the library picture and whether matching or the provider needs
attention. No artist identity or biography is inferred from that image. Explicit
Find pictures retries a fallback result; ordinary warm-cache requests reuse it.
Portrait completion/replacement updates the request context. Manual HD sets and
explicit automatic-discovery disables retain priority. Already pinned sync
snapshots cannot be replaced by a late portrait.

For a MusicBrainz-matched artist, an explicit Deezer relationship now supplies an
additional portrait even when Fanart succeeds. A slot in the bounded gallery,
thumbnail candidates and background fallbacks is reserved for that alternative.
Sources retain the actual Deezer ID and linking MusicBrainz ID. Missing/conflicting
relationships never trigger a guessed same-name Deezer search. Provider failures
preserve usable pictures from the other provider. Direct MusicBrainz image links
are not scraped: they may point to HTML pages rather than image bytes.

The automatic discovery fingerprint uses algorithm version 2, so old prepared
automatic sets refresh for the expanded sources. Saved manual sets are unchanged.
All delivery remains part of normal music sync, with no separate artwork rows.

Verification: 88 discovery, 117 provider, 71 QML and 60 integrated worker
checks passed, plus all 72 native Customize assertions. The native fixture
confirms the actual LibraryService passes its local portrait to an unmatched
HD artist preview without enabling discovery, mutating identity or accessing
USB. The native build passes. Biography fetching remains unimplemented.


### Automatic biography follow-up (planned, not implemented)

Biographies currently remain user-provided. Proposed native pipeline:

1. Require a resolved artist MBID, then follow its explicit Wikidata/Wikipedia
   relationship. Never guess a biography from a common artist name or image.
2. Fetch a short plain-text introductory biography through the documented
   Wikimedia summary service. Cache page identity, revision/source URL and
   attribution alongside the text; respect the source's reuse requirements.
3. Fit text plus attribution within the existing 4096-byte UTF-8 limit and show
   the result in Customize → Zune HD for editing. Do not use MusicBrainz editorial
   annotations as biographies.
4. Preserve manual text and deliberate clears. Automatic biography provenance
   must be independent of image selection so choosing pictures does not freeze or
   overwrite the wrong text. Save and sync through the existing catalog path.
5. Report no biography/match needed/provider unavailable separately. A missing
   biography must not block the local-portrait fallback or ordinary music sync.

MusicBrainz documents its Wikidata relation as the source for Wikipedia summaries:
https://musicbrainz.org/relationships/artist-url . A local computer fetches and
caches the content, then sends it through the existing USB catalog responder;
this design requires no Zuuned-hosted web service or Wi-Fi on the HD.

## October 21 discovered-picture menu and refresh workflow

Open **Music → Artists → right-click an artist → Customize → Zune HD**.
The tab displays the cached/discovered photos, with **now playing**, **thumbnail**
and **gallery** role selection. Click a photo to assign it to the selected role;
gallery clicks toggle membership, up to six pictures. **Use discovered set**
stages the automatic selection. Local file selection, image drops, gallery order
and biography remain available below. **Apply** saves the draft; browsing and
Cancel do not replace manual choices or change the desktop portrait.

`customizeContext` exposes the saved `hdArtistArt` separately from
`hdArtistArtAutomatic` and discovery status. The request-correlated native preview
API can display alternatives even when a manual set wins for sync. Opening the
tab respects disabled automatic discovery; explicit **Find pictures** permits a
single search without enabling that preference. Explicit retries bypass a failed
lookup's cooldown while retaining warm-cache reuse and in-flight coalescing.
Late results cannot replace an edited draft or update a closed/different artist
sheet. Preview requests perform no USB operations.

The user reconfirmed that the HD does not request replacement images for their
existing artists until those artists are removed and added again. The supported
manual refresh workflow is: save the desired pictures, remove the artist using
the device browser's confirmed deletion flow, allow the device to re-index, then
sync the artist's music again with the saved pictures. Only do this with music
available locally to restore. The menu explains the remove-and-resync step.
This work does not automatically delete/recreate artists or claim that repeated
artwork-only retries refresh the firmware cache. The Adele exception and older
artist failures below remain historical evidence, not a universal refresh claim.

Menu verification: 70 production QML checks, 69 native Customize/Apply checks,
45 discovery checks and a rendered X11/OpenGL preview using cached Billie Eilish
photos passed. The native application rebuilt successfully. These software gates
do not establish new device delivery; no device writes or deletion were performed
for the menu change.

## October 21 automatic artwork as part of music sync

On private `feature/hd-artwork-automatic`, HD artist artwork belongs to normal
music sync. There is no separate artwork queue row, context-menu action or extra
item count. Artist/album/track plus and island drops admit music normally and
start native discovery for admitted artists. Duplicate or rejected songs do not
create extra work. Saved artwork-only rows from the earlier private candidate
are discarded on restore, without affecting saved music or other media rows.

Discovery begins at music admission and also at sync start for restored queues.
Existing manual or cached revisions are pinned for that run. After audio uploads,
the organizing phase allows up to 45 seconds for missing images, then passes the
prepared catalog with the ordinary artist/album buckets to DeviceWorker. Missing
matches, unavailable providers and timeouts become sync warnings; they do not
create failed artwork rows or change a successful audio transfer into a failure.
Cancellation ends the wait immediately. Late results cannot change an active
catalog or restart a cancelled run. Classic music never receives HD manifests.

Native USB ownership remains serialized. Nonzero catalog GUIDs are reused;
zero-GUID enrollment still requires an exact-identity durable journal and checked
indexing. Transport uncertainty stops further device work. No automatic artist
deletion or reconnect is introduced. Existing artists may still need the manual
remove/re-index/music-resync workflow above before firmware requests images.

Current software verification: 60 native worker/integrated-sync checks, 25 music
UI checks and 13 queue checks pass. The native build succeeds. No physical
transfer or deletion was performed for this queue correction.

The earlier artwork-only implementation and physical experiments below explain
the firmware findings. They do not describe the current user-facing queue.

### Current verification and hardware boundary

The current private implementation enables native discovery by default. Manual
sets take priority; an explicit per-artist clear disables automatic replacement
for that artist. The settings preference can disable discovery globally while
retaining manual sets and their transfer actions. Both repositories remain on
`feature/hd-artwork-automatic`; their main branches are unchanged.

| Software gate | Result |
| --- | --- |
| Native DeviceWorker and integrated music artwork | 60 passed |
| Production QML queue interactions | 13 passed |
| Automatic provider discovery, immutable preparation and cancellation | 88 passed |
| Public library artist inspection, enrollment and indexing | 115 passed |
| Public catalog API regression | 87 passed |
| Native HD network regression | 294 passed |
| Spoken sync regression (no USB) | 121 passed |
| Customize QML regression | 71 passed |
| Native manual Customize/Apply regression | 72 assertions passed |
| Provider shutdown regression | 6 passed; worker drain 18 ms |
| Qt crypto provider lifetime | 100 fresh processes passed |

The existing Adele artist accepted an acknowledged background after its zero
catalog binding was journaled and assigned, checked indexing completed, and a
later connection served the catalog. Its artist identity, albums and music were
preserved. This is evidence for one existing artist, not a guarantee that all
cached artists will refresh or that a complete gallery/biography was delivered.
A transport acknowledgment does not independently establish screen display.

The Billie Eilish comparison reached READY with its existing artist handle but
requested no image assets in either the enrollment session or the subsequent
connection. Its original zero catalog binding was restored through guarded
recovery. No artist was deleted/recreated and no audio was reuploaded for these
artwork investigations. The difference between these results leaves firmware
cache refresh as an open hardware gate.

The production GUI/service integration was then exercised with Artist L in an
isolated copy of the local profile, with podcast automatic queueing and cleanup
disabled in that copy. The real artwork-only row prepared eight automatic assets,
journaled enrollment, completed checked indexing and reached network READY. In
the bounded 240-second session the HD requested zero HTTP assets. The application
reported delivery incomplete and retained a retryable failure; no songs, videos,
photos, podcasts or audiobooks were uploaded. Artist L's original zero binding
was restored afterward through exact-identity recovery and checked indexing.

Final readback matches the original 926-object inventory and all captured album
references and track artist links byte for byte. Across all 26 artists, only the
successfully delivered Adele catalog binding remains changed; Billie and Artist L
match their original values. Evidence, recovery journals and GUI screenshots stay
private under `build/hd-art-evidence/existing-artist-2026-10-21/`. The isolated GUI
profile's enrollment journal is historical evidence after restoration, not an
active retry profile. No automatic artist deletion/recreation was used.

Offline Windows captures do not establish an existing-artist refresh operation.
Firmware tracing suggests fresh artist creation explicitly schedules catalog
downloads, while the examined existing-object path lacks that artist branch.
This is a research lead, not a validated external command. Reliable immediate
refresh for older artists remains the release blocker for this workflow.

### Normal-profile startup regression

The final native handoff exposed a startup SIGSEGV in OpenSSL certificate
loading while the UI simultaneously hashed artist-cache keys. The machine used
Qt 6.11.2 and OpenSSL 3.6.4. The call paths are consistent with the concurrent
provider-unload bug discussed in [OpenSSL issue 33002](https://github.com/openssl/openssl/issues/33002);
private debugger output did not provide symbols for every internal frame, so
that correspondence is not a complete reconstruction of the invalid access.

An isolated fixture linking only Qt Core/Network reproduced SIGSEGV without a
retained provider. With the lifetime guard, 100 fresh processes completed 40,000
certificate/public-key decodes and 2,000,000 temporary hashes. This isolates the
concurrency failure from the artwork service and libzune. See
`tests/crypto-lifetime/README.md`; this is a targeted mitigation, not certification
of every crypto backend.

The native entry point now retains an initialized SHA-256 QCryptographicHash
from before application/worker construction until after their destruction. In
Qt's OpenSSL backend that object retains its default-provider reference, avoiding
last-reference unload during temporary cache hashes. It leaves certificate
verification and system libraries unchanged. The normal profile subsequently
opened and connected to the HD without starting a sync. The dedicated offline
crypto-lifetime stress test records the regression gate separately.

## October 21 ordinary GUI sync failure investigation

The public 0.2.1 GUI synced two Adele tracks and their album cover, but the HD
artist-content session returned IO_ERROR with zero image/HTTP requests, no
artist binding attempted, a clean session close and no transport uncertainty.
The ordinary music fallback then created the artist and album. This is not a
successful HD-art delivery, and does not identify bad source images or cache
replacement as the cause. The previous generic error discarded the network
failure reason, preventing diagnosis from the normal application logs.

The private `fix/hd-artwork-session-diagnostics` branches retain the failure
stage and bounded negotiation counters in the library error, with no raw
packets, artist identities, image bytes or biography text. The app records
`readyCalled` and logs the correlated session outcome. Software checks pass:
87 public API checks, 188 network checks and 25 worker policy checks. This is
diagnostic instrumentation; a new hardware attempt is required to identify and
fix the device-side failure. Do not delete/recreate an artist to retry it.

The next user-driven Adele attempt with the diagnostic build reached READY and
closed cleanly, but `zune_hd_art_ensure_artist` refused the existing artist
identity. Zero HTTP/image requests were recorded. Ordinary music sync reused
the same artist handle created by the first attempt and updated the album/cover.
This proves the negotiation failure did not recur in that attempt; it does not
establish its original cause or a working existing-artist refresh. The refusal
is an intentional current API boundary, now exposed as a user workflow gap.
Adding discovery alone cannot resolve it. Safe existing-artist enrollment,
cache refresh and artwork-only retry need their own design and hardware gates.

Private workstream activated by the user on 2026-10-17. Social-service discussion
is tabled. Both repositories use `feature/hd-now-playing-art`, branched from the
verified spoken-media checkpoints (`d6a0d7c` app, `92d3fc8` libzune).
Existing release/default branches remain unchanged by this work.

## October 19 library and application integration

The user authorized promotion of the working experiment into reusable libzune
code and Zuuned, ahead of a separate code-hardening review. The private branch
now exposes `zune_hd_art_validate`, `zune_hd_art_ensure_artist` and
`zune_hd_art_serve` in the public C header. Shared transport/server sources live
under `libzune/src/hd/`; research tools include the same implementation.
See [the public API guide](../libzune/docs/HD_ARTWORK_API.md) and the public-header-only
example `libzune/examples/hd_artwork.c`. `zunetool hd-art-publish` uses that client.

In Zuuned, right-click a **local artist → Customize → Zune HD** to select a
background, optional separate thumbnail, up to six gallery images and optional
biography. This edits a draft; the existing Apply transaction publishes the
HD manifest with the other customization choices. No USB action happens during
editing or saving. Sources and JPEG derivatives are copied into an immutable
revision under the profile's `hd-artist-art/` directory; original music/image
files and the desktop artist portrait are preserved. Background/thumbnail use
a centered crop; gallery images retain their proportions. Advanced focal-point
editing and provider discovery are not part of this initial integration.

Saved HD content is opt-in per artist and accompanies **new music** queued for
that artist. Start Sync pins the manifest revision, IDs and content hashes.
The worker verifies bounded JPEG bytes before opening the responder. There is
no separate art-only queue action in this version. Clearing the local HD draft
does not remove anything from the device or invalidate its cache.

During the album-organizing phase, `DeviceWorkerHdArtwork.cpp` groups configured
artists and runs one bounded catalog session per artist on the existing device
worker. A READY callback ensures the exact catalog identity, then uses the
ordinary album pipeline with explicit artist handles and strict link/cover
failure checks. `zune_get_albums_checked` supplies complete identity/reference
inventory for this path. Ordinary unconfigured sync retains its existing batch
path. Classic models skip the HD transport and continue ordinary music syncing.

Device serial, connection generation and a unique sync token correlate requests
and results. Cancellation is never cleared by the new workflow. Only a known
usable connection with no attempted artist write may fall back to ordinary
artist creation. An uncertain session or unverified artist creation stops the
batch and releases the connection without another write. No automatic artist
deletion, catalog-ID replacement or cache-bypass identities are used.

The existing queue progress shows artist delivery, and the sync summary/last-sync
record preserves full/partial results and warnings separately from music counts.
Each asset's requests/acknowledgments and biography acknowledgments remain in
the result record, including aborted runs. "Received" means complete transport
acknowledgment, not proof of screen rendering or cache replacement.

**Hardware boundary:** the original research CLI created an artist before its
tracks while the catalog transport was active. The app uploads tracks first,
then creates/links artists and albums inside the catalog READY callback. The
new API and app ordering require a fresh hardware test. Earlier visible image
and biography acceptance does not certify this ordering. Existing unbound or
conflicting artists are refused for HD content without changing their identity;
already-bound artists may reuse cached data and return partial delivery.

For the subsequent hardening review, pay particular attention to cooperative
cancellation during the READY callback, bounded initialization/teardown,
complete device inventory, and the boundary between metadata writes and
acknowledged artwork. Failed album organization preserves uploaded audio but
does not yet provide an automatic repair queue for the retained partial graph.
Re-adding already-synced tracks is deduplicated and is not an artwork-retry or
graph-repair mechanism. Do not work around that by deleting/recreating artists.

Verification lives in `libzune/tests/run-hd-artwork-api.sh`, the preserved
transport/server suites, `tests/hd-artist-art/`, `tests/customize/` and
`tests/hd-artist-art-worker/`. No hardware writes or public pushes are performed
by these tests. This remains a private integration candidate, not a new release.

October 19 integration verification: the native app build passed and the fresh
executable opened on workspace 1 with the existing profile. Public libzune API
tests passed 82 ASan/UBSan checks; shared suites passed 2533 image-server, 188
network, 90 gallery and 193 initialization checks. The public CLI built and
validated content offline. Application checks passed 40 image-store, 64 QML
Customize, 61 actual Apply/persistence and 25 device-worker policy assertions.
Existing music identity (21) and podcast/audiobook worker regression (83) checks
also passed. API reference and TOC freshness checks passed. No test transferred
or deleted physical-device media. No commit, push or release was made.

## Intended result

Provide full-screen artist imagery during music playback on a Zune HD. This is
separate from an album's representative-sample cover and the desktop wallpaper.
Preserve existing album covers, artist identities, music files, spoken media and
custom desktop artwork.

**October 19 display clarification:** treat the Now Playing background and the
artist picture gallery as separate features. The user observes one moving main
background and expects additional pictures to be browsed. A firsthand
[2009 device review](https://unclebubby.blogspot.com/2009/10/zune-hd-review.html)
describes that same separation. Automatic gallery rotation during playback is
not an acceptance requirement. Earlier rotation questions below are historical
investigation, not established firmware behavior. The next requested addition
is artist biography text; earlier sessions advertised that route with empty
content.

**Biography implementation and test:** the private CLI now accepts a validated
plain UTF-8 biography file and serves safely escaped Atom HTML over USB. It
tracks complete biography delivery separately from artwork. The existing
Disturbed refresh requested all six gallery images but did not request the bio;
therefore text delivery and display remain unverified. The user then explicitly
authorized removal and fresh import of the test album/artist. All twenty owned
objects were removed with the 233-object baseline preserved; all sixteen tracks
were restored with the biography available from the start. The HD again fetched
gallery pictures but made zero biography requests during the 240-second test.
The final independent proof matched audio bytes, cover, ordered references and
the exact inventory, followed by one successful reindex handoff. The earlier
empty page may remain cached, but its invalidation mechanism is not established.
The user then deleted the test album on the HD and restarted it. Read-only
inventory confirmed all twenty test objects absent with 233 baseline objects
remaining. Fresh import with the same catalog GUID delivered the biography:
two requests and two complete response ACKs, alongside all eight image assets
(six gallery images, background and thumbnail). The immediate final album
verification failed for an undetermined reason; a separate complete read-only
proof and subsequent proof/handoff both passed, preserving the baseline and
verifying all sixteen tracks, ordered references and cover. One reindex handoff
was confirmed. The user subsequently confirmed the biography worked on the HD.
That passes the visible biography gate for this test; persistence after another
restart and safe replacement on an existing artist remain separate gates. This
sequence is evidence of a successful refresh, not an established cache-reset
contract or permission to delete artists automatically. The production app
does not yet expose biography editing/discovery.

For an accessible protocol walkthrough, read
[How Zune HD artwork travels over USB](../libzune/docs/HD_ARTWORK_TRANSPORT.md).
It explains the in-process server, network packets inside USB, image roles and
the distinction between received bytes and visible artwork.

The initial hardware gate is one existing artist and one selected local JPEG.
Automatic provider discovery and bulk updates follow only after the device
actually displays the image and retains it after disconnect/reconnect. Accepted
transfers and advertised descriptors alone do not establish this.

## Evidence and unknowns

**October 19 latest hardware handoff:** the complete sixteen-track Disturbed
album is restored. Independent live proof matched all 159,318,487 audio bytes,
ordered references, album cover and the exact preserved inventory; one explicit
reindex handoff succeeded. The fresh import fetched four gallery images and the
background. A four-connection limit in the experimental responder prevented
two other image connections. With sixteen bounded slots, an image-only retry
received requests and complete ACKs for the two missing gallery images and the
thumbnail, with peak concurrency five and no capacity refusals. Thus all six
gallery images plus separate background and thumbnail have delivery evidence
across two sessions. The retry closed cleanly; its generic nonzero exit reflects
no new background request, not failed delivery of those three requested assets.
Physical display, retention and rotation remain the user's next test. These
changes are experimental CLI work, not a production app artwork feature.

**October 19 cache-refresh retest:** the explicit-role responder now supports
six gallery images, a separate background and a separate thumbnail. A bounded
180-second session after the user's power cycle still did not request the
Disturbed catalog. It requested older image IDs instead; no new gallery asset
was acknowledged. This does not establish rotation or successful replacement.
The user then removed the test music through Zuuned. A fresh read-only inventory
confirmed all 16 Disturbed tracks and its abstract artist/album were absent,
but the two test-created music folders remained. Fresh-import preflight refused
those names before any upload. Restoration must use a fresh inventory baseline
and verified ownership of any remaining test folders. The user also removed the
earlier Billie probe, so its former baseline is no longer applicable.

- Our Windows captures document PPP-over-USB framing on `0x922C`/`0x922D`
  alongside control operations `0x922B`/`0x9230`. The role of `0x922F` remains
  unresolved; no PPP payload was observed in its datasets. See the corrected
  [capture and hardware evidence](../libzune/docs/HD_ARTWORK_RESEARCH.md).
- The [earlier research](../libzune/docs/SPOKEN_MEDIA_RESEARCH.md) identifies
  external catalog HTTP route leads. These do not prove the HD payload contract,
  correct artist mapping, image constraints or firmware cache behavior here.
- Current artist creation/reuse uses Name and object handles. A local MusicBrainz
  identity, a device handle and a catalog GUID are different identifiers. Never
  substitute one for another without evidence.
- The October 18 authenticated read-only HD probe completed: 83 operations,
  eleven artist properties and six artist objects. The later complete sample
  found both candidate GUID fields DA97/DA99 zero on all six artists. Persistent
  UID DC41 was nonzero but is not a proven catalog identity. The standard
  DeviceInfo fields parsed successfully, with twelve extra bytes explicitly
  reported as uninterpreted. Diagnostic tests pass 144 checks.

## Phases and acceptance gates

1. **Read-only investigation.** Inspect HD-advertised operations and artist
   descriptors; sample existing identity values without changing them. Audit old
   captures for actual catalog requests. Record failures and unknown mappings.
   No setters, object creation/deletion, tunnel initialization or finalization.
2. **Native transport proof.** Implement the smallest capture-supported C
   transport increment with bounded parsing, cancellation and offline malformed
   packet/replay tests. Prove the exchange under a single device owner before
   adding image serving. The final feature must not require host network
   reconfiguration, a web server, Python or another runtime process.
3. **One-image physical proof.** Resolve one exact device/catalog identity;
   serve a prepared local image through the proven protocol. Verify visible Now
   Playing presentation, persistence and reconnect behavior. Document required
   device actions rather than guessing cache invalidation or changing unrelated
   artist IDs.
4. **Application integration.** Use native image preparation and serialized
   DeviceService/DeviceWorker operations. Reuse staged Customize and queue
   feedback. Browsing/selecting candidates does not commit device writes.
   Preserve source files and explicit custom artwork.
5. **Regression and release review.** Verify normal music sync, artist reuse,
   spoken media, disconnect/cancellation and unsupported-model behavior. Package
   after local acceptance; public distribution needs explicit release approval.

## Architecture boundaries

libzune owns transport, bounded decoding and request/response state. Native app
services own identity resolution, JPEG preparation and cached artwork selection.
QML presents state and user intent only.

All MTP transactions, including future tunnel polling, use the existing
serialized device owner. Provider work cannot re-enter USB, block the UI or
outlive its connection generation. Stale image completions cannot write to a
newly connected device. Research tools cannot compete with the running app.

Start with cached local artwork to exclude provider failures from the initial
experiment. USB-only caching is a testable goal, not a supported-feature claim;
the initial investigation must not depend on the user's wireless network.

## Current status

**October 18 full-album follow-up:** a retained Disturbed test transferred all
16 tracks of *Immortalized (Deluxe Edition)*, linked them in order and verified
the separate album cover. The HD acknowledged **three distinct artist JPEGs**
through the USB responder, including both gallery IDs and the background.
Repeated requests produced nine completed JPEG responses, not nine images.
The observation later ended on a packet-processing failure; shutdown completed.
A fresh independent session then verified all 159,318,487 audio bytes, track
identities, ordered references, the album cover and original inventory, followed
by one confirmed reindex handoff. Existing media and
the earlier retained Billie fixture were preserved. Visible rotation and cache
persistence still need physical playback testing. See the dated full-album
evidence in the library research; there is no production app artwork action yet.

The user subsequently identified the visible image as the **band photo**, moving
slowly in the background. This matches the asset served as the dedicated device
background and confirms its animated presentation. No switch to the other two
images was observed. Whether the artist collection participates in another
playback mode remains unknown. Do not equate distinct transport ACKs with a
slideshow or treat movement of one image as image rotation.

The user-provided Zunestar2140 metadata export guide describes a seven-image
workflow plus a separate thumbnail, recommended image dimensions and a boot-time
fetch sequence. Its companion XML/server templates are the next comparison;
the PDF alone does not establish our missing rotation behavior. See the
[guide evidence](../libzune/docs/HD_ARTWORK_RESEARCH.md#zunestar2140-metadata-export-guide-new-evidence)
for page references, differences from our three-image fixture and test limits.

October 19: the downloaded original templates clarify the seven-image layout:
six collection images, one separate device background and a separate thumbnail.
All 150 original templates agree. Unlike our first fixture, background and
thumbnail are excluded from the collection. They advertise collection dimensions
as 1000x1000 while serving smaller prepared JPEGs. These are controlled-test
leads, not a confirmed explanation for missing rotation. The
[template comparison](../libzune/docs/HD_ARTWORK_RESEARCH.md#original-metadata-templates-inspected-october-19)
records roles, provenance and the next experiment; no device change was made.

The subsequent explicit-role implementation passed its software tests and was
tried against the existing Disturbed artist without media or identity changes.
The HD requested only the previous three image IDs, never the updated catalog;
none of the six new gallery members was fetched. The 180-second session closed
cleanly. A full power-off/on fetch test is awaiting the user. The role fix is
implemented in the research tool, but new-gallery hardware delivery and visible
rotation are not yet verified.

**October 18 milestone:** the fully tagged fresh-artist experiment delivered
two JPEG responses over the native USB tunnel, including one acknowledged
`deviceBackgroundImage` response. The HD made three DNS queries and nine HTTP
requests. No external web server or host network configuration was needed.
This establishes image retrieval for the isolated test artist, not visible
Now Playing presentation or a safe retrofit for existing artists. The earlier
negative observations below remain useful comparisons. See the final first-sync
results in the library research for cleanup and remaining hardware gates.
The test's six temporary objects were removed through guarded recovery after
firmware retained its album reference. Exact inventory returned to the original
230 handles. Recovery software gates pass 257 checks. Existing media was preserved.

The read-only probe and capture audit are complete for the tested HD. On
October 18 native bidirectional PPP/IP, DNS and HTTP exchanges passed on hardware
with orderly tunnel closure and no host network configuration. One existing
artist's DA97 was temporarily assigned an experimental routing GUID, with an
exclusive durable backup and exact readback. After physical reconnect, the HD's
ZMDB retained that GUID and correctly linked 37 tracks and four albums. The
original DA97 has since been restored and verified. No artist objects were
recreated and no media was added or removed.

The prepared local portrait has not been delivered: the HD requested only an
old Microsoft secure-clock URL during the first mapped serving attempt, then
no HTTP resources during a 60-second post-reconnect attempt. A generic HTML
response is a diagnostic approximation, not secure-clock provisioning. Neither
observation proves what prevents catalog requests. The next investigation is
the firmware's artwork-fetch trigger/network prerequisites, not rebuilding
artist links. The phase-3 image-display gate remains open. No app upload action
or shipping release changed. The
[library research](../libzune/docs/HD_ARTWORK_RESEARCH.md) records the protocol
evidence, bounded transport, tests and remaining gates.

The follow-up isolated Xune `0x9231` initialization request (258 zero SENDDATA
bytes) was accepted by the HD without a stall, but another 60-second observation
produced no artwork request. The backed-up artist change was again restored
and verified. This tests one missing initialization step, not Xune's complete
sequence. The new native helper passes 80 sanitizer checks.

### Native catalog and full initialization, October 18

The research CLI now serves a coherent one-artist catalog entirely inside the
USB connection: overview, image list and empty biography XML, plus background,
primary-image and image-ID JPEG routes. It handles the exact legacy artwork
hostnames without changing host DNS, opening a host listening port or fetching
from an external server. XML parsing, identity/host restrictions and complete
TCP/JPEG responses pass 961 sanitizer checks. libxml2 is a test-only dependency.

The full six-operation initialization prefix also passed on the HD, including
both complete ZMDB reads. A subsequent six-minute observation completed PPP/IP
and TCP negotiation but recorded zero DNS queries, HTTP requests or image
deliveries. The tunnel closed cleanly. The third temporary artist DA97 binding
was restored and its exact original value verified (`0x2001`). Existing media
and artist objects were preserved.

This closes the missing catalog-response implementation work, but does not pass
the physical image gate. The next controlled experiment should distinguish an
artist update before network setup from an update while the network is ready.
The reference performs creation/retrofit after networking starts; that is a
scheduling lead, not proof that an in-place update triggers downloads. Preserve
the artist object and use the existing durable recovery journal. No bulk sync,
app action or public release is enabled by these research results.

### Network-ready update and direct-push follow-up

The next physical test did apply the identifier after bidirectional IPCP, on
the same serialized connection, with confirmed readback. It still produced no
DNS/HTTP/image request. The user stopped this observation in favor of direct
push investigation after approximately 218 seconds including setup/cleanup.
The tool closed the tunnel and restored the original identifier automatically,
with confirmed readback. No image reached the device.

Direct upload remains unproven. The artist object does not advertise the image
property used by album covers, and its `.art` object is size-zero metadata.
Offline inspection of the local HD firmware package found the actual cache
filename `nowPlayingBg.jpg` beside artist XML/image routes. Mapping its owning
code and USB accessibility is now the investigation target. No firmware was
flashed, media deleted or public build changed. See the library research for
exact offsets, provenance and the distinction between a filename and a writable
device endpoint.

### First-sync experiment

The original [ZuneArtistImages setup guide](https://github.com/spidersandmoths/ZuneArtistImages#using-the-server-and-zune-setup)
distinguishes a newly tagged first sync from content already on the device.
Its linked tagging helper maps the MusicBrainz release-artist ID to
`ZuneAlbumArtistMediaID`; the reference USB writer supplies DA97 when creating
the artist metadata object, then links the track through DAB9. This is a
different experiment from changing an existing artist's identifier. The guide
is a lead, not proof that creation alone triggers a request on this firmware.

The user authorized an isolated fresh-artist/short-track test on October 18.
The native responder must already have completed network negotiation before
creation, with all USB operations serialized. Use synthetic audio, a unique
test name and a durable recovery manifest. Existing artist objects and media
must not be deleted or recreated. Record creation, readback, actual HTTP/image
traffic and cleanup independently; accepted metadata is not image delivery.

The initial read-only preflight found existing `Artists` and `Albums` roots,
but no `Music` root. The experiment therefore tracks a newly created temporary
Music folder separately and removes it last, only if its identity is unchanged
and it is empty. Software verification covers both existing-root preservation
and owned-root cleanup.

The first live creation received `0x2001` with four response parameters. The
diagnostic expected exactly three and stopped before creating any artist or
track. Normal libzune already accepts at least three parameters for this
operation. This is a diagnostic contract mismatch, not a negative artwork
result. The recovery manifest and complete pre-write inventory were retained
to identify the single newly created empty Music root without touching existing
objects. Subsequent results are recorded in the library research document.

### Retained visual test

The user requested a retained Billie Eilish or Halestorm example on October 18.
Use a separate, clearly labeled Billie Eilish test artist and a 30-second copy
of local audio, leaving the original Billie artist and albums unchanged. The
test clip and portrait stay in ignored private evidence, never source exports.
The explicit retain mode must verify the complete graph, audio readback and
acknowledged background response before recording its retained state. Keep the
manifest for later identity-checked cleanup; do not automatically remove this
test before the user inspects the unplugged HD. Visual presentation and cache
persistence remain user acceptance gates.

The retained test now exists as `HDArtworkProbe-BillieEilish-66de4016cf30`.
The HD acknowledged its background JPEG and returned `0x2001` for the single
reindex request. All 230 original handles remain, plus exactly six test objects.
Do not clean these up before the user inspects the unplugged HD. The library
research records the verification/reporting discrepancies and the exact retained
handles and manifests; physical display is not yet confirmed.

## Multiple images and selection design, October 18

This is an investigated design, not an implemented app feature. Preserve the
retained Billie fixture while physical presentation is checked.

### What the evidence supports

The firmware contains separate `images.xml` and `nowPlayingBg.jpg` resources.
Its gallery route requests `/images?chunkSize=10`; its background route requests
`/deviceBackgroundImage?width=480&resize=true&contenttype=image/jpeg`.
Ten is a requested page size, not a demonstrated image limit. Neither these
strings nor successful JPEG delivery prove that gallery pictures rotate during
Now Playing or idle display.

The [reference server](https://github.com/spidersandmoths/ZuneArtistImages/blob/main/main.py)
advertises six gallery images, serves a separate background and has a thumbnail.
That count is its implementation choice. Our current experimental server has
one image ID and serves the same JPEG for all image roles. Two acknowledged
JPEG responses therefore do not mean two distinct images were stored.

Microsoft specifies a [480 by 272 display](https://news.microsoft.com/source/2009/08/13/media-alert-zune-hd-available-for-pre-order-today/),
or 272 by 480 in portrait. Display dimensions and image payload dimensions are
different contracts. The reference scales larger images to 480 pixels wide while
preserving aspect ratio; it does not crop them to the physical panel. Our single
480 by 480 JPEG passed transport, with physical rendering still unverified.

### Proposed user flow

1. Right-click a local artist and choose **Customize**, using the existing
   staged sheet. Add an **HD artwork** area alongside the desktop portrait.
   Keep the artist's desktop image and album covers independent.
2. Add local pictures through drag and drop or a multiple-file picker. Reuse
   the horizontal thumbnail strip for selection. Provider candidates can join
   this flow later without changing its persistence contract.
3. Explicitly choose the **Now Playing background**. Keep a separate gallery
   selection; describe it as an artist gallery until hardware demonstrates its
   playback/idle behavior. Allow one source to serve multiple roles. Preserve
   selection order locally without promising firmware playback order.
4. Show a portrait device preview, with an optional landscape preview. Support
   moving the focal point, zooming, and resetting the framing. A Fit option may
   add padding; Fill may crop. Never stretch. Until hardware crop behavior is
   verified, label the preview approximate and retain extra image area.
5. **Apply** saves locally and atomically, following the existing Customize
   completion/error behavior. Cancel discards the draft. Preparing or choosing
   images must not modify the device. An explicit connected-HD queue action
   stages the saved revision for Sync through the existing island.

Do not add a permanently visible Customize button, a separate transfer queue,
or device writes when selecting a thumbnail. Offline selection and editing are
allowed; device queue admission still requires a connected compatible device.

### Native preparation and persistence

Preserve original media files. Copy chosen image sources into an app-owned
immutable artwork store on successful Apply, so a later moved source file does
not break the saved choice. Persist role assignments, ordered gallery asset
IDs, normalized focal/crop coordinates, source hashes and a revision. A crop
change creates a new derivative; resetting framing uses the original.

The existing portrait cache is keyed by artist name and stores one image. Do
not overload it with HD sets. Use a stable local artwork-set UUID and revision,
with explicit ownership migration on artist rename and collision refusal.
Provider IDs, local artwork IDs, device object identities and catalog GUIDs
remain distinct. Export source artwork, never the desktop halftone/worn display
cache. The existing centered `PreserveAspectCrop` preview is not an editable
or persisted crop tool; native framing and preview/export agreement are new work.

Extend the native Customize save pipeline rather than doing image IO in QML.
Workers apply EXIF orientation, normalize color to sRGB, flatten alpha onto the
chosen matte and write JPEG derivatives atomically. Bound input bytes, decoded
pixel counts, output bytes and aggregate memory. Proposed baseline JPEG output
must be validated on hardware; do not infer a firmware byte cap from the
research responder's 128 KiB guard. Record actual encoded dimensions in XML.
Use a versioned conversion profile so hardware findings can change output
without discarding originals or manual selections.

Initially retain the proven square transport fixture and test 480-wide,
aspect-preserving variants. Do not lock production assets to 272 by 480 until
the device's crop/pan behavior is observed. Thumbnail generation is a separate
role; the reference's 160 by 120 thumbnail is a test candidate, not yet our
hardware-validated requirement.

### Library and device boundaries

The app owns source selection, provider resolution, image preparation and
persistence. libzune receives a bounded immutable catalog snapshot containing
artist routing identity and separate background, thumbnail and gallery assets.
Each distinct gallery asset needs a unique image ID and exact route mapping;
unknown IDs must not fall back to another artist or image. Keep artist identity
stable across artwork revisions. Resolve asset-ID/cache revision semantics in
the protocol experiment before exposing replacement as a supported action.

All HTTP responses remain inside the native USB tunnel under serialized device
ownership. No hosted server or host network configuration is needed by the
current transport proof. Prepare snapshots before USB work and pin them for the
session. Bound catalog size, assets, requests and transfer time; handle partial
writes, retransmissions, cancellation and disconnect without publishing partial
success. Track requested routes, complete acknowledged responses and distinct
asset IDs separately. Delivery is not proof of firmware display or persistence.

Existing-artist replacement is a separate release gate. An external
[Xune user report](https://github.com/xune-software/xune-releases/issues/36)
describes persistent old artwork and cross-artist changes; its cause is not
established and is not a finding about our code. It reinforces the need to test
cache replacement and artist isolation explicitly. Never delete/recreate real
artists or change catalog identities to force a refresh. Keep the durable
identity journal and refuse unsupported replacement truthfully.

### Delivery phases and gates

1. **Confirm current display.** Inspect the retained Billie fixture unplugged,
   during playback and idle, then check persistence after reconnect. Preserve
   its existing objects until explicit cleanup is requested.
2. **Prove distinct images.** Extend the research responder with three visibly
   different numbered gallery images and a separate background. Verify catalog
   XML, unique IDs, actual dimensions, exact routing and per-asset ACK tracking
   offline before a separately reviewed isolated hardware experiment. The
   current responder stops after its first background ACK; the multi-image
   experiment must continue for a bounded observation window so it does not
   cut off later gallery downloads. Observe
   which roles are requested, displayed, rotated and retained. Then test six,
   seven and pagination boundaries as warranted. None is a claimed firmware cap.
3. **Prove framing and replacement.** Compare square, portrait and landscape
   sources carrying edge/focal markers. Test a second revision without changing
   the artist's identity, followed by reconnect/reboot and another artist's
   sync. Confirm unrelated art and music remain unchanged. Cache invalidation
   and existing-artist fetch triggers remain unresolved requirements.
4. **Build local editing.** Add staged HD artwork selection, previews and native
   preparation/persistence. Verify cancel, stale Apply, invalid/oversized files,
   moved originals, orientation, crop reset, offline use and desktop-art
   preservation. Use existing design tokens and Customize UI conventions.
5. **Integrate Sync.** Add typed HD-art queue admission and correlated progress,
   with device serial/session guards and truthful pending/received states.
   Regression-test music, artist reuse, spoken media, unsupported Classic
   devices, interrupted transfers and reconnection before packaging.

Start with a small bounded selection supported by experiments, not an unlimited
gallery or an advertised maximum copied from the reference server. Current work
adds this plan only; no multi-image hardware write or production UI is enabled.
