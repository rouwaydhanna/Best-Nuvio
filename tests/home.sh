#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Links only the exercised logic, without initializing SDL/AppKit or video.
# Besides being fast, it allows ASAN on macOS beta without the SDL loader dialog.
#
# src/fileiras.c GOES IN THE LIST because home_layout.c calls sincronizarFileiras,
# which started querying fil_unir/fil_limite when the local choice of rows
# was born. The list is written by hand, so it does not keep up by itself: the test
# stopped linking ("_fil_unir referenced from _sincronizarFileiras") and the
# script died before running a single case.
cc ${flags[@]+"${flags[@]}"} src/catalogo.c src/progresso.c src/focus.c src/ajustes.c src/colecoes.c src/js.c src/catordem.c src/fileiras.c src/artehero.c tests/home_tex_duble.c src/cwordem.c tests/home_layout.c \
  -Isrc -o /tmp/nuvio-home-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-home-tests
