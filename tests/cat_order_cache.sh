#!/bin/bash
# Local persistence of the remote order across update/boot, profile and logout.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} src/cat_order.c src/cat_order_cache.c src/js.c tests/cat_order_cache.c \
  -Isrc -o /tmp/nuvio-catordemcache-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-catordemcache-tests
