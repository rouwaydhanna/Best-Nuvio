#!/bin/bash
# Age-rating limit per profile: parsing and blocking.
#   bash tests/restriction.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror tests/restriction.c src/restriction.c -o "$BIN"
"$BIN"
