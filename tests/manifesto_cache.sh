#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -ffunction-sections -fdata-sections -Wl,-dead_strip \
       -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
       -Wno-deprecated-declarations -Wno-macro-redefined)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# ONLY descoberta.c: the two public functions under test (desc_manifesto_cache_*)
# do not call network, addons.c, SDL, ajustes, fileiras, colecoes, trakt or
# cloud — only the file's own static lock and table. -dead_strip with
# per-function sections discards the rest this test does not reach, so none of
# those modules needs a stub (same recipe as tests/homepos.sh).
cc "${flags[@]}" src/descoberta.c src/cwordem.c tests/manifesto_cache.c \
  -o /tmp/nuvio-manifesto-cache-tests
/tmp/nuvio-manifesto-cache-tests
