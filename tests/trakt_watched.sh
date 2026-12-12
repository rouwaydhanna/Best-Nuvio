#!/bin/bash
# Complete Trakt watched lists (trakt_watched.c) and the episode map at full size.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/usr/include/SDL2 -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/trakt_watched.c src/watched_ep.c src/js.c tests/trakt_watched.c \
  -o /tmp/nuvio-traktvistos-tests -lpthread
/tmp/nuvio-traktvistos-tests
