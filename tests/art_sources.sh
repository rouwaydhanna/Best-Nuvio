#!/bin/bash
# Reading of the responses from the highlight art sources (src/art_sources.c) and the
# choice in the Apple search (trailer_apple.c), against REAL responses recorded
# in tests/fixtures/arte (TMDB, Kitsu, AniList and Apple via curl on 23/09).
# No network.
#   bash tests/art_sources.sh
set -eu
cd "$(dirname "$0")/.."
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -Isrc tests/art_sources.c src/art_sources.c src/js.c -o /tmp/nuvio-artefontes -O1 -g -Wall -Wextra
/tmp/nuvio-artefontes tests/fixtures/arte
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wno-unused-function -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  tests/trailer_apple-art.c src/js.c -L/opt/homebrew/lib -lSDL2 -lpthread -o /tmp/nuvio-trailerapple-arte
/tmp/nuvio-trailerapple-arte tests/fixtures/arte
