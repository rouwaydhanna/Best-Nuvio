#!/bin/bash
# #37: clicked channel opened another one (collision in cat_indice_por_imdb due
# to the cut at ':' meant only for IMDb season:episode). See tests/canaisidx.c.
#
#   bash tests/canaisidx.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} ${NUVIO_CFLAGS:-} src/catalogo.c src/puros.c src/tendencia.c tests/canaisidx.c \
  -Isrc -o /tmp/nuvio-canaisidx-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-canaisidx-tests
