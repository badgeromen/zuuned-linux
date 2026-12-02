#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir=$(mktemp -d /tmp/libzune-sync-notify.XXXXXX)
trap 'rm -rf "$fixture_dir"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -O1 -g -Wall -Wextra \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Iinclude -Isrc tests/sync_notify.c src/finalize.c src/mtp.c src/wiretap.c \
    -Wl,--gc-sections -fsanitize=address,undefined -o "$fixture_dir/sync-notify"
ASAN_OPTIONS=detect_leaks=1 "$fixture_dir/sync-notify"
