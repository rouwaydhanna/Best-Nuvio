#!/bin/bash
# OpenSubtitles movie hash used to ask subtitle addons for exact matches.
#   bash tests/osdbhash.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -Wall -Wextra -Werror -DOSDB_SO_NUCLEO tests/osdbhash.c src/osdbhash.c -o "$BIN"
"$BIN"
