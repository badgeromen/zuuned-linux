# Music sync and reverse-import integration

After `cmake --build build`, run `node tests/music-sync/run-backend.mjs`.
The fixture links production native objects with disposable XDG state. It never
constructs DeviceService or opens USB.

The original checks cover ordered/repeated playlist members, legacy queue migration,
distinct discs, missing and ambiguous device identity, whole-playlist failure,
same-session send IDs, conflicting identities sharing a path, and reverse imports
whose unknown local metadata must not conflate tracks from different discs.
Pending metadata and its conservative resolution survive reopening the service.
Fifteen byte-level fixtures pin the sync passthrough sniff (`sniffIsMp3`): only
MPEG Layer III audio after any ID3v2 tags is retagged and sent as-is; raw or
tagged ADTS AAC, MP2, ID3-fronted FLAC, WAV, ASF and malformed headers transcode.

These checks establish software decisions, not firmware disc-tag persistence.

## Failure policy, album step weight, estimates and temporaries (November 14)

`zune_smuggle_track_ex`, `zune_verify`, `zune_autopsy`, `zune_is_aborted` and
`zune_clear_abort` are wrapped; `TMPDIR` points into the fixture and
`ZUUNED_SLEEP_INHIBIT=off` keeps logind out of it. The worker classifies a
failed song send from libzune's message and answer: a refusal with nothing
left (refused format, unreadable file), the Zune full, a possibly incomplete
object (unanswered creation, or a partial object libzune could not remove,
whose handle is kept for recovery), a dead connection, a clean cancel and no
Zune. The engine, driven by a scripted fake worker over six songs: one
refusal is marked failed with its reason and the sync completes with five
songs in their albums and no marker; a full Zune and three refusals in a row
stop the sending, mark the rest not sent, still give the sent songs their
albums and end normally (`stoppedEarly` in the last sync); scattered
refusals never stop it; an uncertain write or a failure without an outcome
stops everything and keeps the marker; a dead connection or a clean cancel
stops everything without one. The album step has its own share of the bar
(6/9, then 7.5/9 halfway); the sleep inhibitor is held through finalize until
the worker severs and released at once after a stopped sync. MP3s are
estimated from their own size, other formats at 320 kbps. A stopped sync
removes the temp of the song it was sending, and the startup sweep removes
only `zuuned_audio_*`/`zuuned_retag_*` files of processes that are gone.
77 checks.
