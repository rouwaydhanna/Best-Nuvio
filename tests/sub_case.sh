#!/bin/bash
# Subtitles in ALL CAPS are shown as people write (src/sub_case.c), and others stay as they are.
#   bash tests/sub_case.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -w -g -fsanitize=address,undefined tests/sub_case.c src/sub_case.c src/subtitle.c -o "$BIN" -lm -lpthread
"$BIN" && echo "ok sub_case"
