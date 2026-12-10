#!/bin/bash
# Row windows: removing an item without breaking the others (#22).
#
#   bash tests/catfileira.sh
#
# Only src/catalogo.c, like tests/catcache.sh: the rule is about indexes and
# doesn't depend on SDL, network or discovery.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalogo.c src/puros.c tests/catfileira.c \
  -Isrc -o /tmp/nuvio-catfileira-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-catfileira-tests
