#!/usr/bin/env bash
# Update prompt gate: the production consent card, update sheet, Settings →
# Updates block and Settings page against a recording UpdateService stub.
# Offscreen; no app, network, desktop session or USB.
set -euo pipefail
suite=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$suite/../.." && pwd)
# One build directory per checkout (CMake refuses one another tree configured);
# separate from the backend suite's (run.sh).
build=${AUTO_UPDATE_QML_BUILD:-/tmp/zuuned-auto-update-qml-build-$(printf '%s' "$repo" | sha256sum | cut -c1-12)}
cmake -S "$suite/qml-runner" -B "$build" -G Ninja > "$build.configure.log" 2>&1 || { tail -n 40 "$build.configure.log"; exit 1; }
cmake --build "$build" -j4 > "$build.build.log" 2>&1 || { tail -n 40 "$build.build.log"; exit 1; }

test_root=$(mktemp -d /tmp/zuuned-auto-update-qml.XXXXXX)
trap 'rm -rf -- "$test_root"' EXIT
mkdir -p "$test_root/imports/Zuuned" "$test_root/runtime" "$test_root/config" "$test_root/data" "$test_root/cache" "$test_root/bin"
chmod 700 "$test_root/runtime"
module="$test_root/imports/Zuuned"
printf 'module Zuuned\n' > "$module/qmldir"
stubbed() { [[ -f "$suite/stubs/$1.qml" || -f "$repo/tests/actions/photo-stubs/$1.qml" ]]; }
for source in "$repo"/qml/*.qml; do
    name=$(basename "$source" .qml)
    if stubbed "$name"; then continue; fi
    ln -s "$source" "$module/$name.qml"
    if grep -q '^pragma Singleton' "$source"; then
        printf 'singleton %s 1.0 %s.qml\n' "$name" "$name" >> "$module/qmldir"
    else
        printf '%s 1.0 %s.qml\n' "$name" "$name" >> "$module/qmldir"
    fi
done
for script in "$repo"/qml/*.js; do ln -s "$script" "$module/$(basename "$script")"; done
# Shared photo-action stubs (the Settings page's services), then this suite's:
# the UpdateService singleton and the C++ types Main.qml instantiates.
for stub in "$repo"/tests/actions/photo-stubs/*.qml "$suite"/stubs/*.qml; do
    name=$(basename "$stub" .qml)
    if [[ -f "$module/$name.qml" ]]; then rm "$module/$name.qml"
    elif grep -q '^pragma Singleton' "$stub"; then printf 'singleton %s 1.0 %s.qml\n' "$name" "$name" >> "$module/qmldir"
    else printf '%s 1.0 %s.qml\n' "$name" "$name" >> "$module/qmldir"; fi
    cp "$stub" "$module/$name.qml"
done
cp "$repo/tests/artwork-print/stubs/ArtworkRequest.qml" "$module/ArtworkRequest.qml"
printf 'ArtworkRequest 1.0 ArtworkRequest.qml\n' >> "$module/qmldir"
ln -s "$repo/qml/fonts" "$module/fonts"
ln -s "$repo/qml/images" "$module/images"
# Links in the tested QML go through an injected opener; should anything
# still reach the desktop opener, it only lands in this log.
printf '#!/bin/sh\nprintf "%%s\\n" "$*" >> "%s/opened.log"\n' "$test_root" > "$test_root/bin/xdg-open"
chmod +x "$test_root/bin/xdg-open"
export PATH="$test_root/bin:$PATH" BROWSER="$test_root/bin/xdg-open"
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
export QT_QPA_PLATFORM="${AUTO_UPDATE_TEST_PLATFORM:-offscreen}" QT_QPA_PLATFORMTHEME='' QT_QUICK_CONTROLS_STYLE=Basic QT_QUICK_BACKEND="${AUTO_UPDATE_TEST_BACKEND:-software}"
export XDG_RUNTIME_DIR="$test_root/runtime" XDG_CONFIG_HOME="$test_root/config" XDG_DATA_HOME="$test_root/data" XDG_CACHE_HOME="$test_root/cache"
status=0
"$build/auto-update-qml" -import "$test_root/imports" -input "$suite/qml" "$@" || status=$?
if [[ -s "$test_root/opened.log" ]]; then
    printf 'FAIL: the desktop opener was called:\n'; cat "$test_root/opened.log"; exit 1
fi
exit "$status"
