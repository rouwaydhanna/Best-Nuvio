#!/bin/bash
# Sleep timer and "Still watching?" counter.
#   bash tests/sono.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/sono.c src/sono.c -I/usr/include/SDL2 $(pkg-config --cflags sdl2 2>/dev/null) -o "$BIN"
"$BIN"
