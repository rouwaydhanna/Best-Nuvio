#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
out="$(mktemp "${TMPDIR:-/tmp}/nuvio-busca-pedido-XXXXXX")"
trap 'rm -f "$out"' EXIT
sources=()
for source in src/*.c; do
  case "$source" in
    src/main.c|src/search.c|src/whatsnew1312.c) continue ;;
  esac
  sources+=("$source")
done
cc "${sources[@]}" tests/search_request.c -x c - -Isrc -o "$out" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' -O1 \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib \
  -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined <<'EOF'
int whatsnew1312_is_open(void) { return 0; }
int whatsnew1312_first_turn(void) { return 0; }
void whatsnew1312_update(float dt, unsigned int now) { (void)dt; (void)now; }
void whatsnew1312_draw(unsigned int now) { (void)now; }
void whatsnew1312_event(const void *e) { (void)e; }
EOF
"$out"
echo "busca_pedido: ok"
