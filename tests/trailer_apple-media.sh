#!/bin/bash
# Without network: the choice of the media variant that Samsung delivers to the <video>.
set -eu
cd "$(dirname "$0")/.."
cc tests/stubs_modules.c tests/engine_adapter_stubs.c -O1 -g -Wall -Wno-unused-function -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 tests/trailer_apple-media.c src/js.c -L/opt/homebrew/lib -lSDL2 -lpthread -o /tmp/nuvio-trailerapple-midia
/tmp/nuvio-trailerapple-midia
