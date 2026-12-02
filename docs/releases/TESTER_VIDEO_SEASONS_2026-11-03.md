# Private AppImage with video season names, November 3, 2026

The user found the episodes of one show in Zuuned not arranged by season and
asked for the fix built into the AppImage, installed as the desktop app, ready
for staging. Nothing was published. The merge requests remain text for the
user to open on private Gitea.

## Artifact and provenance

- App: `a6e1b3553375`, `feature/hd-artwork-automatic`.
- libzune: `0aa8a233faeb` (0.3.0), same branch.
- Both trees were clean, so the snapshot records clean flags and null branch
  fields. The app remains version 0.2.0.
- Artifact:
  `build-appimage/dist/hd-artwork-a6e1b35/Zuuned-0.2.0-ga6e1b3553375-20261104T031021Z-x86_64.AppImage`,
  134,330,872 bytes.
- SHA256: `97a2dfdb38746fc52ad66df6329eda0164cbadcc5bc1d7117a6f1bc703e6f5f0`.
- Sidecars hold the checksum, build JSON, environment and tool lock.
- Builder and runtime images are the same as on October 29:
  - builder `sha256:41a9ffba8ef4d91e74d30cb66dac2b96ae11ee1269b88a444fbb55ce2def1c6e`
    (Debian 13, Qt 6.8.2);
  - runtime `sha256:eb2ff7c4a1aa628451467deefa5af12dca94de499ca0f2e2153c608714e8caf9`.

Changes since the October 29 candidate (`7d4cc4b`):

- the Settings toggle knob is centered (`55c7e4c`);
- the October 31 second-HD notes (`0661931`, docs only);
- video season names (`20dbfd2`, libzune `0aa8a23`): see the last section of
  `docs/VIDEO_TITLES.md`;
- the copied-profile gate accepts exactly that one-time re-read (`a6e1b35`).

## Software and packaging

- `bash ci/check.sh` passed all 63 steps on `20dbfd2`. These include the new
  `video-names` (20 checks) and `decode-names` (libzune shrink-giants,
  11 checks) steps.
- `bash packaging/tests/run.sh` passed (113 checks) on `a6e1b35`, including the
  22 new `tests/profile-preservation/videos.sh` checks. `a6e1b35` changes only
  the gate, its tests and documentation, so `ci/check.sh` covers the
  application at that commit too.

## Isolated runtime gate (this artifact)

The runtime image ran the exact AppImage with no network, no USB and
disposable profiles. Photo-builder and copied-profile passes ran in the same
run.

- `PASS.txt`: identification and extraction, bundled media tools, fresh
  onboarding, Appearance, real portal folder/open/save choosers, FLAC and
  playlist import, Health export, logs, shutdown and SQLite integrity.
- `photo-builder-PASS.txt`: the photo organizer gate passed.
- `upgrade-preservation.txt` came from a copy of the user's real profile
  (SQLite `.backup` copies switched to `journal_mode=DELETE`, as on
  October 29). It passed:
  - the v9 library reopened at v9, with every table and setting preserved;
  - the spoken database kept schema 1 and its full dump (6,259 items);
  - `upgrade-video-reread.txt` shows the one-time re-read: 339 rows
    renumbered, every one with its episode details cleared. No unchanged row
    or user edit changed, and `sync_state` gained only `video_names_v2`.
    That matches the 339 rows of the earlier run of the real scanner on a
    copy of the same library.

Two procedure notes:

- **The gate script is baked into the runtime image.** The first gate run
  used the image's copy of `smoke-runtime.sh`, from before `a6e1b35`. It
  failed only on the new `sync_state` marker row, as designed for that old
  script. The passing run used the same image with the committed
  `smoke-runtime.sh` of `a6e1b35` bind-mounted read-only over
  `/usr/local/bin/zuuned-runtime-smoke`. After a change to the gate script,
  rebuild the runtime image or mount the committed script this way.
- **Use only the x86_64 tools.** Mounting the shared
  `packaging/appimage-tools/` failed the first build: linuxdeploy also ran
  the aarch64 Qt plugin it found there ("--plugin-api-version failed with
  exit code 2"). The build used a copy of only the three x86_64 tools, whose
  checksums match `packaging/appimage-tools.lock`. The source was a fresh
  snapshot of the same commits, and it was deleted after the build.

## Installed on the user's computer

- The previous build (`55c7e4c`) was closed through its window. Its log
  showed no Zune attached and no transfer: the last sync had finished hours
  earlier.
- `~/Applications/Zuuned.AppImage` was replaced (SHA256 above) and launched
  from the menu entry.
- The startup line reads
  `0.2.0 (a6e1b3553375; libzune 0.3.0, 0aa8a233faeb)`.
- Read-only check of the real library after launch:
  - `video_names_v2` is set;
  - the show the user reported has seasons 1 to 5 (49, 48, 47, 40 and
    52 episodes, each numbered from 1).
- The TMDB matcher started on the requeued rows: one show's specials and
  another's single episode were committed within seconds.
- TMDB lists only season 1 of that show, so seasons 2 to 5 show their file
  names in order. This is the limit described in `docs/VIDEO_TITLES.md`.

## Not covered

- No Zune was attached: no device transfer with this artifact. The HD and
  Classic hardware records of October 24 to 31 apply to the unchanged sync
  code.
- On-screen review of the video pages in this build, beyond the database
  check above.
- The HD session deadline (October 31 notes): open, fix planned.
- Seen in the previous build's log, not fixed here: jumping to another
  episode from the player's episode ribbon logs
  `VideoPlayerView.qml:240: ReferenceError: playerRoot is not defined`. The
  jump works; the controls are not re-shown, because the clicked delegate is
  gone by then.
