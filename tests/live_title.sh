#!/bin/bash
# "From the start" on live TV: which of TMDB's and Cinemeta's answers is the program. No network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-title-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/live_title.c src/live_names.c src/js.c tests/live_title.c -lpthread -o "$tmp/t"
"$tmp/t"
