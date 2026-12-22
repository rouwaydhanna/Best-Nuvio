#!/bin/bash
# Is a title out, and since when (src/release.c).
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
cc -Isrc tests/release.c src/release.c -o "$out/t" -Wall -Wextra
"$out/t"
