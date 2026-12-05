#!/bin/bash
# The animated GIF detector (#29) and the native decoder with the decode
# thread (#84), offline.
#
#   bash tests/gif.sh
#   SANITIZE=1 bash tests/gif.sh
#
# Only src/gif.c: detector, decoder and thread do not depend on SDL, GL or
# network. Outside Emscripten gif_textura is a stub that returns 0, so there is no
# GL symbol to link.
#
# SANITIZE=1 is what gives value to the truncated-file and garbage-LZW cases: without
# ASan an out-of-bounds read would go unnoticed, which is exactly the defect
# those cases look for. The thread also runs clean under TSan
# (-fsanitize=thread), checked by hand.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/gif.c tests/gif.c \
  -Isrc -o /tmp/nuvio-gif-tests -O1 -g -pthread \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-gif-tests
