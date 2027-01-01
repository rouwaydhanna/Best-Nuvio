#!/bin/bash
# The names and numbers of the page that adds channels: no login may show. See live_add.c.
#
#   bash tests/live_add.sh
set -eu
cd "$(dirname "$0")/.."
bin="$(mktemp "${TMPDIR:-/tmp}/nuvio-live-add.XXXXXX")"
trap 'rm -f "$bin"' EXIT
cc -O1 -g -Isrc -ffunction-sections -fdata-sections -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  src/live_add.c tests/live_add.c -o "$bin" -lm
"$bin"
