#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Links only the exercised logic, without initializing SDL/AppKit or video.
# Besides being fast, it allows ASAN on macOS beta without the SDL loader dialog.
#
# src/rows.c IS ON THE LIST because home_layout.c calls sincronizarFileiras,
# which started querying fil_unir/fil_limite when the local row choice
# was born. The list is written by hand, so it doesn't keep up on its own: the test
# stopped linking ("_fil_unir referenced from _sincronizarFileiras") and the
# script died before running a single case.
cc tests/stubs_modules.c tests/stubs_ui.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/progress.c src/pure.c src/jsw.c src/focus.c src/settings.c src/collections.c src/js.c src/cat_order.c src/rows.c src/hero_art.c tests/home_tex_double.c src/cw_order.c tests/home_layout.c \
  -Isrc -o /tmp/nuvio-home-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-home-tests
