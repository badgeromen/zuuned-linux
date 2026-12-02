# Zune HD artist content C API

## November 14: artist inventory kept per connection; nameless albums

**Problem (5,000-song syncs).** `zune_hd_art_inspect_artist` and
`zune_hd_art_ensure_artist` read every artist's Name and catalog ID (DA97) on
every call, and inspect read them twice for a bound artist. On the in-memory
HD with 500 artists: 500 inspections cost 1,005,000 transactions, 500 ensures
500,500, and 500 new artists the app's way (inspect, ensure, inspect)
1,010,000. `zune_get_albums_checked` failed the whole list when one album's
name or artist read back empty or not valid UTF-16, and the app then created
or linked no album in that sync.

**Changes (no API or wire change).**

- Both calls, and enrollment, read the connection's artist index
  (`src/hd/hd_artist_index.h`, shared with `zune_forge_artist`): one handle
  listing per call; every artist is read again when the set of handles
  changed. An index read without catalog IDs gets them added once.
- Fresh truth stays live: the artist `ensure_artist` returns has its Name and
  DA97 read live; inspect and enroll read the found artist's whole identity
  live, as before. A live value that differs from the index drops it and the
  lookup runs once more on a fresh read. Ambiguous names, GUID collisions,
  empty artist names and failed reads refuse exactly as before, and a failed
  read keeps nothing.
- The index is dropped at the end of every catalog session, by a checked
  re-index, an attempted enrollment write, a replacement run and a failed or
  uncertain creation. A created artist joins it after its exact readback.
- After: 6,000, 2,500 and 10,000 transactions. A session still drops the
  index, so one session per artist costs one full read (1 + 2A
  transactions) at the next lookup, against three to five before.
- `zune_get_albums_checked` leaves such an album out (logged with the count)
  so nothing is merged into it; failed reads and reference lists still fail
  the list. `zune_get_orphan_tracks` counts the songs of a left-out album as
  album-less.

Gates: `tests/run-hd-artist-index.sh` (28 checks, counts above),
`tests/run-hd-artwork-api.sh` (174, a session drops the index),
`tests/run-hd-artwork-enrollment.sh` (115), `tests/run-hd-artist-replace.sh`
(11,868). Not yet run on hardware.

## November 11: sessions kept open while the HD asks; dead links ended early

**Problem (second Zune HD, October 31, app log; user: fix it).** A
session has a fixed duration (the app passes 240 s). The album-step session
for one artist also answered the 13 artists the user had just approved for
repair. The HD fetched every picture of all 13 (202 requests, 4,536 packets
sent), then the 240 s ran out before its own artist's set was complete
(`outcome=deadline`, PARTIAL). In the next session the stream opened `(0,0,2)`
and PPP began, but LCP was never answered (`ppp=1 lcp=0/0 ipcp=0/0`); the
session sat the whole 240 s. This is the October 27 harness finding again: a
session cut mid-transfer leaves the HD unable to start the next one at once.
The session after that worked.

**Changes (no API or wire change; `src/hd/hd_network_probe.h`,
`src/hd_artwork.c`).**

- **Held open while the HD asks.** The session callback sets
  `HdNetworkState.hold_until` to 20 s after the last request or
  acknowledgement (only once the HD made a request). While that is past the
  deadline, the deadline moves to it, at most three durations or 15 minutes
  from the start.
  - The outbound packet budget grows by one budget (8,192) per duration held,
    at most three.
  - `HdNetworkControl.held_ms` reports how long, and the session log line has
    `held=`.
  - A quiet HD still ends at the duration, and so does a plain probe.
- **A link that does not come up.** A callback session whose IPCP is not up
  both ways 30 s after the start ends with `link-not-started`. It closes in
  order (mode end, stream close) instead of observing until the deadline. Like
  a busy open (READY uncalled, nothing served, safe), it is retried after 5,
  10, 20 and 40 s; a HD that never comes up costs about 225 s, as one dead
  240 s session did before, with four chances to recover.
- **A rest after a cut.** After a session that ended by its deadline or with
  `link-not-started`, `ZuneDevice.hd_art_rest_until` is set 10 s ahead: the
  next session on that connection waits before its open (a 10 s pause cleared
  a busy HD on October 23). Abort or disconnection ends the wait.
  - A wait ended by cancellation returns `CANCELLED`, safe to continue.

