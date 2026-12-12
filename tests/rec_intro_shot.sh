#!/bin/bash
# Captures of the three pages of the Social first-time card, in BMP, without
# interaction. Not part of the suite: needs a GL window and a human eye.
#
#   bash tests/rec_intro_shot.sh /tmp/nuvio-recintro
#
# src/recommend.c is INCLUDED by the test (as in tests/social_shot.sh) so that
# NV_REC_URL is defined: without it recomenda_ativo() is 0 and the card does not
# open — which is the right behavior of the package without a service, and not
# what this photo wants to prove.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-recintro-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados da captura em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/recommend.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/rec_intro_shot.c -Isrc -o /tmp/nuvio-recintro-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-recintro-shot "$@"
