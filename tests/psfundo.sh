#!/bin/bash
# Background-art list for the profile selection screen (issue #90). It does NOT
# need network, SDL or disk: the catalog comes in memory via cat_definir_tudo
# and the identity doubles live in tests/psfundo.c (same reason as
# tests/catcache.sh).
#
#   bash tests/psfundo.sh
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/psfundo.c src/catalogo.c src/puros.c src/artehero.c \
  tests/psfundo.c \
  -Isrc -o /tmp/nuvio-psfundo-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-psfundo-tests
