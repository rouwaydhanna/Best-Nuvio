#!/bin/bash
# needs: sips
# The drawing-size variant: the rule (art_size.c) and the cache
# (texvariante.c: key, disk and hero promotion). No network.
#
#   bash tests/art_size.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/art_size.c tests/art_size.c \
  -Isrc -o /tmp/nuvio-artetamanho-tests -O1 -g \
  -Wall -Wextra -Wno-deprecated-declarations
/tmp/nuvio-artetamanho-tests

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/tex_cache.c) continue;; esac
  sources+=("$source")
done
# Each TMDB size with its real width ("original" at 1600).
sips -z 439 780 tests/sample.jpg --out /tmp/nuvio-texvariante-780.jpg >/dev/null
sips -z 720 1280 tests/sample.jpg --out /tmp/nuvio-texvariante-1280.jpg >/dev/null
sips -z 900 1600 tests/sample.jpg --out /tmp/nuvio-texvariante-1600.jpg >/dev/null
cc ${flags[@]+"${flags[@]}"} "${sources[@]}" tests/texvariante.c -Isrc -o /tmp/nuvio-texvariante \
  -O1 -g -Wall -Wextra -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-texvariante /tmp/nuvio-texvariante-780.jpg \
  /tmp/nuvio-texvariante-1280.jpg /tmp/nuvio-texvariante-1600.jpg
