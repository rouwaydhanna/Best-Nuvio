#!/bin/bash
# Art fallback via TMDB. No network: the test replaces rede_baixar and the key.
#
#   bash tests/art_fallback.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/art_fallback.c src/art_sources.c src/js.c tests/art_fallback.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-artereserva-tests -O1 -g -Wno-macro-redefined \
  -Wall -Wextra -Wno-deprecated-declarations
/tmp/nuvio-artereserva-tests
