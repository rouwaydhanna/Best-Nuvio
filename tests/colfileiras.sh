#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined -Wno-deprecated-declarations)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/cw_order.c src/pure.c tests/colfileiras.c src/cat_quota.c src/js.c src/collections.c src/net_url.c src/cat_order.c -o /tmp/nuvio-colfileiras-tests
/tmp/nuvio-colfileiras-tests
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} tests/colcusto.c src/js.c src/collections.c src/net_url.c -o /tmp/nuvio-colcusto
/tmp/nuvio-colcusto
