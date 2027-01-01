#!/bin/bash
# SETTINGS icons, from Lucide (lucide.dev, ISC license — text in
# deploy/app/art/icones/lucide/LICENSE).
#
# WHY IT EXISTS: Settings used the same six or seven PNGs from the web app for
# everything ("aspecto" was Posters, Diagnostics, memory, veil and the highlight; "menu_settings"
# was language, theme, version and log upload). The owner asked
# (25/09/2026) for icons that say what the row is. Lucide has a drawing for
# almost everything and ONE single style — stroke 2 on a 24 grid, round cap and join —,
# so the whole screen ends up with the same line weight.
#
# WHAT IT DOES, in this order:
#   1. downloads each SVG from the pinned TAG $TAG (not from main: main's drawing changes
#      without notice and the PNG would stop matching the stored SVG) into
#      deploy/app/art/icones/lucide/<name>.svg, UNEDITED — the file is the
#      upstream's, and it is the proof of origin;
#   2. rasterizes into deploy/app/art/icones/aj_<name>.png, 128x128, WHITE on
#      transparent, shape in the ALPHA (gfx_icone tints by alpha — see gfx.h).
#
# Rasterization: the same path as gfx.h's original svg2png (currentColor ->
# white, width/height injected, sips), except at 512 and reduced to 128 with a
# box filter by ImageMagick: the stroke edge comes out with clean alpha instead of
# sips's step at 128. No extra padding: Lucide's 24 grid already leaves
# ~2/24 of breathing room, and the glyph comes out with a ~108 px box — the same as play.png,
# addon.png and episodios.png, which is what makes the optical weight match.
#
# The aj_ prefix separates these from the PNGs other screens use (menu, player,
# detail): swapping an icon here never changes another screen.
#
# Usage: bash tools/lucide-icons.sh            (downloads and rasterizes)
#        bash tools/lucide-icons.sh --offline  (only rasterizes the stored SVGs)
# Needs: curl, sips (macOS), magick.
set -e
cd "$(dirname "$0")/.."

TAG="1.48.0"
BASE="https://raw.githubusercontent.com/lucide-icons/lucide/$TAG/icons"
DIR="deploy/app/art/icones"
SVG="$DIR/lucide"

# One name per line. In Settings the icon lives ONLY on the nine categories and on the
# headers of the collapsible groups (TELA[] in src/settings.c) — the rows have no
# icon since the 1.5 merge (feat/ajustes-ux), and the ~60 per-option drawings
# left the list. rows.c uses house/folders/puzzle on the rows sheet.
NAMES="
chevron-down chevron-right circle-play database file-text folders gallery-vertical-end house
images info layout-dashboard list-checks mic monitor-cog palette panel-top plug puzzle
rotate-ccw-clock rows-3 scan star tv user-round
"
# Check: every aj_* cited in src/ has to be in NOMES, and every NOMES
# has to be cited — otherwise a dead PNG is left in the package or an icon is missing from the screen
# (gfx_icone fails silently).

mkdir -p "$SVG"
if [ "$1" != "--offline" ]; then
  curl -fsSL -o "$SVG/LICENSE" "https://raw.githubusercontent.com/lucide-icons/lucide/$TAG/LICENSE"
  for n in $NAMES; do
    curl -fsSL -o "$SVG/$n.svg" "$BASE/$n.svg" || { echo "lucide-icons: $n doesn't exist in $TAG" >&2; exit 1; }
  done
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
for n in $NAMES; do
  sed -e 's/currentColor/#ffffff/g' -e 's/width="24"/width="512"/' \
      -e 's/height="24"/height="512"/' "$SVG/$n.svg" > "$TMP/a.svg"
  sips -s format png "$TMP/a.svg" --out "$TMP/a.png" >/dev/null
  magick "$TMP/a.png" -alpha extract -filter Box -resize 128x128 "$TMP/m.png"
  magick -size 128x128 xc:white "$TMP/m.png" -alpha off -compose CopyOpacity \
    -composite -strip -define png:color-type=6 "$DIR/aj_$n.png"
done

# Leftover from an earlier list: goes, so the package doesn't carry an icon nobody uses.
for f in "$DIR"/aj_*.png "$SVG"/*.svg; do
  n=$(basename "$f"); n=${n#aj_}; n=${n%.png}; n=${n%.svg}
  case " $(echo $NAMES) " in *" $n "*) ;; *) rm -f "$f"; echo "icones-lucide: removido $f" ;; esac
done

USADOS=$(grep -ho '"aj_[a-z0-9-]*"' src/*.c | tr -d '"' | sed 's/^aj_//' | sort -u)
FALHA=0
for n in $USADOS; do
  case " $(echo $NAMES) " in *" $n "*) ;; *) echo "lucide-icons: src/ uses aj_$n, which isn't in NOMES" >&2; FALHA=1 ;; esac
done
for n in $NAMES; do
  printf '%s\n' "$USADOS" | grep -qx "$n" || { echo "lucide-icons: aj_$n isn't used in src/" >&2; FALHA=1; }
done
[ "$FALHA" = 0 ] || exit 1
echo "icones-lucide: $(echo $NAMES | wc -w | tr -d ' ') icones em $DIR/aj_*.png (Lucide $TAG)"
