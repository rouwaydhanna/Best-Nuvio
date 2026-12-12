#!/bin/bash
# Recent searches on the Search screen: dedupe, cap of 10, order, disk and
# per-profile separation (src/recent_searches.c).
#
#   bash tests/recent_searches.sh
#
# NUVIO_DADOS in a temporary folder, and the test refuses to run if dados_dir()
# is not it — otherwise it would write over the ~/.nuvio of whoever runs it.
set -eu
cd "$(dirname "$0")/.."
NUVIO_DADOS=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-buscasrec.XXXXXX")
export NUVIO_DADOS
bin="$NUVIO_DADOS.bin"
trap 'rm -rf "$NUVIO_DADOS" "$bin"' EXIT
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
cc tests/recent_searches.c src/recent_searches.c src/data.c -Isrc -o "$bin" -Wall -Wextra \
  ${flags[@]+"${flags[@]}"}
"$bin"
