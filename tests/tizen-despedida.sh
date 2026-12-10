#!/bin/bash
# precisa: emcc
# Issue #120: live-session mark and farewell on Tizen (dados.c in WASM, real IDBFS,
# headless Chrome). See tests/tizen-despedida.cjs.
set -eu
cd "$(dirname "$0")/.."
EMSDK_DIR="${EMSDK_DIR:-$HOME/emsdk}"
source "$EMSDK_DIR/emsdk_env.sh" >/dev/null 2>&1
node tests/tizen-despedida.cjs
