#!/bin/bash
# Discover "My services": hold OK on a service tile marks it, the two
# "new on your services" rows point at the marked ids, and the choice
# survives on disk.
#
#   bash tests/vitrine_meus.sh
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-vitrine-dados.XXXXXX)
export NUVIO_DADOS NV_REGIAO=SE
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/vitrine.c) continue;; esac
  sources+=("$source")
done
# src/vitrine.c is INCLUDED by the test (static state). TMDB points at a closed
# local port so the worker never reaches the internet.
cc "${sources[@]}" tests/vitrine_meus.c -Isrc -o /tmp/nuvio-vitrine-meus \
  '-DVT_TMDB="http://127.0.0.1:9/3"' \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-vitrine-meus "$@"
