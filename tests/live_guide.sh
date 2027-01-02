#!/bin/bash
# What is on (live_guide.c): XMLTV read in pieces, packed or not, and whose programs they are.
# Files made here, no network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-guide-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -DEARLY_MS=0u -Isrc src/live_guide.c src/live_store.c src/live_filter.c src/live_names.c src/live_once.c \
  src/live_paste.c src/js.c tests/live_guide.c -o "$tmp/t" -lz -lpthread
"$tmp/t" "$tmp"
