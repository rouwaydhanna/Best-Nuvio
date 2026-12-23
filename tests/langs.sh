#!/bin/bash
# Languages of tracks: names, matching, the preference in effect, and what turns
# on by itself (src/langs.c).
#   bash tests/langs.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Isrc tests/langs.c src/langs.c -o "$BIN"
"$BIN"
