#!/bin/bash
# Rule of the profile choice screen. It does NOT need network or SDL: the test
# feeds perfis.c with the responses the server sends, transcribed from the
# contract (PLANO-CONTA-SYNC, section 1.5).
#
# Two STAGES in two processes: "the second startup" is a state that only the
# disk crosses, and fabricating it inside the first process would prove
# something else.
#
#   bash tests/perfilsel.sh              rule (goes in the suite)
#   bash tests/perfilsel.sh --capturas       screen with 1, 2, 4 and 8 profiles + PIN
set -eu
cd "$(dirname "$0")/.."

# THE CAPTURES ARE ANOTHER TEST, and are not in the suite: they need a GL window and
# a human eye to judge. Same rule as tests/episodios_shot.sh.
if [ "${1:-}" = --capturas ]; then
  fontes=()
  for f in src/*.c; do [ "$f" != src/main.c ] && fontes+=("$f"); done
  cc "${fontes[@]}" tests/perfilsel_visual.c -DNV_PERFILSEL_TEST -Isrc -o /tmp/nuvio-perfilsel-shot \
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
# Only perfis.c, js.c and jsw.c: the rule does not depend on SDL, network or the screen, and
# linking the whole app here would make the test slow and fragile.
cc ${flags[@]+"${flags[@]}"} src/perfis.c src/js.c src/jsw.c tests/perfilsel.c \
  -Isrc -o /tmp/nuvio-perfilsel-tests -O1 -g \
  -Wall -Wno-deprecated-declarations -Wno-macro-redefined

DIR=$(mktemp -d); trap 'rm -rf "$DIR"' EXIT
NUVIO_TESTE_DIR="$DIR" /tmp/nuvio-perfilsel-tests
NUVIO_TESTE_DIR="$DIR" /tmp/nuvio-perfilsel-tests dois
echo "perfilsel: tudo ok"
