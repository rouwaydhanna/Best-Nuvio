#!/bin/bash
# Episode ranges against the growing catalog.
#
#   bash tests/cateps.sh
#
# Only src/catalogo.c, like tests/catfileira.sh: the rule is about indexes and
# doesn't depend on SDL, network or discovery.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# cateps.c includes the whole descoberta.c (for the pure TMDB enrichment),
# so the link needs the same set as tests/colfileiras.sh plus the real
# catalogo.c — which is the object of the original test.
cc ${flags[@]+"${flags[@]}"} src/catalogo.c src/cwordem.c tests/cateps.c src/cotacat.c \
  src/js.c src/colecoes.c src/redeurl.c src/catordem.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-cateps-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-cateps-tests
