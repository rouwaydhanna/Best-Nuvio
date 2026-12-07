#!/bin/bash
# Player screenshots with an embedded PGS subtitle drawn by the app, through
# the real path: HTTP source with Range, the local subtitle service's
# /subtitles/bitmap-window, pgs.c and imgsub. Linux: run under xvfb-run with
# the SDL env from tests/player_shot.sh. Not in the suite (GL window).
#   bash tests/pgs_shot.sh /tmp/pgs-shot [keys...]
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-/tmp/pgs-shot}; shift || true
fixture=$(mktemp -d /tmp/bn-pgs-shot.XXXXXX)
trap 'kill $SRV $SVC 2>/dev/null || true; rm -rf "$fixture"' EXIT
printf '1\n00:00:01,000 --> 00:09:00,000\nText subtitle\n' > "$fixture/en.srt"
python3 tests/pgs_fixture.py "$fixture/sub.sup" --long
# SubRip first, then PGS: the preview lists both, like LG after the MKV read.
ffmpeg -hide_banner -loglevel error -y -f lavfi -i 'testsrc2=size=1920x1080:rate=12:duration=600' \
  -f lavfi -i 'sine=frequency=440:duration=600' -i "$fixture/en.srt" -i "$fixture/sub.sup" \
  -map 0:v -map 1:a -map 2 -map 3 -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a aac -c:s copy -c:s:0 srt \
  -metadata:s:s:0 language=eng -metadata:s:s:1 language=eng -shortest "$fixture/v.mkv"
python3 tests/servidor_range.py "$fixture" > "$fixture/porta.txt" &
SRV=$!
NUVIO_PLUGIN_STANDALONE=1 node plugin-service/src/index.js > "$fixture/service.log" 2>&1 &
SVC=$!
for _ in $(seq 1 50); do grep -q porta "$fixture/porta.txt" 2>/dev/null && break; sleep 0.1; done
porta=$(awk '/porta/{print $2}' "$fixture/porta.txt")
sources=()
for source in src/*.c; do [ "$source" = src/main.c ] || sources+=("$source"); done
cc "${sources[@]}" tests/player_shot.c -Isrc -o "$fixture/shot" -O0 -w -DNV_MAC_VIDEO -DNV_ASS_LIBASS \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf libavformat libavcodec libavutil libswscale libswresample libass) \
  -lz -lGLESv2 -lpthread -lm
PLR_LEGENDA=1 NUVIO_DADOS="$fixture" "$fixture/shot" "http://127.0.0.1:$porta/v.mkv" "$out" "$@"
grep -i 'bitmap\|error' "$fixture/service.log" || true
