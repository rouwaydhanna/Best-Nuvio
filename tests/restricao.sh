#!/bin/bash
# Age-rating limit per profile: parsing and blocking.
#   bash tests/restricao.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/restricao.c src/restricao.c -o "$BIN"
"$BIN"
