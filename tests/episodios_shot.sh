#!/bin/bash
# Captures of the episodes sheet and the watched menu, as BMP, with no
# interaction. Not in the suite: needs a GL window and a human eye to judge.
#
#   bash tests/ajustes_shot.sh /tmp/nuvio-ajustes-antes
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d /tmp/nuvio-episodios-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/episodios_shot.c -Isrc -o /tmp/nuvio-episodios-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-episodios-shot "$@"
