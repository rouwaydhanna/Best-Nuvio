#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -ffunction-sections -fdata-sections -Wl,-dead_strip -Isrc \
       -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
       -Wno-macro-redefined -Wno-deprecated-declarations)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# tests/proximo.c includes src/proximo.c directly: the rule depends on nothing
# in the app (neither SDL nor catalogo.c), so there is nothing to link besides
# it.
cc ${flags[@]+"${flags[@]}"} tests/proximo.c -o /tmp/nuvio-proximo-tests
/tmp/nuvio-proximo-tests
