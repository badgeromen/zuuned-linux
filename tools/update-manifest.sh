#!/usr/bin/env bash
# Writes and signs the self-update description of one release AppImage
# (docs/AUTO_UPDATE.md):
#
#   tools/update-manifest.sh <AppImage> <version> <arch> <private-key.pem> <out-dir>
#
# produces <out-dir>/zuuned-update-<arch>.json and .json.sig. Upload both to
# the GitHub release next to the AppImage, unchanged and under these names.
# Zuuned only offers a release whose description verifies against the
# release key compiled into it, names that release's version and this
# AppImage's exact name and size, and whose download matches the SHA-256.
# The private key is the release key: keep it out of every repository,
# shared cache, container image and log.
set -euo pipefail
if [[ $# -ne 5 ]]; then
    echo "usage: $0 <AppImage> <version> <arch> <private-key.pem> <out-dir>" >&2
    exit 2
fi
appimage=$1 version=$2 arch=$3 key=$4 out=$5
[[ -f $appimage ]] || { echo "No such AppImage: $appimage" >&2; exit 1; }
[[ -r $key ]] || { echo "Cannot read the signing key: $key" >&2; exit 1; }
[[ $version =~ ^[0-9]+(\.[0-9]+){1,3}(-[0-9A-Za-z.-]+)?$ ]] || { echo "Not a release version: $version" >&2; exit 1; }
[[ $arch == x86_64 || $arch == aarch64 ]] || { echo "Unknown architecture: $arch" >&2; exit 1; }
# An AppImage (type 2): ELF with "AI\x02" at offset 8.
magic=$(head -c 11 -- "$appimage" | od -An -tx1 | tr -d ' \n')
[[ $magic == 7f454c46????????414902 ]] || { echo "Not a type 2 AppImage: $appimage" >&2; exit 1; }
name=$(basename -- "$appimage")
[[ $name != */* && $name != *'"'* && $name != *'\'* ]] || { echo "Unusable file name: $name" >&2; exit 1; }
size=$(stat -c %s -- "$appimage")
sha=$(sha256sum -- "$appimage" | cut -d' ' -f1)
mkdir -p -- "$out"
manifest="$out/zuuned-update-$arch.json"
printf '{\n  "format": 1,\n  "product": "zuuned-linux",\n  "version": "%s",\n  "arch": "%s",\n  "asset": "%s",\n  "size": %s,\n  "sha256": "%s"\n}\n' \
    "$version" "$arch" "$name" "$size" "$sha" > "$manifest"
tmp=$(mktemp)
trap 'rm -f -- "$tmp"' EXIT
openssl pkeyutl -sign -rawin -inkey "$key" -in "$manifest" -out "$tmp"
[[ $(stat -c %s -- "$tmp") == 64 ]] || { echo "The key did not produce an Ed25519 signature." >&2; exit 1; }
base64 -w0 < "$tmp" > "$manifest.sig"
printf '\n' >> "$manifest.sig"
# Check it the way a release must be checked: against the public half.
pub=$(mktemp)
trap 'rm -f -- "$tmp" "$pub"' EXIT
openssl pkey -in "$key" -pubout -out "$pub"
openssl pkeyutl -verify -rawin -pubin -inkey "$pub" -in "$manifest" -sigfile "$tmp" > /dev/null
key_hex=$(openssl pkey -pubin -in "$pub" -outform DER | tail -c 32 | od -An -tx1 | tr -d ' \n')
echo "Signed $manifest ($name, $size bytes) with key $key_hex"
