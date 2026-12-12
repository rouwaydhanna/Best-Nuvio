#!/bin/bash
# Windows (ini, n) of the published rows pointing to items from ANOTHER block:
# "Amigos assistindo" with package titles and no name, measured on the LG C9 with
# Codex's work. See tests/homejanelas.c.
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined -Wno-deprecated-declarations)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modules.c tests/engine_adapter_stubs.c src/pure.c ${flags[@]+"${flags[@]}"} src/cw_order.c tests/homejanelas.c src/cat_quota.c src/js.c src/collections.c src/net_url.c src/cat_order.c -o /tmp/nuvio-homejanelas-tests
/tmp/nuvio-homejanelas-tests
