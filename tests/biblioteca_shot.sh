#!/bin/bash
# Captures of the renewed Library, as BMP, with no interaction and no network.
# Not part of the suite: it needs a GL window and a human eye to judge.
#
#   bash tests/biblioteca_shot.sh /tmp/nuvio-biblioteca
#
# NUVIO_DADOS is a temporary folder and the program refuses to run if dados_dir()
# is not it: pinning a list WRITES.
set -eu
cd "$(dirname "$0")/.."
saida="${1:-/tmp/nuvio-biblioteca}"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-bibshot-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/biblioteca_shot.c -Isrc -o "$tmp/shot" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
NUVIO_DADOS="$tmp/dados" "$tmp/shot" "$saida"
# SECOND PASS only for the MEASUREMENT: starts in list, with the texture cache cold.
# See the note in tests/biblioteca_shot.c on why a single pass does not measure.
echo "--- segunda volta: lista com o cache frio ---"
NUVIO_DADOS="$tmp/dados2" "$tmp/shot" "$tmp/descarte" lista | grep "\[arte\]"
