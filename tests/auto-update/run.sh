#!/usr/bin/env bash
# Self-update gate (docs/AUTO_UPDATE.md): the production updater sources
# against a loopback fake GitHub with throwaway Ed25519 keys, signed by the
# real release tool (tools/update-manifest.sh). No network, app or USB.
# AUTO_UPDATE_SANITIZE=1 builds with ASan/UBSan.
set -euo pipefail
suite=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$suite/../.." && pwd)
build=${AUTO_UPDATE_BUILD:-/tmp/zuuned-auto-update-build-$(printf '%s' "$repo" | sha256sum | cut -c1-12)}
[[ ${AUTO_UPDATE_SANITIZE:-0} == 1 ]] && build="$build-asan"
cmake -S "$suite/backend" -B "$build" -G Ninja "-DAUTO_UPDATE_SANITIZE=$([[ ${AUTO_UPDATE_SANITIZE:-0} == 1 ]] && echo ON || echo OFF)" \
    > "$build.configure.log" 2>&1 || { tail -n 40 "$build.configure.log"; exit 1; }
cmake --build "$build" -j4 > "$build.build.log" 2>&1 || { tail -n 40 "$build.build.log"; exit 1; }

work=$(mktemp -d /tmp/zuuned-auto-update.XXXXXX)
trap 'chmod -R u+w -- "$work" 2>/dev/null; rm -rf -- "$work"' EXIT
mkdir -p "$work/config" "$work/keys"
( umask 077
  openssl genpkey -algorithm ed25519 -out "$work/keys/release.pem"
  openssl genpkey -algorithm ed25519 -out "$work/keys/other.pem" )
export XDG_CONFIG_HOME="$work/config" QT_QPA_PLATFORM=offscreen
export UPDATE_TEST_WORK="$work" UPDATE_TEST_TOOL="$repo/tools/update-manifest.sh"
export UPDATE_TEST_KEY="$work/keys/release.pem" UPDATE_TEST_OTHER_KEY="$work/keys/other.pem"
"$build/update-backend"
