#!/bin/bash
# Captures of the BLUE key panel with the Social tab, in BMP, without interaction.
# Not part of the suite: needs a GL window and a human eye to judge.
#
#   bash tests/social_shot.sh /tmp/nuvio-social
#
# -DNV_REC_URL: the tab ONLY EXISTS with the service compiled in (recomenda_ativo).
# Without this flag the capture would come out showing the old panel — which is
# the right behavior of the package without a service, and not what this photo
# wants to prove.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-social-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados da captura em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/recomenda.c) continue;; esac
  sources+=("$source")
done
# src/recomenda.c is INCLUDED by the test, as in tests/recomenda.c: the contact
# list is static in the module and seeding it from the inside is the only way to
# photograph the send screens without a server up.
cc "${sources[@]}" tests/social_shot.c -Isrc -o /tmp/nuvio-social-shot \
  -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-social-shot "$@"
