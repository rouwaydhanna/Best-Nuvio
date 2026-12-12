#!/bin/bash
# Trakt (watchlist/colecao) na tela sem esperar os addons; volta condenada para
# no meio em vez de ir ate o fim; addons novos antes da leitura da lista nao
# condenam; catalogo pendurado nao segura a rodada. Ver tests/layout_early.c.
#
#   bash tests/layout_early.sh        (SANITIZE=1 para ASan/UBSan)
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Tetos de espera do catalogo lento encurtados: o caso 6 nao precisa de 4 s.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} -DCAT_WAIT_SILENCE_MS=300 -DCAT_WAIT_MIN_MS=600 \
  src/cw_order.c tests/layout_early.c src/home_state.c src/catalog.c \
  src/progress.c src/pure.c src/jsw.c src/js.c src/collections.c src/net_url.c src/cat_order.c src/cat_quota.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-montagem-cedo-tests -O1 -g -pthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-montagem-cedo-tests
