#!/bin/bash
# Home row order coming from the account. Does NOT need network: the test feeds
# the reader the responses the server sends, transcribed from the Annex C1
# contract (PLANO-PORT-WEBAPP.md).
#
#   bash tests/cat_order.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Only cat_order.c and js.c: the reader doesn't depend on SDL, network or
# discovery, and linking the whole app here would only make the test slow and
# fragile.
cc ${flags[@]+"${flags[@]}"} src/cat_order.c src/js.c tests/cat_order.c \
  -Isrc -o /tmp/nuvio-catordem-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-catordem-tests
