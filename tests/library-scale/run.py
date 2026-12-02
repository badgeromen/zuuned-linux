#!/usr/bin/env python3
"""Runs the instrumented app against a generated library (README.md).

    python3 tests/library-scale/run.py <library-dir> [import|reopen|both]

<library-dir> is one tier written by make-library.py (it holds library.json).
The app runs offscreen in bubblewrap: no network, no USB, the library
read-only, a fresh profile under build/library-scale/profiles/<tier>.
Results: build/library-scale/results/<tier>-<mode>.json and console logs.
"""
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

repo = Path(__file__).resolve().parents[2]
out = repo / 'build/library-scale'
binary = out / 'zuuned-scale'


def run(library: Path, mode: str, expect: int = 0) -> list:
    meta = json.loads((library / 'library.json').read_text())
    tier = meta['tier']
    profile = out / 'profiles' / tier
    results = out / 'results'
    results.mkdir(parents=True, exist_ok=True)
    if mode == 'import' and profile.exists():
        shutil.rmtree(profile)
    profile.mkdir(parents=True, exist_ok=True)
    screen = profile / 'screen.json'
    screen.write_text(json.dumps({'screens': [{'name': 'scale', 'width': 1920, 'height': 1080,
                                               'logicalDpi': 96, 'logicalBaseDpi': 96}]}))
    env = {k: v for k, v in os.environ.items()
           if k not in ('DISPLAY', 'WAYLAND_DISPLAY', 'DBUS_SESSION_BUS_ADDRESS', 'QT_QPA_PLATFORMTHEME')}
    dirs = {'HOME': 'home', 'XDG_DATA_HOME': 'data', 'XDG_CONFIG_HOME': 'config', 'XDG_CACHE_HOME': 'cache',
            'XDG_STATE_HOME': 'state', 'XDG_RUNTIME_DIR': 'runtime'}
    for key, name in dirs.items():
        (profile / name).mkdir(mode=0o700, exist_ok=True)
        env[key] = str(profile / name)
    folders = ';'.join(f'{kind}={library / kind}' for kind in ('music', 'movies', 'tv', 'anime', 'photos')
                       if (library / kind).is_dir())
    result_file = results / f'{tier}-{mode}.json'
    result_file.unlink(missing_ok=True)
    env.update({'QT_QPA_PLATFORM': f'offscreen:configfile={screen}', 'QT_QPA_OFFSCREEN_NO_GLX': '1',
                'QT_QUICK_BACKEND': 'software', 'QT_QUICK_CONTROLS_STYLE': 'Basic',
                'ZUUNED_MPV_AO': 'null', 'ZUUNED_SLEEP_INHIBIT': 'off', 'ZUUNED_LOCK_SUFFIX': '-scale',
                'SCALE_MODE': mode, 'SCALE_OUT': str(result_file), 'SCALE_FOLDERS': folders,
                'SCALE_EXPECT_TRACKS': str(expect)})
    cmd = ['bwrap', '--die-with-parent', '--ro-bind', '/', '/', '--bind', str(out), str(out),
           '--dev', '/dev', '--tmpfs', '/sys', '--tmpfs', '/tmp', '--unshare-net', '--unshare-pid',
           '--proc', '/proc', '--', 'dbus-run-session', '--', str(binary)]
    started = time.time()
    with (results / f'{tier}-{mode}.console.log').open('w') as log:
        proc = subprocess.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=8 * 3600)
    wall = time.time() - started
    if not result_file.exists():
        raise SystemExit(f'{tier} {mode}: exit {proc.returncode}, see {results}/{tier}-{mode}.console.log')
    rows = json.loads(result_file.read_text())
    # A crash after the results were written (at quit) is a finding, not the
    # end of the run.
    rows.append({'step': 'process', 'wallSeconds': round(wall, 1), 'exitCode': proc.returncode})
    result_file.write_text(json.dumps(rows, indent=1))
    return rows


def show(title: str, rows: list):
    print(f'\n== {title}')
    for r in rows:
        keys = [k for k in ('firstFrameMs', 'msFromProcessStart', 'callMs', 'scanMs', 'frameMs', 'busyAfterFrameMs',
                            'busyAfterScanMs', 'worstFrameMs', 'maxFreezeMs', 'frozenMs', 'trackCount', 'albums',
                            'artists', 'videoCount', 'photoCount', 'videoListRepublished', 'rssMB', 'peakRssMB', 'scanPeakRssMB',
                            'wallSeconds', 'exitCode', 'error') if k in r]
        print(f"  {r['step']:<34} " + '  '.join(f'{k}={r[k]}' for k in keys))


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    library = Path(sys.argv[1]).resolve()
    which = sys.argv[2] if len(sys.argv) > 2 else 'both'
    if not binary.exists():
        raise SystemExit('Run tests/library-scale/build.py first.')
    expect = 0
    problems = []
    if which in ('import', 'both'):
        rows = run(library, 'import')
        show(f'{library.name}: import into a fresh profile', rows)
        expect = next((r['trackCount'] for r in rows if r['step'] == 'import'), 0)
        problems += [f"import: {r['step']}: {r['error']}" for r in rows if 'error' in r]
    if which in ('reopen', 'both'):
        rows = run(library, 'reopen', expect)
        show(f'{library.name}: start again with that library', rows)
        problems += [f"reopen: {r['step']}: {r['error']}" for r in rows if 'error' in r]
    # A step that measured nothing (a page or list missing or empty) makes
    # its timings meaningless: say so, and fail.
    if problems:
        print('\nPROBLEMS (these steps measured nothing):')
        for line in problems:
            print('  ' + line)
        raise SystemExit(1)


if __name__ == '__main__':
    main()
