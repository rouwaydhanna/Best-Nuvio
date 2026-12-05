#!/bin/bash
# Trakt (watchlist/collection) on screen without waiting for the addons; a condemned round stops
# in the middle instead of going all the way; new addons before the list is read do not
# condemn; a hanging catalog does not hold the round. See tests/montagem_cedo.c.
#
#   bash tests/montagem_cedo.sh        (SANITIZE=1 for ASan/UBSan)
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Slow-catalog wait caps shortened: case 6 does not need 4 s.
cc ${flags[@]+"${flags[@]}"} -DCAT_ESPERA_SILENCIO_MS=300 -DCAT_ESPERA_MIN_MS=600 \
  src/cwordem.c tests/montagem_cedo.c src/homeestado.c src/catalogo.c \
  src/progresso.c src/js.c src/colecoes.c src/redeurl.c src/catordem.c src/cotacat.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-montagem-cedo-tests -O1 -g -pthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-montagem-cedo-tests
