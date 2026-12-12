#!/bin/bash
# Structure (collections/order/limit) changing in the middle of the assembly does not discard
# what arrived; identity (owner/profile/addons) still discards.
#
#   bash tests/layout_struct.sh
#
# Real montar() (discovery.c via #include) with the real home_state.c, catalog.c,
# collections.c and cat_order.c. See the header of tests/layout_struct.c.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/cw_order.c tests/layout_struct.c src/cat_quota.c src/home_state.c src/catalog.c \
  src/progress.c src/pure.c src/jsw.c src/js.c src/collections.c src/net_url.c src/cat_order.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-montagem-estrutura-tests -O1 -g -pthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-montagem-estrutura-tests
