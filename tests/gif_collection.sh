#!/bin/bash
# The GIF of the focused collection poster: GIF cover as a source, reason for not
# animating, sanitized URL and focus change (#141). See tests/gif_collection.c.
#
#   bash tests/gif_collection.sh
#   SANITIZE=1 bash tests/gif_collection.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/gif_collection.c src/gif.c tests/gif_collection.c \
  -Isrc -o /tmp/nuvio-gifcolecao-tests -O1 -g -pthread \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-gifcolecao-tests
