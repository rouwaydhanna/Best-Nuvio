#!/bin/bash
# Discover relevance (2026-12-11): TMDB ids resolved to IMDb ids (cached on
# disk), "Top picks for you" ranking from several seeds, "Because you watched"
# title, watched titles dropped from rows.
#
#   bash tests/showcase_rel.sh
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-vitrine-rel.XXXXXX)
export NUVIO_DADOS NV_REGIAO=US
python3 tests/showcase_rel_mock.py > "$NUVIO_DADOS/porta" &
MOCK=$!
trap 'kill $MOCK 2>/dev/null; rm -rf "$NUVIO_DADOS"' EXIT
for _ in $(seq 50); do [ -s "$NUVIO_DADOS/porta" ] && break; sleep 0.1; done
PORTA=$(cat "$NUVIO_DADOS/porta")

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/showcase.c) continue;; esac
  sources+=("$source")
done
# src/showcase.c is INCLUDED by the test (static state).
cc "${sources[@]}" tests/showcase_rel.c -Isrc -o /tmp/nuvio-vitrine-rel \
  "-DVT_TMDB=\"http://127.0.0.1:$PORTA/3\"" \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
VT_PORTA=$PORTA /tmp/nuvio-vitrine-rel "$@"