**Tests.** `tests/run-hd-network-probe.sh` (314 checks) gained 8:

- a held session ends by its deadline in order;
- a session is held 20 s past the last request;
- the budget grows with the hold;
- requests that never stop end at three durations, and never past 15 minutes;
- with no requests, the duration and budget apply as before;
- a link not up in 30 s ends early, in order;
- a plain probe keeps observing.

`tests/run-hd-artwork-api.sh` (171 checks) gained 14:

- a link that never comes up: five opens, five orderly closes, about 225 s,
  `link-not-started`, the rest set;
- a link up only on the second open: one READY;
- the 10 s rest before the next session's open;
- cancellation during the rest: no open, safe.

**Hardware, November 12** (the user's first Zune HD, `hwtest hdart` with
three synthetic test artists plus one created outside a session, every
session answering the others; exact 1,169-object baseline after each run):

- **15 s budget (hold cap 45 s).**
  - Each active session was held the full 30 s (`held=30000ms`). The HD
    fetched the outside-a-session artist first, so every session ended at the
    cap mid-transfer.
  - After such a cut, the 10 s rest ran, but the next session's link still
    did not come up for its whole 15 s budget (too short for the 30 s link
    check). The session after that worked.
  - **Finding:** a cut while the HD is transferring stops the next session's
    link for more than 10 s.
- **40 s budget (cap 120 s): 11 of 11 passed.**
  - The first session's link did not come up: `link-not-started` after 30 s,
    and the retry 5 s later opened normally.
  - That retried session completed in 109 s (`held=80000ms`): its own 8
    images, plus all 8 of the outside-a-session artist.
  - Sessions 2 and 3 completed in about 63 s each, held about 40 s.
  - With the old fixed deadline, every one of these sessions would have been
    cut at 40 s.
- The app passes 240 s, so the hold allows up to 12 minutes, and cuts should
  now come only from a HD that keeps requesting that long.

## October 27 (evening): many artists at once; when the HD asks

**Batched calls.** Every artist on a Zune synced before HD artwork needs the
repair, and one artist at a time reads the whole HD three times each.
`zune_hd_art_replace_plan_many` plans up to 4096 artists with one read of the
HD; `zune_hd_art_replace_run_many` runs their saved plans with one read
before the writes and one after (none when nothing needs writing). Each
artist has its own outcome (status, message, plan or result): one artist's
refusal never stops another's, the same artist or catalog ID twice is
refused, and the first failed write stops the batch (every unfinished artist
reports `IO_ERROR`; the next run finishes it). The single-artist calls are
now the batch with one artist, so their 5,226 checks cover the same code.
`zune_hd_art_list_artists` reads every artist entry's name and identity
(catalog ID in `original_da97`) without reading other objects; after a
complete repair it shows whether the old entry is gone without a full run.

**Hardware (HD, `hwtest replace-*-many`, test objects only, about 300
objects on the HD).**
- Two ordinary test artists (3 and 2 songs), re-indexed. Batched plan:
  2.7 s. Run 1 ended the process after the first artist's last move; at the
  next connection the HD had already dropped that artist's old entry. Run 2
  found the first artist finished, created the second's entry and ended
  after one move. Run 3 finished it (5.2 s); run 4, after a reconnect, found
  both old entries gone and wrote nothing (2.6 s, one read of the HD).
- Sessions, each after a CleanDataStore: the first artist's own session got
  all 8 images (39 requests). The second artist's own session, the next one,
  got **no request at all**: the HD had asked for it in the first session
  (the six extra requests), got "not found" because that session answered
  only the first artist, and never asked again. A second repair with a new
  catalog ID fixed it (below).
- **Same connection as the repair** (old entries still present): batched
  repair of that artist and a third, CleanDataStore, then a session for a new
  artist whose catalog also answered both repaired artists
  (`zune_hd_art_serve_with`): the new artist and both repaired ones got all 8
  images each (48 requests, 119 s, clean close). A reconnect then dropped
  the old entries. Audit: one entry per album, every album and song linked
  to an artist with a catalog ID, audio byte-identical.
