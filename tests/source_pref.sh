#!/bin/bash
# The remembered source: language signature, matching across episodes, disk and
# per-profile separation. Issues #56 and #57.
#
#   bash tests/source_pref.sh
#
# Compiles everything EXCEPT src/source_pref.c, which the test includes — normalizar(),
# tokenEm() and the term table are static, and the test also needs to force
# a cold start (same recipe as tests/update.sh and tests/recommend.sh).
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to
# run if dados_dir() is not it. Without this line it would write inside the
# ~/.nuvio of whoever runs it, over the real preferences, saved list and
# session.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-fontepref.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/source_pref.c) continue;; esac
  sources+=("$source")
done

flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi

cc ${flags[@]+"${flags[@]}"} "${sources[@]}" tests/source_pref.c -Isrc -o /tmp/nuvio-fontepref \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-fontepref "$@"
