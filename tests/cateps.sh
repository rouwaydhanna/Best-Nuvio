#!/bin/bash
# Faixas de episodio contra o catalogo que cresce.
#
#   bash tests/cateps.sh
#
# So src/catalog.c, como tests/catfileira.sh: a regra e sobre indices e nao
# depende de SDL, de rede nem da descoberta.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# cateps.c inclui discovery.c inteiro (pelo enriquecimento TMDB, puro),
# entao o link precisa do mesmo conjunto de tests/colfileiras.sh mais o
# catalog.c de verdade — que e o objeto do teste original.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/cw_order.c src/pure.c tests/cateps.c src/cat_quota.c \
  src/js.c src/collections.c src/net_url.c src/cat_order.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-cateps-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-cateps-tests
