#!/bin/bash
# Captures of the three audience panels, in BMP, without network and without
# interaction. Not part of the suite (test-all.sh skips *_shot.sh): needs a GL
# window and a human eye to judge.
#
#   bash tests/series_audio_shot.sh /tmp/nuvio-serieaud
#
# Compiles everything EXCEPT src/series_audio.c, which the capture includes so it can
# load the measured numbers straight into the module's vectors — no network, no
# thread and no cache.
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/series_audio.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/series_audio_shot.c -Isrc -o /tmp/nuvio-serieaud-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-serieaud-shot "$@"
