#!/bin/bash
# SRT cues: ASS override blocks like {\an8} are markup, not text.
#   bash tests/subtitle_srt.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -w tests/subtitle_srt.c src/subtitle.c -o "$BIN" -lm -lpthread
out=$("$BIN")
echo "$out" | grep -qx '\[Narrator: hello\] an=8' && echo "$out" | grep -qx '\[plain {not a tag}\] an=0' && echo "ok legenda_srt"
