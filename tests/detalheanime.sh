#!/bin/bash
# Anime detail: uncertain type doesn't become a movie (tests/detalheanime.c).
#
#   bash tests/detalheanime.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# detalheanime.c includes the whole discovery.c (buscarEps and deMeta are static),
# with the same link set as tests/cateps.sh.
cc tests/stubs_modules.c src/pure.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/cw_order.c tests/detalheanime.c src/cat_quota.c \
  src/js.c src/collections.c src/net_url.c src/cat_order.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-detalheanime-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-detalheanime-tests
