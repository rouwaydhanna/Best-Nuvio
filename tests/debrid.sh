#!/bin/bash
# src/redeurl.c comes in here and src/rede.c does NOT: tests/debrid.c fakes the
# transport (rede_postar_st / rede_baixar_st), so linking the whole rede.c would
# give a duplicate symbol. redeurl.c is just the log's credential redaction,
# with no network at all — and the test exercises the real one instead of a stub
# that hides nothing.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/puros.c -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-deprecated-declarations \
  src/debrid.c src/stream_parse.c src/js.c src/redeurl.c tests/debrid.c -o /tmp/nuvio-debrid-tests
/tmp/nuvio-debrid-tests
