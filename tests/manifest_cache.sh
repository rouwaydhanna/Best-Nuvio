#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -ffunction-sections -fdata-sections -Wl,-dead_strip \
       -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
       -Wno-deprecated-declarations -Wno-macro-redefined)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# SO discovery.c: as duas funcoes publicas testadas (desc_manifesto_cache_*)
# don't call the network, addons.c, SDL, settings, rows, collections, trakt or
# cloud — only the file's own static lock and table. -dead_strip with
# per-function sections drops the rest this test doesn't reach, so none
# of those modules needs a stub (same recipe as tests/homepos.sh).
cc tests/engine_adapter_stubs.c "${flags[@]}" src/discovery.c src/cw_order.c tests/manifest_cache.c \
  -o /tmp/nuvio-manifesto-cache-tests
/tmp/nuvio-manifesto-cache-tests
