#!/usr/bin/env bash
# HD artist identity on the per-connection artist index (500-artist
# transaction counts, firmware changes, invalidation, failures) and the strict
# album list's nameless albums. Real hd_artwork.c over an in-memory HD; no USB.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/libzune-hd-artist-index.XXXXXX")
trap 'rm -rf "$work"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -DUSE_LIBAV -O1 -g -Wall -Wextra -Werror -Wno-unused-function \
 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc tests/hd_artist_index.c src/wiretap.c \
 $(pkg-config --cflags --libs libavcodec libavutil) -o "$work/test"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 "$work/test"
