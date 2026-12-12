#!/bin/bash
# Captures of the TITLE PAGE with the two new sections (audience and quotes), as
# PNG, with no network and no interaction. Not in the suite (test-all.sh skips
# *_shot.sh): needs a GL window and a human eye to judge.
#
#   bash tests/detail_sections_shot.sh /tmp/nuvio-detsec
#
# Compiles everything EXCEPT src/main.c and src/detail.c, which the capture
# includes — it needs the focus, the level and the scroll, which are static in
# detail.c, and it intercepts extras.h by #define so as not to depend on any
# network.
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER: the capture WRITES the serieaud and
# seriefrases cache, and the program itself refuses to run if dados_dir() isn't
# it.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-detsec-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/detail.c) continue;; esac
  sources+=("$source")
done

cc "${sources[@]}" tests/detail_sections_shot.c -Isrc -o /tmp/nuvio-detsec-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-detsec-shot "$@"
