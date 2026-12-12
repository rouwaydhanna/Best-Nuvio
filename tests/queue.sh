#!/bin/bash
# Watch queue per profile.
#   bash tests/queue.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/queue.c src/queue.c -o "$BIN"
"$BIN"
