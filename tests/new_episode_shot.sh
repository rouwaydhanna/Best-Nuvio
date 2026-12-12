#!/bin/bash
# "New episode" poster tag capture + rule checks (Linux: run under xvfb-run).
#   bash tests/new_episode_shot.sh /tmp/novoep
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-/tmp/novoep}
NUVIO_DADOS=$(mktemp -d /tmp/bn-novoep.XXXXXX); export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
sources=()
for source in src/*.c; do [ "$source" = src/main.c ] || sources+=("$source"); done
cc "${sources[@]}" tests/new_episode_shot.c -Isrc -o "$NUVIO_DADOS/shot" -O0 -w \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf) -lz -lGLESv2 -lpthread -lm
"$NUVIO_DADOS/shot" "$out"
