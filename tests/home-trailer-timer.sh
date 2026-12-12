#!/bin/bash
# needs: emcc
set -eu
cd "$(dirname "$0")/.."
EMSDK="${EMSDK:-$HOME/emsdk/upstream/emscripten}"
PATH="$EMSDK:$PATH" emcc -O0 -std=c99 -D__EMSCRIPTEN__ \
  -I/opt/homebrew/include -Isrc \
  -ffunction-sections -fdata-sections \
  src/cw_order.c tests/home-trailer-timer.c src/trailer_source.c -Wl,--gc-sections \
  -o /tmp/nuvio-home-trailer-timer.js
node /tmp/nuvio-home-trailer-timer.js
