#!/bin/bash
# The original language of a title: who is asked, what is kept (src/orig_lang.c).
#   bash tests/orig_lang.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Isrc tests/orig_lang.c src/js.c -lpthread -o "$BIN"
"$BIN"
