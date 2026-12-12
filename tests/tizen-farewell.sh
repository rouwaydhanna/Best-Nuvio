#!/bin/bash
# needs: emcc
# Issue #120: live-session mark and farewell on Tizen (data.c in WASM, real IDBFS,
# headless Chrome). See tests/tizen-farewell.cjs.
set -eu
cd "$(dirname "$0")/.."
EMSDK_DIR="${EMSDK_DIR:-$HOME/emsdk}"
source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1
node tests/tizen-farewell.cjs
