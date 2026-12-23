#!/bin/bash
# Saved panel per frame: rebuild only when the list changes and the still
# background (the home painted once in an FBO) identical to direct drawing.
# Needs GL (hidden window); writes only to NUVIO_DADOS, a temporary folder.
#
#   bash tests/saved_panel.sh
#
# The per-frame time measurement is another one: tests/saved_panel_perf.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-spainel-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/saved_panel.c -Isrc -o "$tmp/teste" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
# Living artwork moves half the screen by itself: still here (1 = off), since the
# still background is what this compares.
mkdir -p "$tmp/dados"; echo "artDriftLocal 1" > "$tmp/dados/ajustes.txt"
NUVIO_DADOS="$tmp/dados" "$tmp/teste" | grep -vE "^\[(tex|arte|cat|desc|home|salvos|txt|jpeg|t|extras)\]|^(reserva|fonte|catalogo: [0-9]+ (ids|episodios|titulos)|home: )"
