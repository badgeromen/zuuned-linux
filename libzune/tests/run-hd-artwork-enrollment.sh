#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -DUSE_LIBAV -O1 -g -Wall -Wextra -Werror -Wno-unused-function \
 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc tests/hd_artwork_enrollment.c src/wiretap.c \
 $(pkg-config --cflags --libs libavcodec libavutil) -o "$work/test"
ASAN_OPTIONS=detect_leaks=1 "$work/test"
