#!/bin/bash
# The GIF of the focused collection poster: GIF cover as a source, reason for not
# animating, sanitized URL and focus change (#141). See tests/gifcolecao.c.
#
#   bash tests/gifcolecao.sh
#   SANITIZE=1 bash tests/gifcolecao.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/gifcolecao.c src/gif.c tests/gifcolecao.c \
  -Isrc -o /tmp/nuvio-gifcolecao-tests -O1 -g -pthread \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-gifcolecao-tests
