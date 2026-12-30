#!/bin/bash
# PGS image subtitles: decoder, imgsub timeline and image-aware matching.
#   bash tests/pgs.sh [out.ppm]
set -eu
cd "$(dirname "$0")/.."
DIR=$(mktemp -d /tmp/nuvio-pgs.XXXXXX)
trap 'rm -rf "$DIR"' EXIT
python3 tests/pgs_fixture.py "$DIR/sub.sup"
cc -Isrc tests/pgs.c src/pgs.c src/imgsub.c src/mkv.c src/audio_kind.c src/langs.c src/net.c src/net_url.c src/data.c \
  -o "$DIR/pgs-tests" -O1 -g -Wall -I/opt/homebrew/include -Wno-deprecated-declarations -lpthread
"$DIR/pgs-tests" "$DIR/sub.sup" "$@"
