#!/bin/bash
# Choosing which channels of a list to keep (live_pick.c): what is ticked at first, the filters
# together, what the phone is told and what it may send. And the page for the phone is up to date.
set -eu
cd "$(dirname "$0")/.."
python3 tools/live-pick-page.py --check
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-pick-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/live_pick.c src/live_filter.c src/live_names.c src/live_once.c tests/live_pick.c -o "$tmp/t"
"$tmp/t"
