#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Brings up the whole app except main, like tests/player.sh: posplay.c talks to
# the catalog, extras and video. No window is opened — posplay_atualizar does
# not draw, and it is only it and posplay_evento that this test exercises.
cc ${flags[@]+"${flags[@]}"} "${sources[@]}" tests/posplay.c -Isrc -o /tmp/nuvio-posplay-tests \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-posplay-tests "$@"
