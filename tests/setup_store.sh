#!/bin/bash
# The copy of the setup in the TV's own database, from the app's service. See
# tests/setup_store.cjs.
#
#   bash tests/setup_store.sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-store-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
NODE_PATH=tests/webos DB8_FILE="$tmp/db" node tests/setup_store.cjs
