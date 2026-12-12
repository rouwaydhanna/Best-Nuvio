#!/bin/bash
# needs: net
# Needs network: talks to api.graphql.imdb.com.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 src/trailer_imdb.c src/net.c src/net_url.c src/js.c tests/trailer_imdb.c -L/opt/homebrew/lib -lSDL2 -lcurl -lpthread -o /tmp/nuvio-trailerimdb-tests
/tmp/nuvio-trailerimdb-tests "${1:-tt2012616}"
