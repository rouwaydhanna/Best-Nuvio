#!/bin/bash
# Player screenshots with a generated test video (Linux: run under xvfb-run).
#   bash tests/player_shot.sh /tmp/plr R R D O
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-/tmp/plr}; shift || true
fixture=$(mktemp -d /tmp/bn-player-shot.XXXXXX)
trap 'rm -rf "$fixture"' EXIT
printf '1\n00:00:01,000 --> 00:59:00,000\nWe got a package from my dad.\n' > "$fixture/en.srt"
printf '1\n00:00:01,000 --> 00:59:00,000\nRecebemos um pacote do meu pai.\n' > "$fixture/pt.srt"
# Two audio tracks and two subtitle tracks, so the Audio and subtitles sheet has
# something in every column.
ffmpeg -hide_banner -loglevel error -y -f lavfi -i 'testsrc2=size=1920x1080:rate=12:duration='"${PLR_DUR:-600}" \
  -f lavfi -i 'sine=frequency=440:duration='"${PLR_DUR:-600}" -f lavfi -i 'sine=frequency=660:duration='"${PLR_DUR:-600}" \
  -i "$fixture/en.srt" -i "$fixture/pt.srt" \
  -map 0:v -map 1:a -map 2:a -map 3 -map 4 -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a aac -c:s srt \
  -metadata:s:a:0 language=eng -metadata:s:a:1 language=spa -metadata:s:s:0 language=eng -metadata:s:s:1 language=por \
  -shortest "$fixture/v.mkv"
# Offline IMDb ratings for the pause screen: S5E19 of the fake series = 8.7.
mkdir -p "$fixture/imdbep"
printf '%s 85\n18 80\n19 87\n20 82\n' "$(date +%s)" > "$fixture/imdbep/tt0000001-s5"
sources=()
for source in src/*.c; do [ "$source" = src/main.c ] || sources+=("$source"); done
cc "${sources[@]}" tests/player_shot.c -Isrc -o "$fixture/shot" -O0 -w -DNV_MAC_VIDEO -DNV_ASS_LIBASS \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf libavformat libavcodec libavutil libswscale libswresample libass) \
  -lz -lGLESv2 -lpthread -lm
NUVIO_DADOS="$fixture" "$fixture/shot" "$fixture/v.mkv" "$out" "$@"
