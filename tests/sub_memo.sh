#!/bin/bash
# Subtitle timing remembered per title.
#   bash tests/sub_memo.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/sub_memo.c src/sub_memo.c -o "$BIN" -lm
"$BIN"
