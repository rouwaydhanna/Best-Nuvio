#!/bin/bash
# Captures of the 1.1 what's-new card as BMP, no interaction and no network.
#
#   bash tests/novidades11_shot.sh /tmp/nuvio-n11
#
# It is not in the suite (tools/testa-tudo.sh skips *_shot.sh): it needs a GL window
# and a human eye to judge.
#
# NUVIO_DADOS points to a temporary folder and the .c ABORTS if dados_dir() is not
# exactly it — closing the card WRITES novidades-11.txt, and a test in this
# repository has already overwritten the owner's real data.
#
# DRAFT TRANSLATION TABLE. The new keys are not yet in
# src/idioma_tab.h (they are delivered separately for the owner to merge), so the
# -en captures would come out in Portuguese and prove nothing about the English.
#
# WITH NUVIO_TAB the WHOLE src/ tree is copied to a temporary folder and only
# there is idioma_tab.h swapped. This cannot be solved with -I: idioma.c asks for
# #include "idioma_tab.h" between QUOTES, and an include between quotes looks first in
# the folder of the including file itself — src/ would always beat the -I folder, and
# the -en capture would come out in Portuguese saying everything was fine. That is what
# happened in the first round. The repository's file is never touched.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-n11-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados da captura em $NUVIO_DADOS"

dirSrc=src
if [ -n "${NUVIO_TAB:-}" ]; then
  dirSrc=$(mktemp -d /tmp/nuvio-n11-src.XXXXXX)
  trap 'rm -rf "$NUVIO_DADOS" "$dirSrc"' EXIT
  cp src/*.c src/*.h "$dirSrc"/
  cp "$NUVIO_TAB" "$dirSrc/idioma_tab.h"
  echo "tabela de traducao de rascunho: $NUVIO_TAB (arvore em $dirSrc)"
fi

sources=()
for source in "$dirSrc"/*.c; do
  case "$source" in */main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/novidades11_shot.c -I"$dirSrc" \
  -o /tmp/nuvio-n11-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-n11-shot "$@"
