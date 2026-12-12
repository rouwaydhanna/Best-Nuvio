#!/bin/bash
# Guide channel card in both states, as BMP. It is not in the suite
# (tools/test-all.sh skips *_shot.sh): it needs a GL window and a human eye.
#
#   bash tests/guide_shot.sh /tmp/nuvio-guia
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-guia-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/guide.c) continue;; esac
  sources+=("$source")
done
# src/guide.c is INCLUDED by the test: desenharCard and the channel list are
# static, and seeding from inside is the only way to photograph without an addon up.
cc "${sources[@]}" tests/guide_shot.c -Isrc -o /tmp/nuvio-guia-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-guia-shot "$@"
