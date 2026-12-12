#!/bin/bash
# Agenda: parse of the TMDB /tv/<id> body, the title screen's phrase, and the
# reminders on disk (survival and per-profile isolation).
#
#   bash tests/schedule.sh
#
# NUVIO_DADOS POINTS TO A TEMPORARY FOLDER, and the test ABORTS if dados_dir()
# is not exactly it. A test in this repository has already written over the owner's
# real data; the folder goes away at the end, whether it worked or not.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d /tmp/nuvio-agenda-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/schedule.c) continue;; esac
  sources+=("$source")
done
# src/schedule.c is INCLUDED by the test: `lerCorpoTv` is static and is the real
# parse, the same that extras.c runs with the body coming from the network.
cc "${sources[@]}" tests/schedule.c -Isrc -o /tmp/nuvio-agenda \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wall -Wextra -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-agenda "$@"
