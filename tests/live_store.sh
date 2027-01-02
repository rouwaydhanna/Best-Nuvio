#!/bin/bash
# The channels of Live TV (live_store.c): lists read piece by piece, copies folded into one
# channel, groups, what is kept, and a list of 20,000. Pretend network, no screen.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-store-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -Isrc src/live_store.c src/live_filter.c src/live_names.c src/live_once.c src/live_paste.c src/js.c \
  tests/live_store.c -o "$tmp/t" -lpthread
"$tmp/t" "$tmp"
