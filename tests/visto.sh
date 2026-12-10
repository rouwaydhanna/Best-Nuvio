#!/bin/bash
# "Mark as watched" on Trakt, Simkl and the Nuvio account (visto.c) and the
# whole season in a single request (issue #108). Fake network in tests/visto.c;
# the real modules, no SDL linked, no network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-visto-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc tests/stubs_modulos.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wextra -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/visto.c src/simkl.c src/syncprog.c src/progresso.c src/puros.c src/trakt.c src/cwordem.c \
  src/vistoep.c src/syncvisto.c src/js.c src/jsw.c tests/visto.c -o "$tmp/visto" -lpthread
"$tmp/visto"
