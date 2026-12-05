#!/bin/bash
# Per-frame measurement of the Saved panel (BLUE key) with the home underneath.
# Not part of the suite: needs a GL window, and the number is for comparing, not
# for pass/fail. The pass/fail lock is tests/salvospainel.sh.
#
#   bash tests/salvospainel_perf.sh            # this tree
#   bash tests/salvospainel_perf.sh /other/tree   # e.g.: v1.4.5 worktree
#
# PERF_SEM_HOME=1 measures only the panel.
set -eu
aqui="$(cd "$(dirname "$0")/.." && pwd)"
raiz="${1:-$aqui}"
cd "$raiz"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-spperf-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
flags=()
if grep -q spainel_n_reconstrucoes src/salvospainel.c; then flags+=(-DSP_CONTADOR); fi
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" "$aqui/tests/salvospainel_perf.c" -Isrc -o "$tmp/perf" \
  ${flags[@]+"${flags[@]}"} -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O2 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
NUVIO_DADOS="$tmp/dados" "$tmp/perf" 2>&1 | grep -vE "^\[(tex|arte|cat|desc|home|salvos|txt)\]"
