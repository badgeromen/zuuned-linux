#!/usr/bin/env bash
# Large libraries: ZMDB scans return every item past the former fixed
# capacities, and a descriptor beyond what a ZMDB can hold fails the scan.
# Both parsers under ASan + UBSan; no USB.
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir=$(mktemp -d /tmp/libzune-zmdb-capacity.XXXXXX)
trap 'rm -rf "$fixture_dir"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter \
    -Wno-unused-function -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Iinclude -Isrc tests/zmdb-capacity.c src/wiretap.c \
    -Wl,--gc-sections -fsanitize=address,undefined -o "$fixture_dir/zmdb-capacity"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 "$fixture_dir/zmdb-capacity"
