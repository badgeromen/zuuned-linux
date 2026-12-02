#!/usr/bin/env bash
# Production status component, isolated profile, no device service or USB.
set -euo pipefail
suite=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$suite/../.." && pwd)
test_root=$(mktemp -d /tmp/zuuned-hd-sync-status.XXXXXX)
trap 'rm -rf -- "$test_root"' EXIT
mkdir -p "$test_root/imports/Zuuned" "$test_root/runtime" "$test_root/config" "$test_root/data" "$test_root/cache"
chmod 700 "$test_root/runtime"
for component in ArtworkSyncStatus Theme; do
    ln -s "$repo/qml/$component.qml" "$test_root/imports/Zuuned/$component.qml"
done
cp "$repo/tests/actions/photo-stubs/AppSettings.qml" "$test_root/imports/Zuuned/AppSettings.qml"
ln -s "$repo/qml/fonts" "$test_root/imports/Zuuned/fonts"
cat > "$test_root/imports/Zuuned/qmldir" <<'MODULE'
module Zuuned
ArtworkSyncStatus 1.0 ArtworkSyncStatus.qml
singleton Theme 1.0 Theme.qml
singleton AppSettings 1.0 AppSettings.qml
MODULE
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic QT_QPA_PLATFORMTHEME=''
export XDG_RUNTIME_DIR="$test_root/runtime" XDG_CONFIG_HOME="$test_root/config" XDG_DATA_HOME="$test_root/data" XDG_CACHE_HOME="$test_root/cache"
/usr/lib/qt6/bin/qmltestrunner -import "$test_root/imports" -input "$suite" "$@"
