#!/bin/bash
# Captures of the quotes and sheet panels, in BMP, without network and without
# interaction. Not part of the suite (testa-tudo.sh skips *_shot.sh): needs a GL
# window and a human eye to judge.
#
#   bash tests/seriefrases_shot.sh /tmp/nuvio-seriefrases
#
# Compiles everything EXCEPT src/seriefrases.c, which the capture includes so it
# can load the measured numbers straight into the module's vectors — no network,
# no thread and no cache.
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/seriefrases.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/seriefrases_shot.c -Isrc -o /tmp/nuvio-seriefrases-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-seriefrases-shot "$@"
