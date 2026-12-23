#!/bin/bash
# "Hide bad sources": cinema recordings, almost unseeded sources and titles with
# hardly any source. See tests/source_filter.c. No network.
#
#   bash tests/source_filter.sh
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  [ "$source" != src/main.c ] && sources+=("$source")
done
cc "${sources[@]}" tests/source_filter.c -Isrc -o /tmp/nuvio-source-filter \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-source-filter
