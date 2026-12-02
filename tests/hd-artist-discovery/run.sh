#!/usr/bin/env bash
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$(pkg-config --variable=libexecdir Qt6Core)/moc" "$repo/src/artwork/HdArtistArtDiscovery.h" -o "$work/moc.cpp"
c++ -std=c++20 -Wall -Wextra -fPIC -I"$repo/src" \
 "$repo/tests/hd-artist-discovery/backend.cpp" "$work/moc.cpp" \
 "$repo/src/artwork/HdArtistArtDiscovery.cpp" "$repo/src/artwork/HdArtistArtStore.cpp" \
 "$repo/src/library/MusicIdentityClient.cpp" "$repo/src/library/ArtworkHttp.cpp" \
 $(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Network Qt6Concurrent) -o "$work/test"
"$work/test" "$@"
