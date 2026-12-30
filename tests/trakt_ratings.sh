#!/bin/bash
# The ratings on Trakt, read and given (trakt_ratings.c). See tests/trakt_ratings.c. No network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-ratings-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/trakt_ratings.c src/js.c tests/trakt_ratings.c -o "$tmp/ratings" -lpthread
"$tmp/ratings"
