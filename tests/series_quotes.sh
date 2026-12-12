#!/bin/bash
# Quotes (Wikiquote) and production sheet (Wikidata): reading the SPARQL response,
# wikitext cleaning, extraction of the lines in both formats, and the cache — with
# the NEGATIVE CACHE, which is what holds down the cost of titles that have nothing.
#
#   bash tests/series_quotes.sh
#
# Compiles everything EXCEPT src/series_quotes.c, which the test includes.
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to run
# if dados_dir() is not it.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-seriefrases-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/series_quotes.c) continue;; esac
  sources+=("$source")
done

cc "${sources[@]}" tests/series_quotes.c -Isrc -o /tmp/nuvio-seriefrases \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-seriefrases
