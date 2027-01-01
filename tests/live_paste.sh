#!/bin/bash
# What somebody pastes to add channels (live_paste.c): links, logins, portals. No network.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-live-paste-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc src/live_paste.c tests/live_paste.c -o "$tmp/t"
"$tmp/t"
