#!/bin/bash
# Subtitle timing remembered per title.
#   bash tests/legmemo.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/legmemo.c src/legmemo.c -o "$BIN" -lm
"$BIN"
