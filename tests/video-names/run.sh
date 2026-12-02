#!/usr/bin/env bash
# "S02 E11" names and the one-time re-read of stored video names. Offline.
set -euo pipefail
cd "$(dirname "$0")/../.."
names_build=$(mktemp -d /tmp/zuuned-video-names-build.XXXXXX)
trap 'rm -rf -- "$names_build"' EXIT
mkdir -p "$names_build/config" "$names_build/cache" "$names_build/data"
export XDG_CONFIG_HOME="$names_build/config" XDG_CACHE_HOME="$names_build/cache" XDG_DATA_HOME="$names_build/data"
read -r -a names_libs <<< "$(pkg-config --cflags --libs Qt6Core Qt6Concurrent sqlite3 libavformat libavcodec libavutil)"
read -r -a names_cflags <<< "$(pkg-config --cflags Qt6Core Qt6Concurrent libavformat libavcodec libavutil)"
names_libexec=$(pkg-config --variable=libexecdir Qt6Core)
"$names_libexec/moc" "${names_cflags[@]}" src/library/LibraryScanner.h -o "$names_build/moc_LibraryScanner.cpp"
${CC:-cc} -std=gnu99 -O1 -g -DUSE_LIBAV -ffunction-sections -fdata-sections \
    -Ilibzune/include -Ilibzune/src "${names_cflags[@]}" -c libzune/src/util.c -o "$names_build/util.o"
${CXX:-c++} -std=c++20 -O1 -g -Wall -Wextra -fPIC -Isrc -Ilibzune/include \
    tests/video-names/backend.cpp src/library/LibraryScanner.cpp src/library/LibraryDb.cpp \
    src/library/VideoNaming.cpp "$names_build/moc_LibraryScanner.cpp" "$names_build/util.o" \
    -Wl,--gc-sections "${names_libs[@]}" -o "$names_build/test"
"$names_build/test"
