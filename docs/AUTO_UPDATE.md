# Automatic updates

Status: November 14, 2026. Implemented and covered by software gates. No
release carries it yet: the first release with it has to be installed by hand,
and every later one can then update itself.

## What people see

- **Asked once.** An official build asks once, after onboarding, whether it may
  check for updates. Nothing is checked before the user answers yes. "Not now"
  turns checks off, and Settings can change the answer at any time. A check the
  user starts with "check now" always runs, whatever the setting.
- **Checks.** With checks on, Zuuned asks GitHub once a day: 20 seconds after
  start, then every 24 hours while it runs. A failed check is retried after six
  hours. A start within a day of the last check doesn't check again.
- **Offers.** A newer release is offered with its version, download size and
  release notes. The answers are:
  - **Install:** download, verify and replace.
  - **Later:** don't ask again until the next start, or until a newer version
    appears.
  - **Skip this version:** never offer that version again; newer ones are
    still offered.
- **Automatic installs.** The offer has a checkbox to install updates
  automatically from now on, and Settings has the same switch. Automatic
  installs need checks to be on, and never install a skipped version.
- **Restarting.** After an install, the new version runs after a restart.
  Zuuned never restarts by itself.
  - Restart now is disabled while a Zune transfer or device job runs: quitting
    then can leave a half-written song that crashes the Zune.
  - The restart goes through the normal close path, then starts the new
    AppImage once the old process has let go of everything.
  - The new process gets the old one's stdin and stdout, the stderr it was
    started with, and no other open file. An AppImage stays mounted while
    anything holds its runtime's pipe, and the session log's capture pipe
    loses its reader when the old process exits.
  - The new start shows "updated to …" once.
- **Can't replace itself.** If the AppImage sits in a folder Zuuned cannot
  write to, the offer links to the release page instead and says why. The
  same happens if Zuuned isn't running from an AppImage at all.

## Which builds update

Only builds configured with a feed check for updates:

```bash
ZUUNED_UPDATE_FEED=github:badgeromen/zuuned-linux bash packaging/build-appimage.sh
```

(CMake: `-DZUUNED_UPDATE_FEED=github:owner/repo`.) Builds without a feed never
contact anything for updates, and Settings says the build doesn't update
itself. That covers:

- source builds,
- private development AppImages,
- the Arch `-git` package and other distribution packages, which are updated
  by their package manager.

The feed is opt-in because a private build's version number can trail the
public one: the private branch says 0.2.0 while 0.2.1 is public. Given a feed,
such a build would "update" itself to an older public release.

The running AppImage is trusted only when the executable runs from that
AppImage's own mount (`APPDIR`). A stray `APPIMAGE` variable inherited by
another build counts for nothing.

## Why an update is trusted

1. **The release list.** It comes over HTTPS from the GitHub API:
   `GET /repos/<owner>/<repo>/releases?per_page=20`, unauthenticated, with a
   generic `Zuuned-Linux/<version> (update check)` user agent. The request
   carries nothing about the user or their library. GitHub sees the IP
   address, as with any download.
2. **Picking a release.** Zuuned picks the highest published (non-draft)
   release newer than itself, by SemVer precedence. It must carry this
   architecture's two update assets:
   - `zuuned-update-<arch>.json`: the update description,
   - `zuuned-update-<arch>.json.sig`: its signature.

   Prereleases count, because every release so far is a tester prerelease.
3. **The signature.** It is Ed25519 over the exact description bytes, checked
   with libgcrypt (already linked for MTPZ, so no new dependency). The public
   key is compiled in (`kOfficialKey` in `src/update/UpdateService.cpp`).
   Nothing in the description is used before the signature holds.
4. **The description must match the release exactly.** Its product, its
   version (the release tag), its architecture, and the name and byte size of
   an asset of that release. The asset's address must be HTTPS. Redirects may
   not downgrade.
5. **The download.** It must be exactly the signed size, with exactly the
   signed SHA-256, and start with an ELF header carrying the type 2 AppImage
   magic. Otherwise it is discarded and the installed AppImage is never
   touched.

So a compromised GitHub account alone cannot push an update. It would also
need the private signing key.

## What happens on disk

- **Writing.** The download is written beside the AppImage. Qt keeps it
  unnamed (`O_TMPFILE`) until it is complete, so a crash leaves nothing behind.
  Where a filesystem can't do that, a `.zuuned-update-*` file is left instead,
  and the next start removes it. Zuuned also checks for enough free space
  first: the size plus 32 MB.
- **Replacing.** The verified file is flushed and given the old file's
  permissions (plus owner execute). Then one `rename` replaces the AppImage
  file. The path stays the same, so menu entries and launchers keep working.
  A file still named after an older version, such as
  `Zuuned-Linux-0.2.1-x86_64.AppImage`, keeps that name.
