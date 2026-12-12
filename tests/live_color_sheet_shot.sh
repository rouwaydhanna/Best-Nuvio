#!/bin/bash
# Live color contact sheet: each title's background + logo with the highlight,
# gradient, region lights and base that corviva_extrair pulls from them, and the
# "Reproduzir" button as it would come out. This is how the extraction was
# tuned (25/09/2026); it isn't in the suite (it needs NETWORK to download the
# art and a human eye).
#
#   bash tests/live_color_sheet_shot.sh /tmp/nuvio-folha        # -> /tmp/nuvio-folha.png
#
# The art comes from metahub (background and logo by IMDb id) and stays in
# <output>-artes/ so the next run doesn't download it again.
set -eu
cd "$(dirname "$0")/.."
SAIDA="${1:-/tmp/nuvio-folha}"
D="$SAIDA-artes"
mkdir -p "$D"
cc -O2 tests/live_color_sheet_shot.c src/live_color.c -Isrc \
  -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -o /tmp/nuvio-corviva-folha
args=()
while read -r tt nome; do
  [ -z "$tt" ] && continue
  [ -s "$D/$tt-bg.jpg" ]   || curl -sL -m 20 -o "$D/$tt-bg.jpg"   "https://images.metahub.space/background/medium/$tt/img"
  [ -s "$D/$tt-logo.png" ] || curl -sL -m 20 -o "$D/$tt-logo.png" "https://images.metahub.space/logo/medium/$tt/img"
  args+=("$nome" "$D/$tt-bg.jpg" "$D/$tt-logo.png")
done <<'EOF'
tt0264464 Catch_Me_If_You_Can
tt1160419 Dune
tt1517268 Barbie
tt0133093 The_Matrix
tt4633694 Spider-Verse
tt0903747 Breaking_Bad
tt4574334 Stranger_Things
tt0468569 The_Dark_Knight
tt2582802 Whiplash
tt0816692 Interstellar
tt6751668 Parasite
tt2543164 Arrival
tt1375666 Inception
tt0110912 Pulp_Fiction
tt3581920 The_Last_of_Us
tt0944947 Game_of_Thrones
tt1877830 The_Batman
tt2380307 Coco
tt0266543 Finding_Nemo
tt1745960 Top_Gun_Maverick
tt10872600 Spider-Man_NWH
tt0120338 Titanic
tt2560140 Attack_on_Titan
tt11280740 Severance
EOF
for i in 00 07 28; do args+=("arte$i" "deploy/app/art/$i.jpg" "-"); done
/tmp/nuvio-corviva-folha "$SAIDA.png" "${args[@]}"
