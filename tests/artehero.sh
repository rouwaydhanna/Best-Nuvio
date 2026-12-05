#!/bin/bash
# FULL-SCREEN art policy. No SDL, no network and no disk: artehero.c only
# looks at the url the catalog stores and returns another string.
#
# Runs TWICE: the second with -D__EMSCRIPTEN__, which is the Samsung branch in
# fundoOriginal() — there no source may ask for an `original` background (OOM of
# log 1450), and only compiling the branch proves it.
#
#   bash tests/artehero.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/artehero.c tests/artehero.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-artehero-tests -O1 -g \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-artehero-tests
cc ${flags[@]+"${flags[@]}"} -D__EMSCRIPTEN__ src/artehero.c tests/artehero.c \
  -Isrc -o /tmp/nuvio-artehero-tests-tizen -O1 -g \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-artehero-tests-tizen
