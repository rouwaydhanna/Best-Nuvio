#!/bin/bash
# Collection page tabs in both states, as BMP. Not part of the suite
# (tools/test-all.sh skips *_shot.sh): it needs a GL window and a human eye.
#
#   bash tests/see_all_shot.sh /tmp/nuvio-vertudo
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-vertudo-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/see_all.c) continue;; esac
  sources+=("$source")
done
# src/see_all.c is INCLUDED by the test: desenharCard and the channel list are
# static, and seeding from the inside is the only way to photograph without an
# addon running.
cc "${sources[@]}" tests/see_all_shot.c -Isrc -o /tmp/nuvio-vertudo-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-vertudo-shot "$@"
