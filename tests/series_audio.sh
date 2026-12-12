#!/bin/bash
# Series audience: /stats, retention (with the E2 > E1 trap), holes in the
# season, request ceiling, abandonment and the disk cache surviving a
# startup.
#
#   bash tests/series_audio.sh
#
# Compiles everything EXCEPT src/series_audio.c, which the test includes — the
# parser and the thread are static (same recipe as tests/recommend.sh).
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to run
# if dados_dir() is not it. This test WRITES serieaud-*.txt; without this line
# it would write inside the ~/.nuvio of whoever runs it.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-serieaud-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/series_audio.c) continue;; esac
  sources+=("$source")
done

cc "${sources[@]}" tests/series_audio.c -Isrc -o /tmp/nuvio-serieaud \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-serieaud
