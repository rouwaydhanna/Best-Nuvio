#!/bin/bash
# Cast photos without the TMDB Cast option. See tests/elenco_fotos.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
sources=()
for source in src/*.c; do [ "$source" = src/main.c ] || sources+=("$source"); done
cc "${sources[@]}" tests/elenco_fotos.c -Isrc -o "$D/t" -O0 -w -DNV_MAC_VIDEO -DNV_ASS_LIBASS \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf libavformat libavcodec libavutil libswscale libswresample libass) \
  -lz -lGLESv2 -lpthread -lm
NUVIO_DADOS="$D" "$D/t"
