#!/bin/bash
# needs: net
# Needs network: talks to tv.apple.com.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 src/trailer_apple.c src/net.c src/net_url.c src/js.c tests/trailer_apple.c -L/opt/homebrew/lib -lSDL2 -lcurl -lpthread -o /tmp/nuvio-trailerapple-tests
/tmp/nuvio-trailerapple-tests
