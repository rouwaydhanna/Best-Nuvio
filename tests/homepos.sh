#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Separate test to keep focus in the session and restart at the first column.
#
# Same list of translation units as home.sh: home.c talks to catalog, progress,
# focus, ajustes, colecoes, catordem e fileiras.
cc tests/stubs_modules.c tests/stubs_ui.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/progress.c src/pure.c src/jsw.c src/focus.c src/settings.c src/collections.c src/js.c src/cat_order.c src/rows.c src/hero_art.c src/cw_order.c tests/homepos.c \
  -Isrc -o /tmp/nuvio-homepos-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-homepos-tests
