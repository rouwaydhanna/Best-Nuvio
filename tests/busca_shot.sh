#!/bin/bash
# Search captures for visual review. The build excludes novidades1312.c
# because the current work package has that file under edit by another agent;
# the screen's symbols are left neutral in this harness and no source is reverted.
set -eu
cd "$(dirname "$0")/.."
saida="${1:-/tmp/nuvio-busca}"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-busca-shot-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  [ "$source" = "src/main.c" ] && continue
  [ "$source" = "src/novidades1312.c" ] && continue
  sources+=("$source")
done
cc "${sources[@]}" tests/busca_shot.c -x c - -Isrc -o "$tmp/shot" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib \
  -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined <<'EOF'
int novidades1312_aberto(void) { return 0; }
int novidades1312_primeira_vez(void) { return 0; }
void novidades1312_atualizar(float dt, unsigned int agora) { (void)dt; (void)agora; }
void novidades1312_desenhar(unsigned int agora) { (void)agora; }
void novidades1312_evento(const void *e) { (void)e; }
EOF
dados="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-busca-dados-XXXXXX")"
NUVIO_DADOS="$dados" "$tmp/shot" "$saida"
# 1400 px JPEG to look at: the 1920x1080 BMP is 8 MB and does not open in every
# viewer. Mac only (sips).
if command -v sips >/dev/null 2>&1; then
  for b in "$saida"-*.bmp; do
    sips -s format jpeg -Z 1400 "$b" --out "${b%.bmp}.jpg" >/dev/null
  done
fi
