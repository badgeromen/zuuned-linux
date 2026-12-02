# HD artwork sync status

Run `bash tests/hd-sync-status/run.sh` from the repository root.

Tests the production `ArtworkSyncStatus.qml` and Theme in an isolated profile,
with no device service or USB. Thirteen QtTest cases cover preparation through
cancellation, honest image counts, full waiting text, two-line long artist names,
and hidden idle state at a narrow 180-logical-pixel content width.

The native worker/engine lifecycle and stale/cancelled notification gates are in
`tests/hd-artist-art-worker/run.mjs`. Real HD acknowledgment evidence is recorded
in `docs/HD_NOW_PLAYING_ART.md`; these software checks do not claim another device
write or screen-display test.
