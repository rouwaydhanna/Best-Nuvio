#!/bin/bash
# Bench of the native GIF decoder (#84), on the Mac.
#
#   bash tests/gifbanco.sh              generates the GIFs and measures
#   bash tests/gifbanco.sh --so-gerar   only generates (tests/gifbanco-tizen.sh uses it)
#
# THE GIFS ARE GENERATED, with ffmpeg, at the sizes from the #84 records and the
# 1.4.6 budget: 35 frames 512x512 (a 1050 ms avatar), 75 frames
# 500x375 and 198 frames 250x250 (rawldon's; 198 x 250 x 250 x 4 fits in the
# 48 MB of 2 GB). The content is a PHOTO in motion (tests/amostra.jpg with zoom and
# pan): the whole frame changing with 256 colors is the worst case for LZW — a
# cartoon avatar costs less. ffmpeg's encoder crops each frame to the
# rectangle that changed and uses transparency, like real GIFs.
#
# Each GIF is also decoded by ffmpeg and compared pixel by pixel.
set -euo pipefail
cd "$(dirname "$0")/.."
command -v ffmpeg >/dev/null || { echo "gifbanco.sh: precisa do ffmpeg" >&2; exit 127; }
OUT="${NV_GIFBANCO_DIR:-${TMPDIR:-/tmp}/nuvio-gifbanco}"
mkdir -p "$OUT"
J="$PWD/tests/amostra.jpg"
gerar() {  # nome quadros tamanho fps filtro-de-movimento
  [ -s "$OUT/$1.gif" ] && return 0
  ffmpeg -v error -y -loop 1 -i "$J" \
    -vf "scale=1600:-1,zoompan=$5:d=1:s=$3:fps=$4,trim=end_frame=$2,split[a][b];[a]palettegen[p];[b][p]paletteuse" \
    -frames:v "$2" "$OUT/$1.gif"
}
gerar a35  35  512x512 100/3 "z='1.1+0.01*on':x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)'"
gerar b75  75  500x375 25    "z='1.2':x='on*6':y='ih/2-(ih/zoom/2)'"
gerar c198 198 250x250 20    "z='1.5+0.002*on':x='iw/2-(iw/zoom/2)+40*sin(on/10)':y='ih/2-(ih/zoom/2)'"
[ "${1:-}" = --so-gerar ] && { echo "$OUT"; exit 0; }

cc -O2 src/gif.c tests/gifbanco.c -Isrc -o "$OUT/gifbanco" -Wno-deprecated-declarations -Wno-macro-redefined
for g in a35:200 b75:480 c198:200; do
  nome=${g%%:*}; larg=${g##*:}
  ffmpeg -v error -y -i "$OUT/$nome.gif" -f rawvideo -pix_fmt rgba "$OUT/$nome.rgba"
  "$OUT/gifbanco" "$OUT/$nome.gif" "$larg" "$OUT/$nome.rgba"
done
