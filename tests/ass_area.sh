#!/bin/bash
# ASS in the video area (4:3, 2.39:1, scale). See tests/ass_area.c.
# Needs Homebrew's libass; without it, skips.
set -eu
cd "$(dirname "$0")/.."
if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists libass; then
  echo "ass_area: libass ausente (teste ignorado)"; exit 0
fi
cc -DNV_ASS_LIBASS -include tests/ass_pisca_gl.h -Isrc tests/ass_area.c src/ass_render.c \
  -o /tmp/nuvio-ass-area-test \
  $(pkg-config --cflags --libs libass) -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -framework OpenGL -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-ass-area-test 2>/dev/null
