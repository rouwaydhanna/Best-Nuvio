#!/bin/bash
# Captures of the Settings screen and of Addons > Reorder Home, as BMP.
# Not part of the suite: it needs a GL window and a human eye to judge.
#
#   bash tests/settings_shot.sh /tmp/nuvio-ajustes-antes
#   NUVIO_RAIL=fixa bash tests/settings_shot.sh /tmp/nuvio-ajustes-fixa
#   bash tests/settings_shot.sh /tmp/nuvio-addons --addons
#
# The script (tests/settings_shot.c) follows the web architecture's navigation:
# category index -> list -> group. Besides the usual screens, it records
# Appearance with the color rows (-aparencia-cor), Advanced > Diagnostics with the
# speed test (-avancado-velocidade), the opening via the what's-new
# card (-abrir-na-cor) and ALL the rows, category by category and group by
# group (-todas-c<N>[-g<M>]-<pagina>).
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/settings_shot.c -Isrc -o /tmp/nuvio-ajustes-shot \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
/tmp/nuvio-ajustes-shot "$@"
