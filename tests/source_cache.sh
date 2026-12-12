#!/bin/bash
# Per-channel source cache and prefetch of the guide's neighbors (src/source_cache.c).
#
#   bash tests/source_cache.sh
#
# Only tests/source_cache.c, which INCLUDES src/source_cache.c (the texfila.sh template): the
# cache does not depend on SDL beyond the Uint32 type, and the network, the main search and the
# player come in as stubs — they are INPUTS to the prefetch, and the test controls them. The
# clock is also the test's (FC_AGORA), so expiry is measured without sleeping.
# Linking the whole app here would make addons_consultar actually hit the network.
set -eu
cd "$(dirname "$0")/.."
flags=()
# SANITIZE=1 is address+undefined; SANITIZE=thread is TSan (clang does not accept the
# two together), and it is the one worth running here: the cache is read from three threads.
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
if [ "${SANITIZE:-0}" = thread ]; then flags+=(-fsanitize=thread -fno-omit-frame-pointer); fi
cc ${flags[@]+"${flags[@]}"} ${NUVIO_CFLAGS:-} tests/source_cache.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-fontecache-tests -O1 -g -Wall -Wextra -lpthread \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-fontecache-tests
