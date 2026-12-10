#!/bin/bash
# The hero draws the art of the focused title, not the previous one (issue #118).
# See tests/heroidentidade_home.c.
set -eu
cd "$(dirname "$0")/.."
cc tests/stubs_modulos.c tests/engine_adapter_stubs.c src/catalogo.c src/progresso.c src/puros.c src/jsw.c src/focus.c src/ajustes.c src/colecoes.c src/js.c src/catordem.c src/fileiras.c src/artehero.c src/cwordem.c tests/heroidentidade_home.c \
  -Isrc -o /tmp/nuvio-heroidentidade -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-heroidentidade
