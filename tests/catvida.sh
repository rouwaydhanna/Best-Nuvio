#!/bin/bash
# Art held by drawing survives catalog swaps within the same frame.
#
#   SANITIZE=1 bash tests/catvida.sh
#
# Only src/catalogo.c, like tests/catfileira.sh. With SANITIZE=1 ASan flags a
# heap-use-after-free if a block the frame is still reading gets freed.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/engine_adapter_stubs.c ${flags[@]+"${flags[@]}"} src/catalogo.c src/puros.c tests/catvida.c \
  -Isrc -o /tmp/nuvio-catvida-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-catvida-tests
