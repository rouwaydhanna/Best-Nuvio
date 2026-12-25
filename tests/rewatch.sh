#!/bin/bash
# A show seen in full and watched again: which episode comes next, per Trakt (rewatch.c and
# trakt_resume in trakt.c). See tests/rewatch.c. Pretend Trakt, no network.
#
#   bash tests/rewatch.sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-rewatch-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/rewatch.c src/trakt.c src/cw_order.c src/progress.c src/pure.c src/watched_ep.c src/js.c src/jsw.c \
  tests/rewatch.c -o "$tmp/rewatch" -lm -lpthread
"$tmp/rewatch"
