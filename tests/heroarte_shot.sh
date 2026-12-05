#!/bin/bash
# Home with each combination of "Background do hero" x "Destaque com outra
# arte", as BMP. It is not in the suite (tools/testa-tudo.sh skips *_shot.sh):
# it needs a GL window, the NETWORK (metahub, TMDB, Trakt) and a human eye.
#
# The TMDB and Trakt keys come from the web app's local.properties through
# tools/env.sh, as in tools/mac.sh — without them the virtual sources fail and the
# capture shows the fallback (which is also a valid case to look at).
#
#   bash tests/heroarte_shot.sh /tmp/nuvio-heroarte
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-heroarte-shot.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

ENV_D=$(tools/env.sh --allow-unconfigured 2>/dev/null || true)
sources=()
for source in src/*.c; do
  case "$source" in src/main.c) continue;; esac
  sources+=("$source")
done
eval cc '"${sources[@]}"' tests/heroarte_shot.c -Isrc -o /tmp/nuvio-heroarte-shot \
  -O1 -g "$ENV_D" \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-heroarte-shot "$NUVIO_DADOS" "$@"
