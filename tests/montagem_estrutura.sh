#!/bin/bash
# Structure (collections/order/limit) changing in the middle of the assembly does not discard
# what arrived; identity (owner/profile/addons) still discards.
#
#   bash tests/montagem_estrutura.sh
#
# Real montar() (descoberta.c via #include) with the real homeestado.c, catalogo.c,
# colecoes.c and catordem.c. See the header of tests/montagem_estrutura.c.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modulos.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/cwordem.c tests/montagem_estrutura.c src/cotacat.c src/homeestado.c src/catalogo.c \
  src/progresso.c src/puros.c src/jsw.c src/js.c src/colecoes.c src/redeurl.c src/catordem.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-montagem-estrutura-tests -O1 -g -pthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-montagem-estrutura-tests
