#!/bin/bash
# Watched-episodes map. No SDL, no network: only watched_ep.c and the JSON reader.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/watched_ep.c src/js.c tests/watched_ep.c \
  -Isrc -o /tmp/nuvio-vistoep-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-vistoep-tests
