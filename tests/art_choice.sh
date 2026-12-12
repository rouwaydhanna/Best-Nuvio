#!/bin/bash
# Hand-picked art (#142): table, per-profile disk, logout and the
# precedence over hero_art.c's automatic policy. No SDL and no network.
#
# Runs TWICE, like tests/hero_art.sh: the second with hero_art.c compiled
# with -D__EMSCRIPTEN__, where high quality never asks for an `original` background (OOM
# of log 1450) — the hand-picked choice must obey the same rule. Only
# hero_art.c (and the test): data.c in that branch pulls in emscripten.h.
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to
# run if dados_dir() is not it.
#
#   bash tests/art_choice.sh
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-arteesc.XXXXXX)
export NUVIO_DADOS
obj=$(mktemp -d /tmp/nuvio-arteesc-obj.XXXXXX)
trap 'rm -rf "$NUVIO_DADOS" "$obj"' EXIT

flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
common=(-Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -O1 -g
       -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined)
for target in lg tizen; do
  def=()
  if [ "$target" = tizen ]; then def=(-D__EMSCRIPTEN__); fi
  cc ${flags[@]+"${flags[@]}"} ${def[@]+"${def[@]}"} "${common[@]}" -c src/hero_art.c -o "$obj/hero-$target.o"
  cc ${flags[@]+"${flags[@]}"} ${def[@]+"${def[@]}"} "${common[@]}" -c tests/art_choice.c -o "$obj/teste-$target.o"
  cc ${flags[@]+"${flags[@]}"} "${common[@]}" src/art_choice.c src/data.c \
    "$obj/hero-$target.o" "$obj/teste-$target.o" -o "$obj/arteesc-$target"
  find "$NUVIO_DADOS" -mindepth 1 -delete
  echo "== $target"
  "$obj/arteesc-$target"
done
