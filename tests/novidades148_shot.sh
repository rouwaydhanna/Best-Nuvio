#!/bin/bash
# Captures of the 1.4.8 card as BMP: the live color preview at three moments of the
# cycle (first title, middle of the pass, third title) in pt, the second
# title and the focus on "Testar a velocidade" in en, and reduced animations. Before that,
# the rules: OK opens the color, Left + OK the speed test, Back = Agora
# nao, and all save the 1.4.8 mark. HIDDEN GL window and drawing into an FBO:
# nothing shows up on the screen of whoever runs it. It stays outside the suite (*_shot.sh): it needs
# GL and a human eye. No network: the art is the package's (deploy/app/art).
#
#   bash tests/novidades148_shot.sh /tmp/nuvio-novidades148
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d /tmp/nuvio-n148-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
sources=()
for source in src/*.c; do
  case "$source" in */main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/novidades148_shot.c -Isrc \
  -o /tmp/nuvio-n148-shot -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-n148-shot "${1:-/tmp/nuvio-novidades148}"
