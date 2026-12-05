#!/bin/bash
# Hand-picked art (#142): table, per-profile disk, logout and the
# precedence over artehero.c's automatic policy. No SDL and no network.
#
# Runs TWICE, like tests/artehero.sh: the second with artehero.c compiled
# with -D__EMSCRIPTEN__, where high quality never asks for an `original` background (OOM
# of log 1450) — the hand-picked choice must obey the same rule. Only
# artehero.c (and the test): dados.c in that branch pulls in emscripten.h.
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to
# run if dados_dir() is not it.
#
#   bash tests/arteescolha.sh
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-arteesc.XXXXXX)
export NUVIO_DADOS
obj=$(mktemp -d /tmp/nuvio-arteesc-obj.XXXXXX)
trap 'rm -rf "$NUVIO_DADOS" "$obj"' EXIT

flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
comum=(-Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -O1 -g
       -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined)
for alvo in lg tizen; do
  def=()
  if [ "$alvo" = tizen ]; then def=(-D__EMSCRIPTEN__); fi
  cc ${flags[@]+"${flags[@]}"} ${def[@]+"${def[@]}"} "${comum[@]}" -c src/artehero.c -o "$obj/hero-$alvo.o"
  cc ${flags[@]+"${flags[@]}"} ${def[@]+"${def[@]}"} "${comum[@]}" -c tests/arteescolha.c -o "$obj/teste-$alvo.o"
  cc ${flags[@]+"${flags[@]}"} "${comum[@]}" src/arteescolha.c src/dados.c \
    "$obj/hero-$alvo.o" "$obj/teste-$alvo.o" -o "$obj/arteesc-$alvo"
  find "$NUVIO_DADOS" -mindepth 1 -delete
  echo "== $alvo"
  "$obj/arteesc-$alvo"
done
