# HD artist sync worker policy

## Album step at scale (November 14)

The Zune's album list is read once per album step and kept current, so every
artist's group shares it (one read for three groups; an unreadable list is
read once and no album is made). On the Zune HD an album matches by artist
and title only (hardware, 2026-11-14: the HD keeps same-titled albums by
different artists), so another artist's album is left alone; the artist's own
album takes new songs after its own, in any case. The Classic keeps its
name-only merge until a Classic is tested. Albums made earlier in the run are
found by artist and title first. One refused album (or a refused cover in an
HD artist's session) no longer stops the artist's other albums; a dead
connection stops the step at once; a failed artist link still stops (graph
rule). Progress counts albums, artists and each HD picture session (12 units)
and ends complete. 190 checks.

## Pictures for artists already on the HD (October 27)

The fixture wraps libzune's artist list and batched replacement calls
(`zune_hd_art_list_artists`, `zune_hd_art_replace_plan_many`,
`zune_hd_art_replace_run_many`, `zune_hd_art_read_plan`). A confirmed repair
runs once at the album step, before any album link; the artist's new album and
songs link to its new entry; a session of its own serves the pictures under
the new catalog ID while the old entry is still listed; a complete delivery
removes the record and saves the receipt. Also: a repair-only sync, a refused
plan (the artist stays untouched), an unconfirmed write (sever, reconnect
asked), a refused write (that artist's albums wait), unreadable records (no
album anywhere), at most 24 artists per sync, a missing new entry (held), an
artist removed from the Zune (record ended), at most two sessions per artist
and no report after that, repaired artists answered first by other sessions,
the read-only list and plan jobs, and on the sync engine the hint, review,
confirm and the repair-only marker. The first-album cover job
(`zune_infiltrate`, `zune_grab_thumb` wrapped) picks the earliest album with a
cover by libzune's name rule, saves it owner-only, keeps an unchanged file,
leaves no temporary read, writes nothing to the Zune and never reads another
Zune. The hint counts only artists missing pictures (no catalog ID) and
artists whose pictures changed since the HD took them; an artist with a
catalog ID but no receipt on this computer is listed for the review, not
counted.

Artists waiting for pictures (November 11):

- a set the HD took only part of is recorded as waiting, with the catalog ID
  it carries;
- a sync without albums gives each waiting artist a session of its own;
- a delivered one stops waiting and gets its receipt;
- a partial one keeps waiting without a receipt;
- one no longer on the HD, or carrying another catalog ID, stops waiting
  without a session;
- an artist with music in the sync is not served twice;
- two sessions that never start end the waiting sessions;
- an uncertain session severs;
- a waiting artist's session has a 90 s budget;
- two sessions of its own in which the HD asks for nothing end its own
  sessions, and a new partial delivery restarts the count.

On the engine, a waiting artist is counted for the next sync and not offered
for repair (no longer after two quiet sessions), and a sync with nothing
queued sends one marker carrying its pictures. 177 checks.

After building the application, run `node tests/hd-artist-art-worker/run.mjs`.
The fixture links production native app objects with wrapped C device functions,
uses a sentinel handle and disposable local artwork. Admission uses the existing
no-watcher DeviceService test seam with every facade-to-worker connection removed
before synthetic connection state is installed. It cannot access a physical device.

It covers ordinary and Classic sync, generation/serial/run guards, existing
cancellation, partial and complete per-asset results, biography progress,
identity-conflict fallback, attempted-create and transport uncertainty, failed
album/artist links, and no duplicate fallback after the callback runs.

These checks establish application decisions, not the HD firmware's request
trigger or artist cache refresh behavior.

## Busy HD, waiting artists and other catalogs (October 23)

A session that never reaches READY no longer skips the rest of the sync: the
next artist tries again, and only two failed sessions in a row skip later
artists' sessions (their albums are still created). A new artist whose session
never started is organized with its catalog ID and recorded as waiting
(`hd-art-pending/`). Each session also answers the other artists of the same
sync and the ones the sync engine pins from the Zune's records
(`_hdOtherCatalogs`), never itself, and leaves out another artist that repeats
the session's IDs. A waiting artist the HD refreshed with every picture stops
waiting. The fixture wraps `zune_hd_art_serve_with`; 116 checks.

## Artwork integrated with ordinary music sync

The fixture covers music admission and the normal artist/album forge. An HD
music addition prepares the artist pictures without another queue row, action,
item count or capacity reservation. Already queued and already-on-device tracks
never trigger an independent artwork retry. Classic admission does not prepare
HD pictures, and Classic forge batches omit their manifests. The ordinary HD
forge receives an immutable manifest alongside the uploaded track IDs.

Old private-candidate `hd-artwork` rows are rejected by the queue model and
removed from saved queues, including sent/failed rows and rows with existing
files. Music rows and their capacity remain intact. Correlated artwork results
populate sync results and warnings without changing individual music row status.
Stale serial, generation and run tokens cannot affect the current run. Preparation
failure continues through ordinary music organization with a warning; late
case-normalized discovery, cancellation and failed-transfer protection are covered.

The native worker's lower-level catalog-only path remains covered as a protocol
capability, not a user-facing queue feature or proven existing-artist refresh.
Its cases verify transient routing through nonzero device GUIDs, no create for
an absent artist, exact read-only READY validation, durable journal before
enrollment, checked indexing, recovery after interrupted indexing, stale recovery
refusal and cancellation after acknowledged indexing. Partial responses,
identity conflicts and uncertain transport retain distinct outcomes. Mixed
native batches share one catalog session. No application queue produces these
catalog-only batches.

The user confirmed that existing HD artists need removal and music resync for
replacement pictures. These offline checks do not establish firmware refresh
or authorize artist deletion.


October 21 root-folder regression: 61 checks pass, including a fully framed
pre-write artist validation failure and a clean handshake failure before READY.
Both preserve ordinary music organization without claiming artwork delivery.
Attempted/uncertain artist writes still prevent fallback or duplicate creation.
The library's public API suite separately covers missing Artists associations,
verified storage-root creation, parent readback and transport classification.

October 21 sync-island progress coverage: 69 checks pass. Worker callbacks expose
checking/connecting/organizing/waiting/receiving/biography/finishing transitions,
count images separately from optional text, and ignore final snapshots as live
progress. Engine checks reject wrong serial/generation/run updates, preserve
cancelling against late callbacks, and clear live state on partial/cancelled
completion. `../hd-sync-status/run.sh` checks the production QML status component.
# Artist completion regression coverage

The native fixture now also checks exact-device artwork delivery receipts,
repeat music linking without a second artwork session, recreated artists,
changed content, failed/partial replacement invalidation, and visible pending
or warning queue states that preserve verified audio for deduplication. All
device functions remain wrapped; these checks do not open USB.

## October 23 album repair, network failure and picture IDs

106 checks. A session that fails before READY with the transport still usable
stops later sessions in that run (`skipped` reports) while every album is still
created; a cached artist that requests nothing does not. The IDs a Zune was
offered for a catalog are recorded owner-only after READY and served again for
a rebuilt set; a session that never reached READY records nothing. The worker's
album check reads only the current device and connection and reports
`zune_get_orphan_tracks` rows or its error. The engine waits for that check
before the album step, ignores stale results, and rebuilds only songs whose item
ID and exact title match Zuuned's owner-only record (`AlbumRepairJournal`):
in upload order, restoring only the genre and track number the HD reset
(case-insensitive genre), leaving unrecorded songs and reused IDs alone and
pruning records no longer needed. It ends a cancelled wait. DeviceService
offers only recorded songs at connect and clears its connected state when the
worker severs on its own.
`zune_get_orphan_tracks` is wrapped; no USB is opened.
