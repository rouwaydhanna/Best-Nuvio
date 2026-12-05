#!/bin/bash
# Captures of the 1.4.2 card (pt, en, focus on "Depois", reduced) as BMP, and
# the card's rules: OK runs the diagnostic, Back = Depois, and both save
# the 1.4.2 mark AND the 1.4 one. HIDDEN GL window and drawing into an FBO: nothing
# shows up on the screen of whoever runs it. It stays outside the suite (*_shot.sh): it needs GL
# and a human eye.
#
#   bash tests/novidades142_shot.sh /tmp/nuvio-novidades142
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d /tmp/nuvio-n142-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
sources=()
for source in src/*.c; do
  case "$source" in */main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/novidades142_shot.c -Isrc \
  -o /tmp/nuvio-n142-shot -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-n142-shot "${1:-/tmp/nuvio-novidades142}"
