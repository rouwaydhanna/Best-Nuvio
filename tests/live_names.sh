#!/bin/bash
# What lists write about channels (live_names.c): names, countries, kinds. No network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-names-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/live_names.c src/live_once.c tests/live_names.c -o "$tmp/t"
"$tmp/t"
