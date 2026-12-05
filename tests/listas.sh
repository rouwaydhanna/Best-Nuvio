#!/bin/bash
# Library lists: reading Trakt and Simkl responses from a fixture,
# what gets saved in the profile and what reaches the Home.
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the program refuses to run if
# dados_dir() is not it. A test in this repository once overwrote the owner's real
# data; the guard is on both sides on purpose.
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-listas-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  case "$source" in src/main.c) continue;; esac
  sources+=("$source")
done
# TRAKT KEY IN THE PACKAGE. A real build receives -DNV_TRAKT_CLIENT_ID from
# tools/env.sh, from local.properties (which is the owner's and is not here).
# Without it, `lst_aceita_home` refuses to bring a Trakt list to the Home — and
# refuses RIGHT, because /lists/<id>/items does not answer without a client id, which is the
# same guard vertudo.c already has (semFonte). The test is about the plumbing, not about
# the key's provisioning, so it configures the package like a real package.
cc "${sources[@]}" tests/listas.c -Isrc -o "$tmp/listas" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' \
  -O1 -g -Wall -Wextra -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
NUVIO_DADOS="$tmp/dados" "$tmp/listas" "$@"
