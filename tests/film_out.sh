#!/bin/bash
# needs: gstreamer
# The film player (src/film_out.c and what it is made of) plays a whole film out of an MKV
# with a pretend LG player and soundbar on this machine's GStreamer: every picture once and
# at its time, the sound with it, through pauses, jumps, another sound, a source that stalls
# and everything LG's player can refuse.
#   bash tests/film_out.sh [truehd|resume|switch|notours|trouble]
set -eu
cd "$(dirname "$0")/.."
. tests/film_make.inc
build tests/film_out.c
bad=0
if [ $# -gt 0 ]; then "$d/test" "$u" "$d/data" "$1" || bad=1
else
  # One after the other: they measure time.
  for part in truehd resume switch notours trouble; do "$d/test" "$u" "$d/data" $part > "$d/$part.log" 2>&1 || bad=1; grep -v '^\[' "$d/$part.log"; done
  for n in 1 2; do echo $n > "$d/data/film-start.txt"; "$d/test" "$u" "$d/data" note | grep -v '^\[' || bad=1; done
fi
exit $bad
