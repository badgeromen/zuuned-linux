#!/usr/bin/env bash
# Late answers: a response or data container of an earlier transaction is
# skipped (bounded) instead of being taken as the next transaction's answer;
# slow operations get a longer bounded first-reply wait. Real PTP, MTP and
# upload code over a scripted bulk pipe with virtual time; no USB.
set -euo pipefail
cd "$(dirname "$0")/.."
fixture_dir=$(mktemp -d /tmp/libzune-ptp-stale.XXXXXX)
trap 'rm -rf "$fixture_dir"' EXIT
${CC:-cc} -std=c99 -D_GNU_SOURCE -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter \
    -Wno-unused-function -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Iinclude -Isrc tests/ptp-stale.c src/ptp.c src/mtp.c src/upload.c src/usb_recovery.c src/wiretap.c \
    -Wl,--gc-sections -Wl,--wrap=clock_gettime -fsanitize=address,undefined -o "$fixture_dir/ptp-stale"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 "$fixture_dir/ptp-stale"
