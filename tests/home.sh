#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Linka somente a lógica exercitada, sem inicializar SDL/AppKit nem vídeo.
# Além de ser rápido, permite ASAN no macOS beta sem o diálogo do loader SDL.
#
# src/rows.c ENTRA NA LISTA porque home_layout.c chama sincronizarFileiras,
# que passou a consultar fil_unir/fil_limite quando a escolha local de fileiras
# nasceu. A lista e escrita a mao, entao ela nao acompanha sozinha: o teste
# ficou sem linkar ("_fil_unir referenced from _sincronizarFileiras") e o
# script morria antes de rodar um caso sequer.
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/progress.c src/pure.c src/jsw.c src/focus.c src/settings.c src/collections.c src/js.c src/cat_order.c src/rows.c src/hero_art.c tests/home_tex_double.c src/cw_order.c tests/home_layout.c \
  -Isrc -o /tmp/nuvio-home-tests -O1 -g -ffunction-sections -fdata-sections \
  -Wl,-dead_strip -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-home-tests
