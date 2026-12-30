#!/bin/bash
# Where a film was stopped reaches Trakt in the end (trakt_mark, trakt_mark_pump).
# See tests/trakt_marks.c. Pretend Trakt, no network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-marks-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/rewatch.c src/trakt.c src/cw_order.c src/progress.c src/pure.c src/watched_ep.c src/js.c src/jsw.c \
  tests/trakt_marks.c -o "$tmp/marks" -lm -lpthread
"$tmp/marks"
