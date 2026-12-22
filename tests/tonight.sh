#!/bin/bash
# The "Tonight" row (2.0): what gets in, in which order and with which reason.
# See tests/tonight.c.
set -eu
cd "$(dirname "$0")/.."
cc -Wall -Wextra -g -O1 tests/tonight.c src/tonight.c -Isrc $(sdl2-config --cflags --libs 2>/dev/null || echo "-I/opt/homebrew/include -L/opt/homebrew/lib -lSDL2") \
  -o /tmp/nuvio-tonight-test
/tmp/nuvio-tonight-test
