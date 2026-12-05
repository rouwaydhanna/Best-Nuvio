#!/bin/bash
# Account library and watched items. Does NOT need network: the test feeds the
# reader the responses the server sends, transcribed from the contract in
# section 1.5 of PLANO-CONTA-SYNC.md and checked against the web app.
#
#   bash tests/contalib.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Only contalib.c and js.c: the reader doesn't depend on SDL, network or
# discovery. The catalog comes in as a double inside tests/contalib.c — linking
# catalogo.c would drag discovery, trakt and progress along, and a test that
# needs the whole app to prove a parser stops being run.
# src/vistoep.c COMES IN because contalib now sends the episode row to the
# watched-episodes map, instead of discarding it.
cc ${flags[@]+"${flags[@]}"} src/contalib.c src/js.c src/vistoep.c tests/contalib.c \
  -Isrc -o /tmp/nuvio-contalib-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-contalib-tests
