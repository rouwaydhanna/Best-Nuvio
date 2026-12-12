#!/bin/bash
# Factory defaults of settings.c (positional vector `valor[]`). See the .c.
#
#   bash tests/settings_defaults.sh
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/settings.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/settings_defaults.c -Isrc -o /tmp/nuvio-ajustes-padroes \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-ajustes-padroes
