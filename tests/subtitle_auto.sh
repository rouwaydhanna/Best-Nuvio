#!/bin/bash
# What turns on by itself when a film opens: subtitle and audio (src/tracks.c).
#   bash tests/subtitle_auto.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -ffunction-sections -fdata-sections -Isrc -I/opt/homebrew/include \
  -I/opt/homebrew/include/SDL2 -Wno-macro-redefined \
  tests/subtitle_auto.c src/langs.c src/audio_kind.c -Wl,-dead_strip \
  -o /tmp/nuvio-subtitle-auto
/tmp/nuvio-subtitle-auto
