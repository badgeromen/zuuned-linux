# Library scale

How Zuuned behaves with very large libraries: how long an import takes, how
long the window freezes, startup, browsing, search, scrolling and memory.
Started November 15, 2026 (user question: "imagine we are trying to load
people's 1 mil songs, 300000 videos").

## Generated libraries

```sh
python3 -I tests/library-scale/make-library.py <dir> small|medium|large
```

| Tier | Songs | Movies | TV episodes | Anime episodes | Photos |
| --- | ---: | ---: | ---: | ---: | ---: |
| small | 10,000 | 1,000 | 2,000 | 1,000 | 5,000 |
| medium | 100,000 | 10,000 | 20,000 | 10,000 | 50,000 |
| large | 1,000,000 | 30,000 | 240,000 | 30,000 | 200,000 |

- **Songs** are real MP3s (8 kHz, 2 to 4 seconds, about 2 to 4 KB) with
  ID3 tags.
  - Each is built from 16 short tones, with the song's number spelled in
    base 16 across its first five frames, so every song's encoded audio is
    distinct.
  - About 2% are byte-identical copies under `_copies/`. The verified-copies
    check should fold these, and only these.
  - Layout: `Artist/Album (Year)/NN Title.mp3`.
  - Albums per artist follow a long tail. About 5% of albums are "Various
    Artists" compilations and 3% have two discs.
  - Some tags are missing, and some titles are long, use Unicode or contain
    characters that are not allowed in file names.
- **Videos** are one tiny valid clip, padded with a sparse hole to a
  realistic size: movies 0.7 to 4 GB, episodes 150 to 700 MB. That puts them
  above the scanner's floor (50 MB for movies, 5 MB for episodes) while each
  takes a few KB on disk. Do not back such a folder up: its apparent size is
  terabytes.
- **Photos** are tiny JPEGs in year and event folders.

The same seed always gives the same library. On the development machine,
the libraries live on a second drive (NTFS through ntfs-3g), in
`/mnt/MissionControl/zuuned-loadtest/`. That drive creates about 6,000 small
files a second.

## The probe

```sh
cmake -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-rel
ZUUNED_SCALE_BUILD=build-rel python3 tests/library-scale/build.py   # build/library-scale/zuuned-scale
python3 tests/library-scale/run.py <dir>/<tier> [import|reopen|both]
```

`build.py` links a native build's objects with an instrumented `main.cpp`
(`scale.h`). The product sources are unchanged. Measure an optimized build,
as releases are: a `build/` configured without a build type compiles
without optimization (the first 100,000-song numbers, December 1, were
three to four times slower for it).

**Where a freeze goes.** With `SCALE_PTRACE=1` in the environment of
`run.py`, the probe lets any process of the same user attach to it
(`kernel.yama.ptrace_scope=1` otherwise allows only an ancestor, and gdb
cannot be one inside the sandbox). Then sample the window's thread from
outside:

```sh
pid=$(pgrep -x zuuned-scale)
eu-stack -p $pid -n 45 | awk -v t="TID $pid:" '$0==t{on=1;next} /^TID /{on=0} on'
```

`run.py` starts that binary in bubblewrap:

- no network (provider lookups fail fast) and no USB;
- the library read-only;
- offscreen at 1920x1080 with the software renderer;
- a fresh profile under `build/library-scale/profiles/<tier>`.

The probe drives the real LibraryService and QML pages:

1. **import:** `addWatchFolders` with every folder, until the scan ends.
2. **Browse:** each Music pivot, a search typed one letter at a time and
   cleared, and scrolling Albums, Songs and Artists to the end in 12 jumps.
   Then Videos and its tabs (Movies scrolled and searched), then Photos.
3. **Background work:** the video list republished, as after a TMDB lookup
   round, once with Movies and once with Music on screen. Then 25 s on
   Music with nothing done while the lookups run (offline, so every one
   fails), counting how often the video list was republished.
4. **Rescan:** a rescan with nothing changed.
5. **reopen:** a second run that starts on that profile, waits until every
   song is loaded, and browses again.

**How time is measured.** A 10 ms heartbeat timer runs on the UI thread, and
any gap between beats is a freeze. Each step records:

- its own call time;
- the time until the next frame;
- how long the UI thread stayed busy after that frame;
- the longest freeze and the total frozen time;
- RSS and peak RSS.

Freezes of a second or more are also logged as they happen, so they can be
lined up with the app's own log in `profiles/<tier>/state`.

**A step that measured nothing is an error.** Every list a tier scrolls
holds thousands of rows, so one with nothing to scroll is recorded with an
`error`; `run.py` lists such steps under PROBLEMS and exits 1. Until
December 1 the Movies tab was empty in these runs: it listed a movie only
once its TMDB lookup had finished, which never happens offline, and the
probe timed the empty grid.

**Results** go to `build/library-scale/results/<tier>-<mode>.json`, with a
console log beside each. The process's exit code is recorded: a crash at
quit is a finding, not the end of the run.

**Not covered:** scanning from a native Linux file system or a network
share, a real GPU, the desktop's own window system, a connected Zune, and
provider lookups that succeed.

## Results

100,000 songs, 40,000 videos and 50,000 photos (medium), optimized build,
offscreen with the software renderer:

| | November 15 | `c5d6503` | December 1 |
| --- | ---: | ---: | ---: |
| Import | stopped unfinished at about 1 h 50 min | about 10 min* | about 9 min |
| Longest freeze during import | continuous | 6 min* | 0.54 s |
| Reopen: library ready | — | 336 s | 3.2 s |
| Memory after reopen | — | 12.8 GB | 0.8 GB |
| Album search, per keystroke | — | about 0.7 s | 0.04–0.11 s |
| Songs search, per keystroke | — | about 0.7 s | 0.13–0.21 s |
| Album scroll, worst frame | — | 0.5 s | 0.05–0.09 s |

\* From an unoptimized build of the same code; the November 15 column was
unoptimized too.

November 15 is the code before these changes; `c5d6503` moved the music
refresh off the window's thread; December 1 adds the per-card artwork
lookups, the per-owner album index, the sliced artwork pass and the
search on the visible tab only.

Videos, December 1, after every movie was listed (same library, offline):

| | Before | After |
| --- | ---: | ---: |
| Movies listed | 0 of 9,801 | 9,801 |
| Movies search, per keystroke | (empty grid) | 0.06–0.10 s |
| Movies scroll, worst frame | (empty grid) | 0.04 s |
| Video list republished, longest freeze | 0.10–0.19 s | 0.25–0.31 s† |
| Republished during 25 s of lookups finding nothing | once per round | 0 |

† Measured before movie rows were sorted on precomputed titles (45–120 ms
of each rebuild); later runs shared the machine with other heavy work, so
the time after that change is not recorded. A republish now happens only
when a lookup round changes something shown.

