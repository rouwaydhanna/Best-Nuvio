#!/bin/bash
# Screensaver zoom/pan frame by frame: covers the screen, no jumps, constant
# speed. See tests/screensaver_movement.c.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/screensaver_movement.c src/screensaver_kb.c -Isrc -lm -o "$BIN"
"$BIN"
