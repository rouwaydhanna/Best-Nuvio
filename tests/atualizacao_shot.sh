#!/bin/bash
# Update card in the four states, as BMP. Not part of the suite
# (tools/testa-tudo.sh skips *_shot.sh): it needs a GL window and a human eye.
#
#   bash tests/atualizacao_shot.sh /tmp/nuvio-update
#
# NV_AT_INSTALA=1 stages the TV WITH Homebrew Channel, which is the branch with buttons
# and progress bar. No product build defines this macro.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-update-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/atualizacao.c) continue;; esac
  sources+=("$source")
done
# tools/env.sh injects -DNV_VERSAO from appinfo.json: without it the line
# "Voce esta na X" comes out as "dev", which is not what the TV shows.
ENV_D=$(tools/env.sh)
eval cc "${sources[@]}" tests/atualizacao_shot.c -Isrc -o /tmp/nuvio-update-shot \
  -O1 -g -DNV_AT_INSTALA=1 "$ENV_D" \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-update-shot "$@"
