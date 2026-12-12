#!/bin/bash
# needs: node10
# LEGACY_NODE must be a Node WITHOUT globalThis (Node 10.x, V8 6.8 ~ Chrome 68/69),
# e.g. a wrapper around: docker run --rm -v "$PWD":"$PWD" -w "$PWD" node:10.24.1-alpine node "$@"
# An old engine is intentional: Tizen 5.5 is Chromium M69 and globalThis is M71.
# Input: the glue built by tools/tizen.sh (default build/tizen/index.js).
set -euo pipefail
cd "$(dirname "$0")/.."
: "${LEGACY_NODE:?Set LEGACY_NODE to a Node 10 executable}"
GLUE="${1:-build/tizen/index.js}"
OUT=build/tizen-globalthis-test
RUNNER=tests/tizen-globalthis-runner.cjs
mkdir -p "$OUT"

# sem = glue without the polyfill (drops line 1 if it is the polyfill); com = polyfill + sem.
if head -n 1 "$GLUE" | grep -q 'nuvio:globalThis'; then
  tail -n +2 "$GLUE" > "$OUT/sem.js"
else
  cp "$GLUE" "$OUT/sem.js"
fi
cat tools/tizen-globalthis.js "$OUT/sem.js" > "$OUT/com.js"

for mode in pagina worker; do
  if "$LEGACY_NODE" "$RUNNER" "$OUT/sem.js" "$mode" > "$OUT/sem-$mode.log" 2>&1; then
    echo "FAIL: without polyfill passed as $mode; does the engine have globalThis?" >&2
    cat "$OUT/sem-$mode.log" >&2
    exit 1
  fi
  grep -q 'ReferenceError: globalThis is not defined' "$OUT/sem-$mode.log"
  echo "sem polyfill, $mode: $(cat "$OUT/sem-$mode.log")"

  # Control: the same file on an engine with globalThis does not give this error.
  node "$RUNNER" "$OUT/sem.js" "$mode" --moderno > "$OUT/moderno-$mode.log" 2>&1
  echo "sem polyfill, $mode, node $(node -v): $(cat "$OUT/moderno-$mode.log")"

  "$LEGACY_NODE" "$RUNNER" "$OUT/com.js" "$mode" > "$OUT/com-$mode.log" 2>&1 || {
    cat "$OUT/com-$mode.log" >&2; exit 1; }
  echo "com polyfill, $mode: $(cat "$OUT/com-$mode.log")"
done

# The real artifact must carry the polyfill (tools/tizen.sh).
if ! head -n 1 "$GLUE" | grep -q 'nuvio:globalThis'; then
  echo "FAIL: $GLUE doesn't start with the polyfill; run tools/tizen.sh" >&2
  exit 1
fi
echo 'PASS: without polyfill dies on line 6 (page and worker); with polyfill it evaluates'
