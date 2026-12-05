#!/bin/bash
# "Remove from Continue watching" takes effect AT ONCE and doesn't come back
# with the stale remote.
#
#   bash tests/cwremover.sh
#
# Two binaries, because descoberta.c and home.c don't fit in the same #include:
#   tests/cwremover.c      — published row, redo with the fake "Trakt"
#                            (older paused_at stays out, newer comes back),
#                            in-flight publication, reassembly without network;
#   tests/cwremover_home.c — the HOME reassembles in the same frame (the 1.4
#                            short guard in sincronizarFileiras).
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/catalogo.c src/progresso.c src/cwordem.c tests/cwremover.c src/cotacat.c \
  src/js.c src/colecoes.c src/redeurl.c src/catordem.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-cwremover-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined -Wno-unused-function
/tmp/nuvio-cwremover-tests
cc ${flags[@]+"${flags[@]}"} src/catalogo.c src/progresso.c src/focus.c src/ajustes.c src/colecoes.c src/js.c src/catordem.c src/fileiras.c src/artehero.c src/cwordem.c tests/cwremover_home.c \
  -Isrc -o /tmp/nuvio-cwremover-home-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-cwremover-home-tests