- **Six repaired artists, a 45 s session** (cut on purpose): the HD asked for
  them in order and got through 6 and 2 of 8 images of the first two and one
  request of the third. The next connection needed a USB reset to open its
  session, and that session's network never started (one PPP packet sent, no
  answer in 240 s). The one after it got all 8 images of the new artist and
  of the four artists the HD had not reached, but only one more image each
  of the two cut off partway (two requests each).
- Cleanup, purge of the leftover song the never-started session left in the
  HD's own album (with the firmware's Unknown Artist), verify: the exact
  baseline (292 objects, ZMDB counts and field digests).

**What this means for a caller.** The HD asks for an artist entry created
with a catalog ID in the next session, whatever artist that session is for,
working through such artists in order; a session that ends first leaves the
rest for a later session. "Not found" ends it for that artist for good, and
an artist cut off partway is mostly not finished later. So every session
after a repair must answer every repaired artist that has not yet received
its pictures (`zune_hd_art_serve_with` takes 63 others), sessions should end
by completion rather than the deadline, and a repair should be no larger than
the sessions that follow can serve. A same-sync session works: the old entry
does not stop the HD fetching the new one.

Gates: `tests/run-hd-artist-replace.sh` now 11,868 checks: the batch of two
cut at each of its 185 commands (with and without effect and prune, 740
cases, each ending exactly as an uninterrupted batch with two creations),
cuts in the batched plan and the list, one artist refused while the other
is repaired, an absent artist planned beside a present one, requests and
plans given twice, a damaged plan beside a good one, refused writes in the
first and second artist, a change by something else during a batch, and a
new entry the firmware drops before its first move.

## October 27: pictures for an artist already on the HD (replacement)

The HD fetches an artist's pictures only for an artist entry created with its
catalog ID (DA97); enrolling an entry that exists brings none (October 23).
`zune_hd_art_replace_plan` / `zune_hd_art_replace_run` (in
`src/hd/hd_artist_replace.h`, public calls in `src/hd_artwork.c`) give such an
artist a new entry instead, as in experiment B (`HD_ARTWORK_RESEARCH.md`):
create a same-named entry with the catalog ID beside the old one, then point
every album and song that referred to the old entry (DAB9) at it. The HD drops
the old entry itself once nothing refers to it. No call deletes, uploads or
opens a catalog session.

- **Plan (read-only).** Reads every object on the storage (format, parent,
  DAB9 where the format has it) and the referring objects' persistent ID, size
  and, for albums, ordered songs. Refuses with no plan: an unreadable object,
  a duplicate name, a catalog ID in use or already on the artist, an object
  stored inside the artist, anything but an album or MP3/WMA song referring to
  it, no references. The plan is versioned little-endian fields with a CRC-32;
  the caller saves it durably before the first run (`zune_hd_art_read_plan`
  checks a saved one offline).
- **Run (repeatable).** Decides every step from what it reads, never from a
  step counter: the old entry (exactly as planned, or gone), at most one other
  same-named entry (it must carry the planned ID, and is then reused), and
  each planned item (unchanged, pointing at the old or the new entry). Any
  other state, or an unplanned object referring to either entry, stops it
  before the first write (`IDENTITY_CONFLICT`). Then it creates the entry if
  needed and moves each item still on the old entry, with readback; a final
  scan proves every other object unchanged. A refused write stops with the
  item unchanged; an unconfirmed one sets `transport_uncertain` (reconnect,
  run again).
- **After `complete`:** reindex, reconnect, run again until `old_present` is 0,
  then serve the catalog ID: `zune_hd_art_ensure_artist` in READY refuses two
  same-named entries.

**Hardware (HD, October 27, `hwtest replace-*`, test objects only).** An
ordinary test artist (no catalog ID) with one album of three songs, re-indexed.
Plan: 1 album, 3 songs, 15 s, no writes. Run 1 ended the process right after
creating the new entry (no CloseSession); at the next connection the HD had
dropped that unreferenced entry, so run 2 created another (no duplicate was
left) and ended the process after moving one song. Run 3 moved the other three
items (1 already moved); the run after it found the old entry gone and wrote
nothing. After a reindex, a catalog session for the new ID: READY reused the
new entry, 33 HTTP requests, **all 8 images acknowledged**, clean close. Audit:
one artist entry, the album's three songs in order, every song byte-identical
and linked to the new entry. Cleanup and verify: the exact baseline (292
objects, ZMDB counts and field digests). Physical display was not checked.

