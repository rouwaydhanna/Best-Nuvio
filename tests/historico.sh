#!/bin/bash
# Trakt watch history parser (historico.c) used by the Schedule screen.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/usr/include/SDL2 -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -Wno-deprecated-declarations -Wno-macro-redefined \
  src/historico.c src/js.c tests/historico.c \
  -o /tmp/nuvio-historico-tests -lpthread
/tmp/nuvio-historico-tests
