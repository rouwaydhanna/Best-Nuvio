#!/bin/bash
# The page that takes a long text from a phone (src/phone_link.c), asked with
# plain sockets the way browsers do: in pieces, twice at once, and saying nothing.
#   bash tests/phone_link.sh
set -eu
cd "$(dirname "$0")/.."
bin="$(mktemp "${TMPDIR:-/tmp}/nuvio-phone.XXXXXX")"
trap 'rm -f "$bin"' EXIT
cc tests/phone_link.c src/phone_link.c -Isrc -o "$bin" -Wall -Wextra -g -lpthread \
  $([ "$(uname)" = Linux ] && echo "-fsanitize=address,undefined")
"$bin"
