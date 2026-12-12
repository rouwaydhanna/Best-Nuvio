#!/bin/bash
# Captures of the "Entre amigos" screen (social.c) in BMP, without network and
# without interaction. Not part of the suite: needs a GL window and a human eye
# to judge.
#
#   bash tests/social_screen_shot.sh /tmp/nuvio-social-tela
#   NUVIO_RAIL=fixa bash tests/social_screen_shot.sh /tmp/nuvio-social-fixa
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-social-tela.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/social.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/social_screen_shot.c -Isrc -o /tmp/nuvio-social-tela-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-social-tela-shot "$@"
