# Private HD-artwork AppImage, October 29, 2026

The user asked for merge requests for `feature/hd-artwork-automatic` and an
AppImage built and tested "to make sure it all still works the way we want".
No publication occurred. The merge requests were prepared as text for the user
to open on private Gitea.

## Artifact and provenance

- App: `7d4cc4b9fcb2`, `feature/hd-artwork-automatic`.
- libzune: `f5c851f43c7a` (0.3.0), same branch.
- Both trees were clean; the snapshot records both commits with clean flags
  and null branch fields. The app remains version 0.2.0.
- Artifact: `build-appimage/dist/hd-artwork-7d4cc4b/Zuuned-0.2.0-g7d4cc4b9fcb2-20261029T192633Z-x86_64.AppImage`,
  134,334,968 bytes.
- SHA256: `44cf4aa2e2c122837241a45443457a231fdc53d8e94b929c683892eb8748b13b`.
- Sidecars hold the checksum, build JSON, environment and tool lock.
- Builder: Debian 13.6, Qt 6.8.2, image
  `sha256:41a9ffba8ef4d91e74d30cb66dac2b96ae11ee1269b88a444fbb55ce2def1c6e`.
  Runtime image:
  `sha256:eb2ff7c4a1aa628451467deefa5af12dca94de499ca0f2e2153c608714e8caf9`.
- The build used an x86_64-only copy of the checksum-pinned tools; the shared
  `packaging/appimage-tools/` also holds ARM tools (see the October 21 record).

It supersedes a first candidate from `9478e98` (SHA256
`b7112465e7f311b898fd3c92c7a37772e68f77037e01737de194ad32d87839ae`), whose
device test found the repair-hint miscount described below. The only change
between the two is that fix.

## Software and packaging

- `bash packaging/tests/run.sh` passed.
- `bash ci/check.sh` passed all 61 steps on `7d4cc4b`. Since `9478e98` it runs
  the four HD artwork suites (worker 160 checks, discovery 117, artwork store 70,
  sync status component).
- The eight suites outside the script passed once by hand on `9478e98`:
  - player layout: every screen case, 0 failures;
  - artwork display 13;
  - artwork print 34;
  - profile preservation 23;
  - queue controls 14;
  - toast host 9;
  - application identity;
  - crypto lifetime.

  The visualizer suite was not run: the visualizer is off in this build.

## Isolated runtime gate (this artifact)

The runtime image ran the exact AppImage with no network, no USB and
disposable profiles.

- `PASS.txt`: identification and extraction, bundled media tools, fresh
  onboarding, Appearance, real portal folder/open/save choosers, FLAC and
  playlist import, Health export, logs, shutdown, SQLite integrity.
- `photo-builder-PASS.txt`: the photo organizer gate passed.
- `upgrade-preservation.txt`, from a copy of the user's real profile: the v9
  library reopened at v9 with data and settings preserved. The spoken
  database kept schema 1 and its full dump (6,258 items).

The copied profile came from SQLite `.backup` of the live databases. Each
copy was then switched to `journal_mode=DELETE`, with an identical SQL dump:
a WAL database cannot be opened from the gate's read-only mount (the first
attempt failed with SQLite error 14).

## Hardware (Zune HD, ZUNE HD RED, Pavo)

**Harness pass, libzune `f5c851f`.** Every step passed and every verify
matched the 1,169-object baseline exactly. See libzune Appendix C, "Pavo
pass, 2026-10-29".

**Packaged GUI, AppImage `9478e98`, throwaway profile.** The library held only
two generated test songs with a folder cover, and there was a manual set for a
harness test artist. The user's normal profile was not used.

- The AppImage connected to the HD and browsed its 988 songs. It read each
  artist's first album cover from the Zune for 31 of 32 artists: the
  profile's library knew none of them.
- The review listed the user's artists unticked as "may show older
  pictures" and the test artist ticked; only the test artist was confirmed.
- One sync, 1 min 50 s:
  - the repair moved the test artist's 3 links;
  - the 2 songs were sent;
  - one album was made;
  - the new test artist's set came from its album cover (`albumCover`,
    from the library, discovery `needsMatch`);
  - one session delivered both of its pictures, and the HD also asked for the
    repaired artist, which got all 8;
  - the summary read "2 songs · 2 HD artist sets received".
- Both test albums were deleted through Device Music → Delete Album from Zune.
  After an eject, the fresh-session verify was exact: 1,169 objects, ZMDB
  counts and field digests.

**Finding, fixed in `7d4cc4b`.** In that fresh profile the panel said "26
artists on the zune are missing pictures", rising to 31 as lookups finished.
Only the test artist lacked pictures. Every artist with a catalog ID but no
delivery receipt on this computer was counted. That covers any HD synced by
another computer, or by a build from before receipts (October 22). The hint
now counts artists without a catalog ID and artists whose pictures changed
after the HD took them; the others stay in the review, unticked.

**AppImage `7d4cc4b`, fresh profile, a new test artist without a catalog
ID.** The hint read "1 artist on the zune is missing pictures" and stayed at
1 after the profile had saved 24 artist sets. Cleanup removed the test
objects, and the fresh-session verify was exact.

The user confirmed the HD works after the October 27 full sync.

## Not covered

- Classic models (Zune 30/80/120): not attached for this run. Their last
  app test was October 24, before the repair changes.
- On-screen HD checks of this artifact: Artists list, Now Playing backgrounds
  and playback.
- Host audio/GPU; other desktops' portal backends.
- The HD-screen sync percentage, still absent.

Test tooling note: the AppImage's bundled Qt ignored `wtype`'s
virtual-keyboard keymap: "libzune" arrived as Escape and "123456". The GUI test
typed through a uinput keyboard instead, which uses the compositor's own keymap
and typed correctly. Typing on a physical keyboard was not part of this run.
