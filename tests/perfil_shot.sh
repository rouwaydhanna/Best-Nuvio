#!/bin/bash
# Captures of the "Perfil e Stats" screen, as BMP, no network and no Trakt account.
# It is NOT in the suite: it needs a GL window and a human eye to judge — same
# rule as tests/ajustes_shot.sh and tests/perfilsel.sh --capturas.
#
#   bash tests/perfil_shot.sh [prefix]      (default: /tmp/nuvio-perfil)
set -eu
cd "$(dirname "$0")/.."
fontes=()
for f in src/*.c; do [ "$f" != src/main.c ] && fontes+=("$f"); done
cc "${fontes[@]}" tests/perfil_shot.c -Isrc -o /tmp/nuvio-perfil-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined

# DISPOSABLE FOLDER. NUVIO_DADOS is the only variable that dados_iniciar()
# respects; NUVIO_TESTE_DIR is what the binary checks before drawing. Without
# both it refuses to run, and that is on purpose: a graphical test once erased the
# ~/.nuvio of whoever ran it.
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
NUVIO_DADOS="$D" NUVIO_TESTE_DIR="$D" /tmp/nuvio-perfil-shot "${1:-/tmp/nuvio-perfil}"
