#!/bin/bash
# Recommendations between friends: parse, 304, cursor, disk cache and badge.
#
#   bash tests/recomenda.sh
#
# Compiles everything EXCEPT src/recomenda.c, which the test includes — the
# network and parse functions are static (same recipe as tests/atualizacao.sh).
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test itself refuses to run
# if dados_dir() is not it. The test WRITES recomendacoes.txt; without this line
# it would write inside the ~/.nuvio of whoever runs it, over the
# recommendations, the saved list and the real session.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-rec-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/recomenda.c) continue;; esac
  sources+=("$source")
done

compila() { # binario, defines extras
  cc "${sources[@]}" tests/recomenda.c -Isrc -o "$1" \
    -O1 -g ${2:-} -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
    -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
    -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
}

compila /tmp/nuvio-recomenda
/tmp/nuvio-recomenda

# THE SAME TEST WITH THE PACKAGE WITHOUT SERVICE. It is the build the owner
# publishes today, and what it must prove is the ABSENCE: no request, no list,
# no badge. An "invisible" feature that still opens a connection is not turned
# off.
compila /tmp/nuvio-recomenda-sem-url -DREC_TESTE_SEM_URL
/tmp/nuvio-recomenda-sem-url
