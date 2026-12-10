#!/bin/bash
# End of row (issue #65): the focus reaches the last column and keeps receiving
# arrows, with concurrent republication of the catalog. See tests/fimfileira.c.
#
# NO SANITIZE BY DEFAULT, and not out of laziness: with -fsanitize=address this
# binary hangs BEFORE main(), in a dyld initializer (measured with `sample` on
# 18/09: stack in dyld4::runInitializers with an ASan thread open). It isn't the
# app — the same binary without ASan runs and passes. SANITIZE=1 is still
# accepted for whoever wants to investigate dyld.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/stubs_modulos.c tests/stubs_ui.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalogo.c src/progresso.c src/puros.c src/jsw.c src/focus.c src/ajustes.c src/colecoes.c src/js.c src/catordem.c src/fileiras.c src/artehero.c src/cwordem.c tests/fimfileira.c \
  -Isrc -o /tmp/nuvio-fimfileira-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-fimfileira-tests "$@"
