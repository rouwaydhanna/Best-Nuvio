#!/bin/bash
# src/net_url.c comes in here and src/net.c does NOT: tests/debrid.c fakes the
# transport (rede_postar_st / rede_baixar_st), so linking the whole net.c would
# give a duplicate symbol. net_url.c is just the log's credential redaction,
# with no network at all — and the test exercises the real one instead of a stub
# that hides nothing.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/pure.c -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-deprecated-declarations \
  src/debrid.c src/stream_parse.c src/js.c src/net_url.c tests/debrid.c -o /tmp/nuvio-debrid-tests
/tmp/nuvio-debrid-tests
