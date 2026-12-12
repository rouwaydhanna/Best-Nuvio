#!/bin/bash
# Agenda captures as BMP, with no interaction and no network.
#
#   bash tests/schedule_shot.sh /tmp/nuvio-agenda
#
# Not part of the suite (tools/test-all.sh skips *_shot.sh): it needs a GL window
# and a human eye to judge.
#
# NUVIO_DADOS points to a temporary folder and the .c ABORTS if dados_dir() is not
# exactly it — the capture writes agenda-p1.txt and lembretes-p1.txt, and a
# test in this repository has already written over the owner's real data.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-agenda-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados da captura em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/schedule_shot.c -Isrc -o /tmp/nuvio-agenda-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-agenda-shot "$@"
