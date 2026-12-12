#!/bin/bash
# Search captures for visual review. The build excludes whatsnew1312.c
# because the current work package has that file under edit by another agent;
# the screen's symbols are left neutral in this harness and no source is reverted.
set -eu
cd "$(dirname "$0")/.."
out="${1:-/tmp/nuvio-busca}"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-busca-shot-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  [ "$source" = "src/main.c" ] && continue
  [ "$source" = "src/whatsnew1312.c" ] && continue
  sources+=("$source")
done
cc "${sources[@]}" tests/search_shot.c -x c - -Isrc -o "$tmp/shot" \
  -DNV_TRAKT_CLIENT_ID='"chave-de-teste"' -O1 -g \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib \
  -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined <<'EOF'
int whatsnew1312_is_open(void) { return 0; }
int whatsnew1312_first_turn(void) { return 0; }
void whatsnew1312_update(float dt, unsigned int now) { (void)dt; (void)now; }
void whatsnew1312_draw(unsigned int now) { (void)now; }
void whatsnew1312_event(const void *e) { (void)e; }
EOF
data="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-busca-dados-XXXXXX")"
NUVIO_DADOS="$data" "$tmp/shot" "$out"
# 1400 px JPEG to look at: the 1920x1080 BMP is 8 MB and does not open in every
# viewer. Mac only (sips).
if command -v sips >/dev/null 2>&1; then
  for b in "$out"-*.bmp; do
    sips -s format jpeg -Z 1400 "$b" --out "${b%.bmp}.jpg" >/dev/null
  done
fi
