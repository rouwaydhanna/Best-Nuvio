#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -ffunction-sections -fdata-sections -Wl,-dead_strip -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined -Wno-deprecated-declarations)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/cw_order.c src/pure.c tests/collections_data.c src/js.c -o /tmp/nuvio-collections-data-tests
/tmp/nuvio-collections-data-tests
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} tests/badges.c -o /tmp/nuvio-badges-tests
/tmp/nuvio-badges-tests
