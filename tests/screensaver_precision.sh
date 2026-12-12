#!/bin/bash
# Screensaver zoom at the TV GPU's precision: fp16 texture coordinates shake,
# highp ones are smooth (tests/screensaver_precision.c), and GFX_SNAP — the
# screensaver's shader — must keep its coordinate in highp.
set -euo pipefail
cd "$(dirname "$0")/.."
grep -q '"  NV_HP vec2 uv = (uPar.y > 0.5)' src/gfx.c || {
  echo "FAILED: GFX_SNAP lost the uv in highp (src/gfx.c)"; exit 1; }
grep -q '"precision highp float;\\n"' src/gfx.c || {
  echo "FAILED: the vertex shader lost the positions in highp (src/gfx.c)"; exit 1; }
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -O1 -Wall -Wextra -Werror tests/screensaver_precision.c src/screensaver_kb.c -Isrc -lm -o "$BIN"
"$BIN"
