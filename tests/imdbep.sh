#!/bin/bash
# IMDb per-episode ratings: offline parse; pass "<tt> <season>" for a live query.
#   bash tests/imdbep.sh [tt0903747 1]
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d /tmp/nuvio-imdbep-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
if [ "$(uname)" = Darwin ]; then
  INC="-I/opt/homebrew/include -I/opt/homebrew/include/SDL2"; LIB="-L/opt/homebrew/lib"
else
  INC="$(pkg-config --cflags sdl2)"; LIB=""
fi
sources=()
for source in src/*.c; do
  case "$source" in src/main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/imdbep.c -Isrc $INC $LIB -o /tmp/nuvio-imdbep -O1 -g -w \
  $( [ "$(uname)" = Darwin ] && echo "-lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL" \
     || echo "$(pkg-config --libs sdl2 SDL2_image SDL2_ttf) -lz -lGL -lpthread -lm" )
/tmp/nuvio-imdbep "$@"
