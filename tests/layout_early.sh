#!/bin/bash
# Trakt (watchlist/collection) on screen without waiting for the addons; lap condemned to
# the middle instead of going to the end; new addons before the list read don't
# condemn; a hanging catalog doesn't hold the round. See tests/layout_early.c.
#
#   bash tests/layout_early.sh        (SANITIZE=1 for ASan/UBSan)
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Slow catalog wait ceilings shortened: case 6 doesn't need 4 s.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} -DCAT_WAIT_SILENCE_MS=300 -DCAT_WAIT_MIN_MS=600 \
  src/cw_order.c tests/layout_early.c src/home_state.c src/catalog.c \
  src/progress.c src/pure.c src/jsw.c src/js.c src/collections.c src/net_url.c src/cat_order.c src/cat_quota.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-montagem-cedo-tests -O1 -g -pthread \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-montagem-cedo-tests
