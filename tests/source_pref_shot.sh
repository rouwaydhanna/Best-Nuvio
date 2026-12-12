#!/bin/bash
# Capture of the sources sheet with the "Sua escolha anterior" mark (issue #56).
# It is not in the suite: it needs a GL window and a human eye to judge.
#
#   bash tests/source_pref_shot.sh /tmp/nuvio-fontepref
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d /tmp/nuvio-fontepref-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/source_pref_shot.c -Isrc -o /tmp/nuvio-fontepref-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-fontepref-shot "$@"
