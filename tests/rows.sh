#!/bin/bash
# Home row order. No SDL, no network and no disk: rows.c only talks to
# dados_gravar/dados_ler, and the test replaces them with doubles.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# ${arr[@]+...}: macOS's bash 3.2 calls "${flags[@]}" unbound when the array is
# empty and set -u is on.
cc ${flags[@]+"${flags[@]}"} -DROW_TEST src/rows.c tests/rows.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-fileiras-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-fileiras-tests
