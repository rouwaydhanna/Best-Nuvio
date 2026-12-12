#!/bin/bash
# Sleep timer and "Still watching?" counter.
#   bash tests/sleep.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/sleep.c src/sleep.c -I/usr/include/SDL2 $(pkg-config --cflags sdl2 2>/dev/null) -o "$BIN"
"$BIN"
