#!/bin/bash
# precisa: emcc
# The browser decoder queue (src/webp.c + tools/decodificador.js)
# with a short deadline and two concurrent threads, in Node, with real
# Emscripten pthreads and the REAL decodificador.js (only the codec is fake, see
# tests/decodefila-shim.js). Two rounds: live Worker, and a Worker that dies
# right after coming up (rerouting to the main thread).
#
# With the 1.4.1 protocol (Worker in Atomics.wait through C's malloc) the live
# round gave `nulos_rapidos=44`: 5 ms requests lost behind the 8 s the Worker
# waited for already-abandoned requests — the cascade in the Samsung logs.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${EMSDK_DIR:=$HOME/emsdk}"
EMCC="$EMSDK_DIR/upstream/emscripten/emcc"
[ -x "$EMCC" ] || { echo "decodefila-tizen.sh: emcc nao encontrado em $EMSDK_DIR" >&2; exit 127; }
mkdir -p build/decodefila
"$EMCC" tests/decodefila_tizen.c src/webp.c -O1 -DNV_NAV_PRAZO_MS=300 \
  -pthread -sPTHREAD_POOL_SIZE=3 -sINITIAL_MEMORY=67108864 -sALLOW_MEMORY_GROWTH=0 \
  -sENVIRONMENT=node -sEXIT_RUNTIME=0 -sUSE_SDL=2 -sEXPORTED_FUNCTIONS='["_main","_malloc","_free"]' \
  --pre-js tests/decodefila-shim.js -o build/decodefila/teste.js
# Three rounds: live Worker; dead Worker (rerouting to the main thread); and
# live Worker with the MAIN THREAD BUSY in 1 s blocks (the Samsung 1.4.1 long
# tasks). The third is the direct channel's: through the old bridge (via main
# thread) it gave nulos_rapidos=35 and max_ms_rapido=2000.
ok=0
for rodada in "0 0" "1 0" "0 1000"; do
  set -- $rodada
  log=build/decodefila/morto$1-ocupado$2.log
  if NV_RAIZ="$PWD" NV_SHIM_MORTO=$1 NV_SHIM_OCUPADO=$2 timeout 120 node build/decodefila/teste.js >"$log" 2>&1; then
    echo "worker_morto=$1 fio_principal_ocupado=${2}ms $(grep RESULTADO "$log")"
  else
    echo "FALHOU worker_morto=$1 fio_principal_ocupado=${2}ms"; tail -20 "$log"; ok=1
  fi
done
exit $ok
