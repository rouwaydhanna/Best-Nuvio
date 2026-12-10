#!/bin/bash
# Catalog disk cache: where it is written and whose it is.
#
#   bash tests/catcache.sh
#
# Only src/catalogo.c: the cache doesn't depend on SDL, network or discovery,
# and linking the whole app here would only make the test slow and fragile
# (same reason as tests/catordem.sh). The writable folder, the logged-in user
# and the active profile come in through doubles in tests/catcache.c — they
# are test INPUTS, not environment.
#
# TO RUN AGAINST THE VERSION BEFORE THE FIX (git stash), add
# -DNV_CACHE_SEM_APAGAR: cat_apagar_cache didn't exist there yet and without
# it the test would fail at link time instead of at the assertion, which is
# what matters.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} ${NUVIO_CFLAGS:-} src/catalogo.c src/puros.c tests/catcache.c \
  -Isrc -o /tmp/nuvio-catcache-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-catcache-tests
