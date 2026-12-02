#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
# This fixture is entirely offline. The throwaway private key never leaves
# this temporary directory and is removed before the tested processes start.
openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj /CN=zuuned-offline-fixture \
  -keyout "$scratch/key.pem" -out "$scratch/cert.pem" >/dev/null 2>&1
rm "$scratch/key.pem"
g++ -std=c++20 -O2 -Wall -Wextra -pthread tests/crypto-lifetime/backend.cpp \
  $(pkg-config --cflags --libs Qt6Core Qt6Network) -o "$scratch/crypto-lifetime"
ulimit -c 0
runs=${ZUUNED_CRYPTO_RUNS:-40}
if [[ ! "$runs" =~ ^[0-9]+$ ]] || (( runs < 1 || runs > 100 )); then
  echo 'ZUUNED_CRYPTO_RUNS must be between 1 and 100' >&2
  exit 2
fi
for ((i=1; i<=runs; ++i)); do
  timeout 15 "$scratch/crypto-lifetime" "$scratch/cert.pem" "${@}"
done
echo "PASS crypto lifetime ${1:-anchored}: $runs fresh processes, $((runs * 400)) certificate decodes, $((runs * 20000)) temporary hashes"
