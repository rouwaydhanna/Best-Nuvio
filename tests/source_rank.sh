#!/bin/bash
# Which source is the best one, and why. See tests/source_rank.c. No network.
#
#   bash tests/source_rank.sh
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  [ "$source" != src/main.c ] && sources+=("$source")
done
cc "${sources[@]}" tests/source_rank.c -Isrc -o /tmp/nuvio-source-rank \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-source-rank "$@"
