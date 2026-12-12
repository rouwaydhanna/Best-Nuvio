#!/bin/bash
# Colored source badges and the seeders parser. See tests/source_badges.c.
#   bash tests/source_badges.sh
set -eu
cd "$(dirname "$0")/.."
strip=-Wl,-dead_strip
[ "$(uname)" = Linux ] && strip=-Wl,--gc-sections
cc tests/source_badges.c -Isrc -o /tmp/nuvio-fonteselos -O1 -g -ffunction-sections -fdata-sections "$strip" \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -I/usr/include/SDL2 \
  -Wno-deprecated-declarations -Wno-unknown-warning-option -Wno-macro-redefined
/tmp/nuvio-fonteselos
