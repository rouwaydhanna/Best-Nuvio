#!/bin/bash
# "Remove from Continue Watching" on Trakt (trakt_playback_clear) and what this TV remembers
# of it (prog_removed_ms, prog_taken_ms). See tests/trakt_paused.c. Pretend Trakt, no network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-paused-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/rewatch.c src/trakt.c src/cw_order.c src/progress.c src/pure.c src/watched_ep.c src/js.c src/jsw.c \
  tests/trakt_paused.c -o "$tmp/paused" -lm -lpthread
"$tmp/paused"
