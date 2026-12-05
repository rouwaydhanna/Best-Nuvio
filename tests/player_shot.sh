#!/bin/bash
# Player screenshots with a generated test video (Linux: run under xvfb-run).
#   bash tests/player_shot.sh /tmp/plr R R D O
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-/tmp/plr}; shift || true
fixture=$(mktemp -d /tmp/bn-player-shot.XXXXXX)
trap 'rm -rf "$fixture"' EXIT
ffmpeg -hide_banner -loglevel error -y -f lavfi -i 'testsrc2=size=640x360:rate=24:duration=1800' \
  -f lavfi -i 'sine=frequency=440:duration=1800' -c:v libx264 -preset ultrafast -pix_fmt yuv420p -c:a aac -shortest "$fixture/v.mp4"
sources=()
for source in src/*.c; do [ "$source" = src/main.c ] || sources+=("$source"); done
cc "${sources[@]}" tests/player_shot.c -Isrc -o "$fixture/shot" -O0 -w -DNV_MAC_VIDEO -DNV_ASS_LIBASS \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf libavformat libavcodec libavutil libswscale libswresample libass) \
  -lz -lGLESv2 -lpthread -lm
NUVIO_DADOS="$fixture" "$fixture/shot" "$fixture/v.mp4" "$out" "$@"
