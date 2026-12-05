#!/bin/bash
# Watch party follower: code normalisation, expected position, correction
# rule and snapshot parsing.
#   bash tests/festa.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror -DFESTA_SO_NUCLEO tests/festa.c src/festa.c src/js.c src/jsw.c -o "$BIN"
"$BIN"
