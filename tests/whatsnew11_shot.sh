#!/bin/bash
# Captures of the 1.1 what's-new card as BMP, no interaction and no network.
#
#   bash tests/whatsnew11_shot.sh /tmp/nuvio-n11
#
# It is not in the suite (tools/test-all.sh skips *_shot.sh): it needs a GL window
# and a human eye to judge.
#
# NUVIO_DADOS points to a temporary folder and the .c ABORTS if dados_dir() is not
# exactly it — closing the card WRITES novidades-11.txt, and a test in this
# repository has already overwritten the owner's real data.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-n11-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "capture data in $NUVIO_DADOS"


sources=()
for source in src/*.c; do
  case "$source" in */main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/whatsnew11_shot.c -Isrc \
  -o /tmp/nuvio-n11-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-n11-shot "$@"
