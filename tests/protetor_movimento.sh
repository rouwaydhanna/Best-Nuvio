#!/bin/bash
# Screensaver zoom/pan frame by frame: covers the screen, no jumps, constant
# speed. See tests/protetor_movimento.c.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/protetor_movimento.c src/protetor_kb.c -Isrc -lm -o "$BIN"
"$BIN"
