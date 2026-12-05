#!/bin/bash
# TheIntroDB markers: reading the response.
#
#   bash tests/intro.sh
#
# Only src/intro.c and src/js.c — the reader does not depend on the network (the test
# payloads are real responses captured with curl) nor on SDL.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/intro.c src/js.c tests/intro.c \
  -Isrc -o /tmp/nuvio-intro-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-intro-tests
