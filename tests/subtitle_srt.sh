#!/bin/bash
# SRT cues: ASS codes like {\an8}, well or badly spelt, are markup, not text,
# and say where the line goes.
#   bash tests/subtitle_srt.sh
set -euo pipefail
cd "$(dirname "$0")/.."
BIN=$(mktemp)
trap 'rm -f "$BIN"' EXIT
cc -w -g -fsanitize=address,undefined tests/subtitle_srt.c src/subtitle.c src/sub_case.c -o "$BIN" -lm -lpthread
"$BIN" && echo "ok subtitle_srt"
