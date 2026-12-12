#!/bin/bash
# #123: series trailers on the detail screen (TMDB sheet with videos en/null, pt-BR).
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -DNUVIO_TRAILER_TEST -Isrc \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -ffunction-sections -fdata-sections \
  src/extras.c src/js.c src/net.c src/net_url.c tests/trailer-series.c \
  -L/opt/homebrew/lib -lSDL2 -lcurl -lpthread -Wl,-dead_strip \
  -o /tmp/nuvio-trailer-serie-tests
/tmp/nuvio-trailer-serie-tests
