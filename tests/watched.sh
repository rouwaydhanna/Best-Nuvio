#!/bin/bash
# "Mark as watched" on Trakt, Simkl and the Nuvio account (watched.c) and the
# whole season in a single request (issue #108). Fake network in tests/watched.c;
# the real modules, no SDL linked, no network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-visto-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/watched.c src/simkl.c src/sync_progress.c src/progress.c src/pure.c src/trakt.c src/rewatch.c src/cw_order.c \
  src/watched_ep.c src/sync_watched.c src/js.c src/jsw.c tests/watched.c -o "$tmp/visto" -lpthread
"$tmp/visto"
