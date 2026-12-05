#!/bin/bash
# Watch queue per profile.
#   bash tests/fila.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/fila.c src/fila.c -o "$BIN"
"$BIN"
