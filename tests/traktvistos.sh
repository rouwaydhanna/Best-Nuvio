#!/bin/bash
# Complete Trakt watched lists (traktvistos.c) and the episode map at full size.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/usr/include/SDL2 -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/traktvistos.c src/vistoep.c src/js.c tests/traktvistos.c \
  -o /tmp/nuvio-traktvistos-tests -lpthread
/tmp/nuvio-traktvistos-tests
