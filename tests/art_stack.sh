#!/bin/bash
# Which way the big picture comes in. See tests/art_stack.c. No network.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-deprecated-declarations \
  tests/art_stack.c -o /tmp/nuvio-art-stack -lm
/tmp/nuvio-art-stack
