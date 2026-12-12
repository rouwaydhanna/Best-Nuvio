#!/bin/bash
# Rule of the profile choice screen. It does NOT need network or SDL: the test
# feeds profiles.c with the responses the server sends, transcribed from the
# contract (PLANO-CONTA-SYNC, section 1.5).
#
# Two STAGES in two processes: "the second startup" is a state that only the
# disk crosses, and fabricating it inside the first process would prove
# something else.
#
#   bash tests/profile_picker.sh              rule (goes in the suite)
#   bash tests/profile_picker.sh --capturas       screen with 1, 2, 4 and 8 profiles + PIN
set -eu
cd "$(dirname "$0")/.."

# THE CAPTURES ARE ANOTHER TEST, and are not in the suite: they need a GL window and
# a human eye to judge. Same rule as tests/episodes_shot.sh.
if [ "${1:-}" = --capturas ]; then
  sources=()
  for f in src/*.c; do [ "$f" != src/main.c ] && sources+=("$f"); done
  cc "${sources[@]}" tests/profile_picker_visual.c -DNV_PROFILE_PICKER_TEST -Isrc -o /tmp/nuvio-perfilsel-shot \
    -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
    -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
    -Wno-deprecated-declarations -Wno-macro-redefined
  D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
  # NUVIO_DADOS, and NOT an invented variable: it is the only one that dados_iniciar()
  # respects. The argument of dados_iniciar is the ART folder, the last candidate
  # in the queue — passing the temporary folder through there diverts nothing, and the write
  # lands in ~/.nuvio, the REAL data of whoever runs the test. It happened.
  NUVIO_DADOS="$D" NUVIO_TESTE_DIR="$D" /tmp/nuvio-perfilsel-shot
  exit 0
fi
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# Only profiles.c, js.c and jsw.c: the rule does not depend on SDL, network or the screen, and
# linking the whole app here would make the test slow and fragile.
cc ${flags[@]+"${flags[@]}"} src/profiles.c src/js.c src/jsw.c tests/profile_picker.c \
  -Isrc -o /tmp/nuvio-perfilsel-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined

DIR=$(mktemp -d); trap 'rm -rf "$DIR"' EXIT
NUVIO_TESTE_DIR="$DIR" /tmp/nuvio-perfilsel-tests
NUVIO_TESTE_DIR="$DIR" /tmp/nuvio-perfilsel-tests dois
echo "perfilsel: tudo ok"