**Finding:** an artist entry nothing refers to does not survive a reconnect.
A run interrupted after creating the entry but before moving anything leaves
nothing behind; the next run creates a new one.

Gates: `tests/run-hd-artist-replace.sh`, 5,226 checks under ASan/UBSan, on an
in-memory HD. The connection is cut at each of a run's 150 commands, with and
without the cut command taking effect and with and without the firmware's
prune; every case ends in exactly the state of an uninterrupted repair, with
one creation. Also covered: 24 kinds of refusal before any write, damaged and
truncated plans, a refused write, cancellation, a change by something else
during the run, folder and root parents, repeat repair with a new ID.

## October 23 (afternoon): busy stream opens, other artists, session log

**Busy stream opens are retried.** The `(0,65536,2)` and `(0,196608,2)`
stream-open replies are the HD still being busy after the previous session.
The `hwtest hdart` pass (synthetic `libzune-hardening` artists only, one
session per artist on one connection, as Zuuned's album step runs them)
reproduced `(0,196608,2)` after 14 clean sessions (112 images, 6.05 MB); the
same session opened normally after a 10 s pause and delivered all 8 images.
It is not an image, byte or session limit: the app saw it after 8 and 10
sessions, the harness after 14, and the harness's first 112 images went
through. `zune_hd_art_serve` now retries such a session (READY uncalled,
nothing served, close accepted) after pauses of 5, 10, 20 and 40 s; abort or
disconnection ends a pause at once. A HD that never clears still returns
`IO_ERROR` with `tunnel-open-unexpected`, safe to continue.

Hardware, the same evening (Zuuned, one sync of the whole library: 868 songs,
29 artist sessions on one connection): the sixteenth session's open answered
`(0,65536,2)` 0.41 s after the previous close (`mode end not sent; close
0x2001(0,0,2); elapsed=207ms outcome=tunnel-open-unexpected`); the retry after
5 s opened `(0,0,2)` and every image was acknowledged. All 29 sessions
completed (156 images); the HD asked for no other artist in any of them.

**Other artists are answered.** In some sessions the HD refreshes artists it
already has: run 1's first session asked for the catalogs of 9 earlier real
artists in alphabetical order (seven endpoints each,
`/v3.0/en-US/music/artist/<id>[/images|/biography|/albums|/tracks|
/similarArtists|/deviceBackgroundImage]`), plus an artist created with its
catalog ID outside any session. A single-artist session answered all of those
404, and the HD did not ask for that artist again: not in its own later
session, not after a reconnect, not after CleanDataStore and a reconnect.
`zune_hd_art_serve_with` answers up to 63 other catalogs in the same session
(`hd_image_server_bind_catalogs`: exact catalog and image IDs, unique across
artists; every response and acknowledgement is credited to its owner) and
reports each in `other_results[i]`. Completion still depends on the session's
own artist; once another artist is asked for, the quiet period is 8 s.
Hardware (run 2, `HDART_WITH_OTHERS=1`): the artist created outside a session
was asked for in the next session and got all 8 images; in session 10 the HD
refreshed test artists 01–03 (4 requests, 1 image each) and got real answers.
An ordinary artist object enrolled later with `zune_hd_art_enroll_artist` (and
re-indexed) was never asked for: not in three following sessions, not in a
new connection. Only artist objects created with their catalog ID are fetched.

**Session log.** Each session logs its own control replies at TALK (SHOUT
when odd): `stream open 0x2001(0,0,2); mode end 0x2001; close
0x2001(0,0,2); polls=177 sends=548 elapsed=47818ms outcome=complete`. HTTP
request lines and DNS names log at WHISPER (`ZUNE_CHATTER=whisper`).

Software: public API 157, image server 2,682 (catalog table routing, owner
crediting, refusal of repeated IDs), network probe 306 sanitizer checks.

## October 23 unexpected stream-open replies

On October 22 the eleventh loaded catalog session on one GUI connection got
`0x2001` with parameters `(0,65536,2)` for the `0x922B (3,1,0)` stream open;
every earlier open, and all twelve soak opens that evening, answered `(0,0,2)`.
A complete OK response keeps PTP framing, so it no longer counts as uncertain
transport. `zune_hd_art_serve` reports `tunnel-open-unexpected` (error text
includes `reply=0,65536,2`), sends only the `0x922B (3,2,0)` stream close (the
stream mode was never started) and returns `IO_ERROR` with READY uncalled. An
accepted close leaves `network_closed` and `safe_to_continue` true and the
handle certain, so ordinary MTP work may continue on the same connection. A
refused close leaves the network unclean and unsafe; an unexpected close reply
still marks the transport uncertain. Every other unexpected reply shape keeps
its uncertain classification. The reply's meaning is unknown and the close
after such an open has not run on hardware. Software: network probe 306 and
public API 137 sanitizer checks.

`zune_get_orphan_tracks` (album.c) supports the app's repair of songs a stopped
sync left without album objects: one wildcard handle listing (schema byte
`0x01`), the strict `zune_get_albums_checked` references, then per-song Name,
Artist, AlbumName, Genre, Duration and Track reads for MP3/WMA objects no real
album references. Hardware, October 23: the Zune HD files a song that has no
album object under its own "Unknown Album" as soon as it arrives. That album
object refuses GetObjectInfo (`0x2002`), the song then reads back AlbumName
"Unknown Album" and Artist "Unknown Artist", and a later re-index resets Genre
and Track ("Unknown Genre", 0). The check therefore ignores references from
album objects that refuse GetObjectInfo (a lost answer fails it); the original
album must come from the caller's own records. `zune_rewire_track` restores
Genre and Track with SetObjectPropValue. Never delete that firmware album to
clean up: deleting an HD album deletes the songs it references; the firmware
removed it itself once every song had a real album. 21 sanitizer checks in
`tests/run-orphan-tracks.sh`; Zuuned's repair rebuilt 21 albums for 340 songs
on the HD with those two calls.

## October 22 completed-content session closure

After all configured image roles and any biography have been acknowledged,
`zune_hd_art_serve` retains its three-second quiet period, then sends TCP FIN to
established idle proxy connections. It never closes a partial request, pending
response or in-flight packet this way. Existing ACK/retransmission handling
drains the FIN before the existing PPP teardown. This avoids waiting for the
whole observation budget solely because Pavo left a requestless proxy open.
Partial content and zero-request sessions retain the configured timeout.
Normal logs distinguish full acknowledgement from idle connection closure.

API tests cover content/biography gating, partial request, response and pending
packet protection, FIN retransmission and completed-image counters. API,
enrollment and image-server suites pass 133, 115 and 2533 sanitizer checks.
Physical timing and reconnect behavior still require retesting on the HD.

Applications may remember fully acknowledged, safely closed deliveries using
`zune_hd_art_inspect_artist`'s exact live snapshot plus their content revision.
The catalog binding alone does not prove downloaded art. Scope receipts to the
device and persistent artist identity; invalidate them before replacement and
never treat a partial/uncertain session as a cache hit. This persistence belongs
in the consuming app, not the protocol library.

## Existing artist enrollment and checked reindex

October 21 adds three serialized public operations, preserving existing artist
objects, tracks and album links:

1. `zune_hd_art_inspect_artist` performs a complete read-only lookup. `OK` with
   `snapshot.handle == 0` proves absence; it never creates a missing artist.
   The bounded snapshot includes exact wire Name/ObjectFileName, persistent ID,
   DA99, original DA97, storage and device serial. Duplicate names and catalog
   collisions are refused. Snapshot strings are counted PTP UTF-16 including
   their terminator; UINT128 fields retain device wire byte order.
2. The caller must durably journal every snapshot field and intended catalog
   GUID before calling `zune_hd_art_enroll_artist`. Serialize fields explicitly,
   not native struct padding. The function re-reads inventory and exact identity
   before its single zero-DA97 assignment. A nonzero matching GUID is reused
   without a write; another nonzero GUID is never replaced. No creation,
   deletion, restoration or automatic retry is performed. Keep the journal
   after an uncertain attempted write and stop device operations until a fresh
   connection and exact recovery inspection. A definite refusal is reported
   separately in the error text only after verifying unchanged original state.
3. `zune_hd_art_reindex` sends exactly one CleanDataStore (`0x9108`), outside a
   catalog session, and returns attempted/accepted, the raw response and whether
   the transport remains usable. It does not inherit legacy `zune_finalize`'s
   best-effort success behavior. An accepted reindex is not proof of cache
   invalidation, delivery or rendering; connection/reindex boundaries still
   require hardware evidence for the consuming application.

The existing `zune_hd_art_ensure_artist` contract remains unchanged: it may
create a new fully tagged artist, but never retrofits an existing zero GUID.
Artwork-only callers must inspect first and must not use `ensure_artist` to
create an artist when no device music graph exists. Once a device already has a
nonzero catalog identity, callers serve assets under that identity rather than
replacing it with a local generated ID. The background ID remains the catalog
UUID's last nibble XOR 1. Provider IDs remain independent of device identities.

`tests/run-hd-artwork-enrollment.sh` covers read-only absence, exact snapshots,
zero-only assignment and repeat refusal, nonzero reuse, stale identity, duplicate
names/handles, GUID collisions, malformed descriptors/UTF-16, cancellation,
explicit refusal, uncertain writes and checked reindex outcomes under ASan/UBSan.
This suite never opens USB; physical delivery evidence belongs in the research
record and does not follow merely from these software tests passing.


The native C API serves artist backgrounds, a thumbnail, up to six gallery images
and an optional biography to a Zune HD through its authenticated USB connection.
It does not start a host web server, bind a socket, require Wi-Fi, or contact a
provider. Zuuned supplies prepared content and uses the same API as other clients.

The underlying research workflow delivered all eight image assets and a biography;
the user confirmed biography display on October 19. The public API and Zuuned's ordinary music-sync ordering also passed fresh-artist
hardware delivery on October 21: Adele received 8/8 images, followed by a normal
GUI sync of 23 songs across four albums. Avenged Sevenfold received 8/8 images,
Artist R 2/2 and Artist C 6/6; all three sessions closed safely with status OK.
The user confirmed that sync worked well. These automatic sets do not establish
automatic biography fetching; biography endpoint ACKs may carry empty content.
Existing-artist cache replacement and persistence across later sessions remain
separate gates. No API deletes/recreates artists to force a fetch.

## Public entry points

Include `zune.h`, link `libzune.a` or the shared library. The build additionally
links `libavcodec` for full native JPEG validation, alongside existing libavutil.
There is no new helper process at runtime. Darwin builds use pkg-config FFmpeg
headers/libraries with a Homebrew prefix fallback; this change was built on Linux,
not yet verified on macOS. Builds without `USE_LIBAV` reject JPEG
validation rather than accepting unchecked compressed data.

- `zune_hd_art_validate`: validates complete prepared content without USB.
- `zune_hd_art_serve`: blocking serialized catalog session, READY/progress callbacks
  and detailed delivery results.
- `zune_hd_art_serve_with`: the same session, also answering other artists'
  catalogs (artists the HD already has, or is waiting for) with per-artist results.
- `zune_hd_art_ensure_artist`: safely reuses an exact existing binding or creates
  a fresh tagged artist after establishing absence.
- `zune_hd_art_inspect_artist`: complete read-only existing-artist identity evidence.
- `zune_hd_art_enroll_artist`: journal-backed zero-only existing-artist enrollment.
- `zune_hd_art_reindex`: one checked CleanDataStore with truthful transport outcome.
- `zune_get_albums_checked`: complete, strict album identity/reference inventory
  for decisions that cannot safely use the legacy best-effort browser listing.

The complete declarations and ownership contracts are in
[the public header](../include/zune.h) and [API reference](API_REFERENCE.md).

## Prepare and persist content

Set `ZuneHDArtConfig.version = ZUNE_HD_ART_API_VERSION`. Supply:

| Field | Contract |
|---|---|
| Artist | Nonempty valid UTF-8, at most 256 bytes. |
| Catalog GUID | Stable, nonzero UUID retained across retries and revisions. |
| Background | JPEG, ID is catalog UUID with its final hexadecimal nibble XOR 1. |
| Thumbnail | Separate nonzero UUID and JPEG. |
| Gallery | Zero to six ordered images, each with a separate nonzero UUID. |
| Biography | Optional 1..4096-byte plain UTF-8 text, never HTML. |
| Duration | 1000..360000 milliseconds of network observation. |

Every JPEG must be at most 128 KiB, at most 4096 pixels on either dimension and
at most 4,194,304 pixels total. The maximum configured image bytes are 1 MiB.
Full decoding precedes any device activity. Each role has its own ID even when
bytes happen to be identical. IDs cannot collide with each other or the catalog
GUID. Preserve original source files separately in the application.

The library borrows configuration, strings and JPEG buffers. They must remain
allocated and immutable until `serve` returns. Validation does not transfer
ownership or store provider identity. Biography text is escaped into the device's
Atom HTML field; markup in user text remains text.

## Integrate with music sync

One thread owns the device from entry through return. No scan, heartbeat,
finalization, second sync or concurrent libzune call may use it during the session.
The caller supplies a READY callback:

1. The library validates content, performs the proven reference initialization,
   then negotiates the native USB PPP/IP tunnel.
2. Before serving catalog traffic, it invokes READY once on that same thread.
3. READY calls `zune_hd_art_ensure_artist` with the persisted artist identity.
   It then performs the application's serialized album/track links and covers.
4. Return 0 for success, -1 for definite failure, or -2 if transaction boundaries
   are uncertain. Never finalize or sever inside a callback.
5. The library answers requests and records complete HTTP acknowledgments. It
   closes the tunnel when safe and returns a structured report.
6. Only if `result.safe_to_continue` is true may normal sync/finalization proceed.
   Otherwise stop all device activity, sever, and reconnect before future work.

Progress callbacks are synchronous informational notifications. They fire before
initialization, immediately after a successful READY callback even with zero
requests, when HTTP request/acknowledgment counters change, and at final return.
An early validation/unsupported/cancel rejection can return without a progress
callback. Use the function's return and final result as the authoritative outcome.
They must not call device operations, mutate input buffers, or reenter the session.
Copy a snapshot for asynchronous UI delivery; the result pointer is borrowed.

For UI integration, show connecting before READY, organizing from the caller's
READY callback, then waiting for HD requests. Count images with nonzero
`assets[i].acknowledged`, not total HTTP requests (which include catalogs,
biography and repeat requests). Compare that count to `asset_count`; keep optional
biography separate. All images acknowledged can still precede session closure:
show finishing, not sync complete. `ready_called` means invocation, including
failed READY callbacks in final reports; it is not itself proof of success.
There is no percentage or countdown for future device requests. The default app
observation window remains 240 seconds per artist, with no timing/USB changes
introduced by progress reporting. No public struct layout or API version changed.

`zune_abort` requests cooperative cancellation; do not free/sever the handle
until the active call returns. Individual PTP operations retain their own USB
timeouts. The observation budget does not preempt the initialization sequence or
arbitrary work in READY. An integration must bound its own callback work.

The strict artist inventory matches ASCII case and outer whitespace in the same
way as ordinary artist reuse, without folding different accented Unicode names.
Any ambiguous matching artists, a GUID used by another name, or an existing
artist with a different/empty GUID returns `IDENTITY_CONFLICT` without writes.
Fresh creation prefers a verified root `Artists` association. When complete,
unambiguous association inventory proves that folder absent, it uses storage
root, matching ordinary `zune_forge_artist`. An unreadable or ambiguous inventory
never permits that fallback. The artist's `.art` filename, `0xDAB0=0`, Name and
`0xDA97` are sent in one property list, followed by zero-byte commit and exact
name/GUID, parent, storage and format readback. Root parent readback accepts both
zero and the firmware's `UINT32_MAX` root sentinel. No shared folders are created.

A fully received validation failure does not itself mark transport uncertain.
Actual failed transactions retain conservative uncertainty handling, including
lower-level parse failures that do not expose a separate framing status. Error
messages identify the inventory, creation, commit or readback stage and preserve
handle/write evidence. An attempted but unverified creation still prohibits a
second creation, even when transport remains framed.

Inspect `ZuneHDArtistResult` even on failure. `write_attempted`, `created` and a
returned handle preserve evidence of a partially completed creation. Do not fall
back to another creation after a write was attempted. There is no automatic
rollback or hidden deletion. Applications should retain recovery evidence.

## Interpret results honestly

`OK` means every configured image and optional biography received a complete HTTP
response acknowledgment. It does not prove display, persisted cache or slideshow
behavior. `PARTIAL` means the session closed safely but some requests never
arrived or were not acknowledged. A fully cached artist can produce no requests;
that must not be represented as newly delivered content.

Results contain individual image IDs, request/ACK counts, separate biography
counts, READY state, closure state and transport uncertainty. `UNSUPPORTED` on
Classic models performs no USB writes. On uncertain transport, libzune marks the
handle so `zune_sever` closes the USB backend without sending CloseSession into
possibly misaligned framing. Callers still must stop all other device operations.

An IO_ERROR now retains its initialization/network failure stage in
`zune_get_error()`, including bounded negotiation counters and control-header
fields for a network failure. It contains no raw packets or content. Read/copy
this error before another library call clears it. A clean close with zero
requests is not successful artwork delivery; inspect `ready_called` separately
from artist creation and the application's ordinary music fallback.

A biography previously cached empty might not be requested again. The confirmed
fresh-import experiment followed the user's manual on-device deletion and restart.
That is historical test evidence, not a recommended automatic refresh algorithm.

## Buildable client and CLI

`make examples` builds [examples/hd_artwork.c](../examples/hd_artwork.c). This is a
public-header-only client, also exposed as `zunetool hd-art-publish`.

```sh
# Offline validation: does not open a device.
examples/bin/hd_artwork --validate 'Artist' CATALOG_UUID background.jpg thumbnail.jpg bio.txt
# Optional ordered gallery pairs follow the biography path; use - for no bio.
zunetool hd-art-publish --validate 'Artist' CATALOG_UUID background.jpg thumbnail.jpg - GALLERY_UUID gallery.jpg
```

Explicit `--serve` opens the HD and may create a fresh artist. The minimal client
only ensures the artist binding; a music-sync integration must also create/link
its albums/tracks in READY to make that artist relevant to device playback. An
already bound artist may serve from cache and request nothing. The client never
finalizes, deletes or retries. Exit 0 means all content ACKed, 3 means partial,
1 means failure and 2 means command syntax error. It derives a stable thumbnail
ID by XOR 2 on the catalog UUID's last nibble; applications may persist a different
unique thumbnail UUID. The background derivation is protocol behavior.

The older `hd-art-serve` command retains its explicit experiment/journal workflow.
Both clients share the same native implementation under `src/hd/`; the old tool
header paths forward to it rather than maintaining separate packet parsers.

## Software gates and hardening handoff

- `tests/run-hd-artwork-api.sh`: ASan/UBSan public configuration validation,
  120 checks including UTF-8/UUID/image rejection, Classic/cancel/nested-session guards, exact artist
  reuse/conflict/collision, failed inventory, fresh creation, four-parameter
  create replies, ambiguous commits, stale readback, strict album inventory,
  composed initialization/PPP/no-fetch partial closure, READY cancellation and
  uncertain callbacks, role-level partial completion and biography completion.
  Missing/ambiguous Artists folders, empty unrelated names, definite refusal,
  timeout, root-parent normalization and strict creation proof are covered.
  A safely closed timeout before READY is IO_ERROR, not cached-content PARTIAL.
- `tests/run-hd-image-server.sh`: 2533 packet/catalog/biography checks.
- `tests/run-hd-network-probe.sh`: 294 PPP/stream/lifecycle checks.
- `tests/run-hd-art-gallery.sh`: 90 role/loading/lifecycle checks.
- `tests/run-hd-http-init.sh`: 193 initialization/refusal checks.

The tests never open physical USB. The composed public no-fetch/cancellation
paths are covered, including initial/READY/final progress snapshots and failed
negotiation/cancel cases. Physical public API and normal GUI delivery passed as
recorded above. The new progress display itself is software-tested and awaits
the next user sync for visual acceptance. Detailed evidence is documented in
[HD artwork research](HD_ARTWORK_RESEARCH.md).

For the planned hardening review: audit parser bounds/fuzzing, deadlines across
callbacks and initialization, cancellation memory ordering, strict read allocation
limits, disconnect propagation, multi-artist sessions, identity persistence and
crash recovery before widening distribution. In particular `0x9217` initialization
uses the existing mandatory ZMDB read contract, whose allocation occurs before
our dataset checks. This API does not claim that legacy transport is globally
memory bounded. Static helper modules under `src/hd/` remain shared private
implementation; only `zune.h` is the supported public include surface.
