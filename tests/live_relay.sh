#!/bin/bash
# The playlists the TV trips over, handed to it short and plain (src/live_relay.c).
#   bash tests/live_relay.sh
set -eu
cd "$(dirname "$0")/.."
bin="$(mktemp "${TMPDIR:-/tmp}/nuvio-relay.XXXXXX")"
trap 'rm -f "$bin"' EXIT
cc -D_GNU_SOURCE tests/live_relay.c src/live_relay.c -Isrc -o "$bin" -Wall -Wextra -g -lpthread \
  $([ "$(uname)" = Linux ] && echo "-fsanitize=address,undefined")
"$bin"
