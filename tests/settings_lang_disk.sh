#!/bin/bash
# #129: subtitle/audio language read from ajustes.txt at startup. See the .c.
#
#   bash tests/settings_lang_disk.sh
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/settings.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/settings_lang_disk.c -Isrc -o /tmp/nuvio-ajustes-idioma-disco \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-ajustes-idioma-disco
