#!/bin/bash
# The sealed envelope of the setup's copy (seal.c), against published examples. See tests/seal.c.
#
#   bash tests/seal.sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-seal-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/seal.c tests/seal.c -o "$tmp/seal"
"$tmp/seal"
