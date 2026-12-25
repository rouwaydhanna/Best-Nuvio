#!/bin/bash
# The order the screensaver shows titles in, played for weeks of short sessions:
# nothing comes back early, everything gets its turn. See tests/screensaver_mix.c.
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -O1 -Wall -Wextra -Werror tests/screensaver_mix.c src/screensaver_mix.c -Isrc -o "$BIN"
"$BIN"
