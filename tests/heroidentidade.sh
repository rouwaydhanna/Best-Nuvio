#!/bin/bash
# The hero draws the art of the focused title, not the previous one (issue #118).
# See tests/heroidentidade_home.c.
set -eu
cd "$(dirname "$0")/.."
cc tests/stubs_modules.c tests/engine_adapter_stubs.c src/catalog.c src/progress.c src/pure.c src/jsw.c src/focus.c src/settings.c src/collections.c src/js.c src/cat_order.c src/rows.c src/hero_art.c src/cw_order.c tests/heroidentidade_home.c \
  -Isrc -o /tmp/nuvio-heroidentidade -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-heroidentidade
