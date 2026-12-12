#!/bin/bash
# needs: netflixsans
# Flicker and delay of the ASS subtitle in the overlay (#92). See tests/ass_pisca.c.
# Needs Homebrew's libass; without it, skips.
set -eu
cd "$(dirname "$0")/.."
if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists libass; then
  echo "ass_pisca: libass ausente (teste ignorado)"; exit 0
fi
for face in Regular Medium; do
  [ -s "deploy/app/fonts/NetflixSans-$face.otf" ] || {
    echo "ass_flicker: NetflixSans-$face.otf missing; the test would pass using another font" >&2
    exit 1
  }
done
cc -DNV_ASS_LIBASS -include tests/ass_pisca_gl.h -Isrc tests/ass_pisca.c src/ass_render.c \
  -o /tmp/nuvio-ass-pisca-test \
  $(pkg-config --cflags --libs libass) -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -framework OpenGL -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-ass-pisca-test 2>/dev/null
