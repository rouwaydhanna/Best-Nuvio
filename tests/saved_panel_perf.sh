#!/bin/bash
# Per-frame measurement of the Saved panel (BLUE key) with the home underneath.
# Not part of the suite: needs a GL window, and the number is for comparing, not
# for pass/fail. The pass/fail lock is tests/saved_panel.sh.
#
#   bash tests/saved_panel_perf.sh            # this tree
#   bash tests/saved_panel_perf.sh /other/tree   # e.g.: v1.4.5 worktree
#
# PERF_SEM_HOME=1 measures only the panel.
set -eu
here="$(cd "$(dirname "$0")/.." && pwd)"
root="${1:-$here}"
cd "$root"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-spperf-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
flags=()
if grep -q spainel_n_reconstrucoes src/saved_panel.c; then flags+=(-DSP_COUNTER); fi
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" "$here/tests/saved_panel_perf.c" -Isrc -o "$tmp/perf" \
  ${flags[@]+"${flags[@]}"} -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O2 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
NUVIO_DADOS="$tmp/dados" "$tmp/perf" 2>&1 | grep -vE "^\[(tex|arte|cat|desc|home|salvos|txt)\]"
