#!/bin/bash
# The shows one has given up on (dropped.c), here and on Trakt. See tests/dropped.c. No network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-dropped-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Dtime=clockOfTest -Isrc src/dropped.c src/js.c tests/dropped.c -o "$tmp/dropped" -lpthread
"$tmp/dropped"
