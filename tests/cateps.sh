#!/bin/bash
# Episode ranges against the growing catalog.
#
#   bash tests/cateps.sh
#
# Only src/catalog.c, like tests/catfileira.sh: the rule is about indexes and doesn't
# depend on SDL, the network or discovery.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# cateps.c includes the whole discovery.c (for the TMDB enrichment, pure),
# so the link needs the same set as tests/colfileiras.sh plus the
# real catalog.c — which is the object of the original test.
cc tests/stubs_modules.c tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalog.c src/cw_order.c src/pure.c tests/cateps.c src/cat_quota.c \
  src/js.c src/collections.c src/net_url.c src/cat_order.c \
  -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -o /tmp/nuvio-cateps-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-cateps-tests
