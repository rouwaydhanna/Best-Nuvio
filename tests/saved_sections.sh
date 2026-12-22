#!/bin/bash
# Which section of the Saved panel each title lands in: a caught-up series is
# hidden, a finished movie or episode is never under "Continue".
# Trakt's answer is faked by renaming the calls inside saved_panel.c only.
# Needs GL (hidden window); writes only to NUVIO_DADOS, a temporary folder.
#
#   bash tests/saved_sections.sh [shot.ppm]
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-ssec-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  case "$source" in src/main.c|src/saved_panel.c) ;; *) sources+=("$source") ;; esac
done
flags=(-Isrc -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined)
cc -c src/saved_panel.c -o "$tmp/panel.o" "${flags[@]}" \
  -Dtrakt_series_done=fake_series_done -Dtrakt_series_progress=fake_series_progress \
  -Dtrakt_done_gen=fake_done_gen
cc "${sources[@]}" "$tmp/panel.o" tests/saved_sections.c -o "$tmp/teste" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' "${flags[@]}" \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL
NUVIO_DADOS="$tmp/dados" "$tmp/teste" "$@" | grep -E '^  |^PASS|^FAIL'
