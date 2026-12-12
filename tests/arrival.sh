#!/bin/bash
# Movies arriving on streaming (src/arrival.c): parse of the TMDB movie body
# with release_dates + watch/providers, the two events (digital release,
# arrival on a subscription service) and the 14-day window.
#
#   bash tests/arrival.sh
#
# NUVIO_DADOS points to a temporary folder, removed at the end.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-chegada-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" tests/arrival.c -Isrc -o /tmp/nuvio-chegada \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-chegada "$@"
