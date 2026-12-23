#!/bin/bash
# The field typed with the TV's own keyboard, letter by letter and by voice.
#   bash tests/field.sh
set -eu
cd "$(dirname "$0")/.."
bin="$(mktemp "${TMPDIR:-/tmp}/nuvio-field.XXXXXX")"
trap 'rm -f "$bin"' EXIT
cc tests/field.c src/field.c -Isrc -o "$bin" -Wall -Wextra \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib -lSDL2
"$bin"
