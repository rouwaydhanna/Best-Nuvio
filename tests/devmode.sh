#!/bin/bash
# LG's Developer Mode: extending it, the notice, and the token that must stay out of the
# log. See tests/devmode.c. Pretend LG, no network.
#
#   bash tests/devmode.sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-devmode-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/data"
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -I/usr/include/SDL2 \
  src/devmode.c src/data.c src/js.c tests/devmode.c -o "$tmp/devmode" $(sdl2-config --libs) -lm -lpthread
"$tmp/devmode" "$tmp/data" > "$tmp/log" || { cat "$tmp/log"; exit 1; }
if grep -q 0123456789abcdef "$tmp/log"; then echo "the token is in the log"; exit 1; fi
tail -1 "$tmp/log"