- **The running process.** It keeps using its already-mounted old image.
- **No backup copy.** Rolling back means downloading the earlier release from
  GitHub. As `RELEASE_ARCHITECTURE.md` notes, an older executable is not
  automatically safe against a database a newer one migrated.

## Settings keys

These live in the `updates/` group of the app's QSettings file:

| Key | Meaning |
| --- | --- |
| `consent` | `on` or `off`; absent means the user hasn't been asked yet |
| `autoInstall` | install found updates without asking |
| `skippedVersion` | the version the user skipped |
| `lastChecked` | the UTC time of the last check that reached GitHub |
| `installedVersion` | the version installed and waiting for a restart; cleared on the first start of that version (or a newer one) |

## Releasing

After building and testing the exact AppImage, and before publishing the
release:

```bash
tools/update-manifest.sh build-appimage/dist/Zuuned-Linux-0.3.0-x86_64.AppImage \
    0.3.0 x86_64 <private-key.pem> build-appimage/dist/update
```

This produces two files. Upload both to the draft release, unchanged, next to
the AppImage, and do the same for aarch64.

- **The version must be the tag without its `v`.** The tool refuses a file
  that isn't a type 2 AppImage.
- **The tool checks its own result.** It verifies the new signature against
  the public half of the key and prints that key. It must equal `kOfficialKey`.
- **Order of publishing.** Publish only after both assets are on the draft.
  GitHub's immutable releases then lock them. A release without them is never
  offered: older releases are simply passed over.
- **The first release with the updater can't arrive this way.** Users on
  0.2.1 or earlier must install it by hand.

## The signing key

- **Where it is.** The private key was created on November 14, 2026, in a
  private folder on the release machine (folder mode 700, file mode 600). It is
  outside every repository, and the public-source export refuses `.pem` files.
- **Keep it private.** Back it up, encrypted, to the private release secrets.
  Keep it out of:
  - repositories, containers and CI logs,
  - shared caches,
  - anything a public pull request can run.
- **Rotating the key.** Ship a release signed with the old key whose binary
  carries the new public key. Sign every later release with the new key.
- **Losing the key.** Installed copies can then never verify another update.
  Users must install one release by hand that carries a new key.

## Gates

- `bash tests/auto-update/run.sh` (134 checks, also clean with
  `AUTO_UPDATE_SANITIZE=1`). It runs the production updater sources against a
  loopback fake GitHub, with throwaway keys and manifests signed by the real
  `tools/update-manifest.sh`. It covers:
  - version precedence and release selection,
  - the description and signature rules, including openssl-made signatures
    checked by libgcrypt,
  - consent and the daily schedule; offer, Later and Skip,
  - automatic installs,
  - the install itself: through a redirect, byte-exact, permissions kept,
    nothing left behind,
  - every refusal (tampered, other key, wrong version, file or size, checksum,
    oversize, short, not an AppImage, insecure address), each leaving the
    installed file untouched,
  - read-only folders, cancelling mid-download, and sweeping stale downloads,
  - relaunch: the new process starts with the update marker and without the
    old mount's variables, and inherits no pipe or folder of the old process.
    Its stderr is the one it is handed, not the session log's capture pipe.
- `bash tests/auto-update/run-qml.sh`: the consent card, the offer and progress
  sheet and the Settings block, against a stub service.

These gates don't cover an update between two real AppImages from GitHub,
which needs the first release built with a feed.

## Desktop test, November 15, 2026

On the release machine's desktop, with the user clicking:

- **Setup.** A test AppImage, `0.1.99` (`6ed3b52+dirty`), was installed as the
  menu's AppImage. It was built with its feed pointed at a copy of the release
  list served on `127.0.0.1`. That list offered `v0.2.0`: the clean `6ed3b52`
  AppImage, with its description signed by the real release key.
- **Result.** The user agreed in the consent card. The check ran 3 seconds
  later: four requests, signature verified. Install took half a second for
  128 MB. Restart now started the new AppImage, which survived the old
  process's exit in the launcher's systemd scope and showed "updated to
  0.2.0". The installed file is byte for byte the clean build.
- **Found.** The restarted process inherited the old AppImage runtime's pipe
  and mount folder. The old version stayed mounted, and its replaced file kept
  its disk space, until the new Zuuned quit. Its stderr was the old session
  log's capture pipe, which loses its reader once the old process exits.
- **Fixed the same day.** `relaunchIfRequested` now closes everything from fd 3
  and hands on the original stderr. The gate reproduces both problems: the
  earlier code fails exactly those two checks. The fix has not yet been
  through a restart on the desktop.
