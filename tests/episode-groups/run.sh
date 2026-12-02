#!/usr/bin/env bash
# TMDB episode groups and title matching for video episodes. Offline.
set -euo pipefail
cd "$(dirname "$0")/../.."
groups_build=$(mktemp -d /tmp/zuuned-episode-groups-build.XXXXXX)
trap 'rm -rf -- "$groups_build"' EXIT
read -r -a groups_libs <<< "$(pkg-config --cflags --libs Qt6Core Qt6Network)"
${CXX:-c++} -std=c++20 -O1 -g -Wall -Wextra -fPIC -fsanitize=address,undefined -Isrc -Isrc/library \
    tests/episode-groups/test.cpp src/library/EpisodeGroups.cpp src/library/TmdbClient.cpp \
    "${groups_libs[@]}" -o "$groups_build/test"
"$groups_build/test"
