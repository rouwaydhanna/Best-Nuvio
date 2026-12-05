#!/bin/bash
# Captures of the "Trocar arte" screen (#142) over the title page, in PNG, without
# network. Not part of the suite (testa-tudo.sh skips *_shot.sh): needs a GL
# window and a human eye — but the flow asserts (open via the circular, preview,
# OK saves, Automatico erases, Back does not save) bring the capture down if
# they fail.
#
#   bash tests/trocaarte_shot.sh /tmp/nuvio-trocaarte
#
# Compiles everything EXCEPT src/main.c and src/detail.c, which the capture
# includes (it needs nivel, botao and arteDe, which are static in detail.c).
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER: the capture WRITES the choice, and
# the program itself refuses to run if dados_dir() is not it.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-trocaarte-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/detail.c) continue;; esac
  sources+=("$source")
done

cc "${sources[@]}" tests/trocaarte_shot.c -Isrc -o /tmp/nuvio-trocaarte-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-trocaarte-shot "$@"
