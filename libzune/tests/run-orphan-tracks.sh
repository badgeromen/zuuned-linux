#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir=$(mktemp -d "${TMPDIR:-/tmp}/libzune-orphan-tracks.XXXXXX")
trap 'rm -rf "$fixture_dir"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Iinclude -Isrc tests/orphan_tracks.c src/wiretap.c src/album.c \
    -Wl,--gc-sections -o "$fixture_dir/orphan-tracks"
ASAN_OPTIONS=detect_leaks=1 "$fixture_dir/orphan-tracks"
