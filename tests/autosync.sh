#!/bin/bash
# Automatic subtitle sync: the offset search on synthetic cues.
#   bash tests/autosync.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror -DAUTOSYNC_SO_NUCLEO tests/autosync.c src/autosync.c -o "$BIN" -lm
"$BIN"
