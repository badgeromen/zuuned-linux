#!/usr/bin/env bash
# GetZMDB on a busy device: a bounded header wait, drained failures and
# skipped late answers. Real zmdb_io.c over a scripted bulk pipe with virtual
# time; no USB.
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir=$(mktemp -d /tmp/libzune-zmdb-patience.XXXXXX)
trap 'rm -rf "$fixture_dir"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -Iinclude -Isrc \
    tests/zmdb-patience.c src/wiretap.c src/zmdb_io.c -Wl,--wrap=clock_gettime \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined -pthread -o "$fixture_dir/zmdb-patience"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 "$fixture_dir/zmdb-patience"
