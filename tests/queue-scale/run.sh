#!/usr/bin/env bash
# Queue scale gate: the queue models (order, timing, notifications) and the
# production DevicePanel queue tab over them with stub services. No app
# services, library, device or USB.
set -euo pipefail
suite=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$suite/../.." && pwd)
# One build directory per checkout (CMake refuses one another tree configured).
build=${QUEUE_SCALE_BUILD:-/tmp/zuuned-queue-scale-build-$(printf '%s' "$repo" | sha256sum | cut -c1-12)}
cmake -S "$suite" -B "$build" -G Ninja > "$build.configure.log" 2>&1 || { tail -n 40 "$build.configure.log"; exit 1; }
cmake --build "$build" -j4 > "$build.build.log" 2>&1 || { tail -n 40 "$build.build.log"; exit 1; }
[[ ${QUEUE_SCALE_PANEL_ONLY:-0} == 1 ]] || "$build/queue-scale"

test_root=$(mktemp -d /tmp/zuuned-queue-scale.XXXXXX)
trap 'rm -rf -- "$test_root"' EXIT
mkdir -p "$test_root/imports/Zuuned" "$test_root/runtime" "$test_root/config" "$test_root/data" "$test_root/cache"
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
# Shared photo-action stubs, then this suite's richer ones on top.
for stub in "$repo"/tests/actions/photo-stubs/*.qml "$suite"/stubs/*.qml; do
    name=$(basename "$stub" .qml)
    if [[ -f "$module/$name.qml" ]]; then rm "$module/$name.qml"; else
        printf 'singleton %s 1.0 %s.qml\n' "$name" "$name" >> "$module/qmldir"; fi
    cp "$stub" "$module/$name.qml"
done
cp "$repo/tests/artwork-print/stubs/ArtworkRequest.qml" "$module/ArtworkRequest.qml"
printf 'ArtworkRequest 1.0 ArtworkRequest.qml\n' >> "$module/qmldir"
ln -s "$repo/qml/fonts" "$module/fonts"
ln -s "$repo/qml/images" "$module/images"
export QT_QPA_PLATFORM="${QUEUE_TEST_PLATFORM:-offscreen}" QT_QPA_PLATFORMTHEME='' QT_QUICK_CONTROLS_STYLE=Basic QT_QUICK_BACKEND="${QUEUE_TEST_BACKEND:-software}"
export XDG_RUNTIME_DIR="$test_root/runtime" XDG_CONFIG_HOME="$test_root/config" XDG_DATA_HOME="$test_root/data" XDG_CACHE_HOME="$test_root/cache"
exec "$build/queue-panel" -import "$test_root/imports" -input "$suite/tst_QueuePanel.qml" "$@"
