#!/bin/bash
# Holding OK on the Saved panel (poster menu in panel mode: remove, more
# information) and the "Teste de velocidade" shortcut in Ajustes › Diagnóstico.
# See tests/salvos_segurar.c. Needs GL (hidden window); writes only to
# NUVIO_DADOS, a temporary folder, and the PNG captures to the requested folder.
#
#   bash tests/salvos_segurar.sh [captures-folder]
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-segurar-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
saida="${1:-$tmp/capturas}"
mkdir -p "$saida"
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/salvos_segurar.c -Isrc -o "$tmp/teste" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined
NUVIO_DADOS="$tmp/dados" "$tmp/teste" "$saida" | grep -E "^ |^$|^[a-z].*:$|PASSOU|FALHOU"
