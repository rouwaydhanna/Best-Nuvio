#!/bin/bash
# Captures of the ASS overlay. It is not in the suite (*_shot.sh): GL window.
#   bash tests/subtitle_ass_shot.sh /tmp/nuvio-legass
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do [ "$source" != src/main.c ] && sources+=("$source"); done
ass_flags=()
if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libass; then
  # The same capture binary exercises the full path when libass is
  # installed. On builders without the dependency, the legacy parser is still
  # covered and the diagnostic makes it clear that the backend did not come in.
  ass_flags+=( -DNV_ASS_LIBASS )
  # shellcheck disable=SC2207
  ass_flags+=( $(pkg-config --cflags libass) )
  ass_libs=( $(pkg-config --libs libass) )
else
  ass_libs=()
fi
cc "${sources[@]}" tests/subtitle_ass_shot.c -Isrc "${ass_flags[@]}" -o /tmp/nuvio-legass-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  "${ass_libs[@]}" \
  -Wno-deprecated-declarations -Wno-macro-redefined
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
NUVIO_DADOS="$D" NUVIO_TESTE_DIR="$D" /tmp/nuvio-legass-shot "$@"
