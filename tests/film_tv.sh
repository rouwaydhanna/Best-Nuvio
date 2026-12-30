#!/bin/bash
# needs: gstreamer
# The TV half of src/video.c with the film player of our own (src/film_out.c) and a pretend
# LG film player on a pretend bus: which of the two gets a film, that the app sees no
# difference, and that LG's takes over at the same place when ours can't go on.
#   bash tests/film_tv.sh [own|resume|lgs|trouble]
set -eu
cd "$(dirname "$0")/.."
. tests/film_make.inc
# shellcheck disable=SC2046
build tests/film_tv.c src/media_clock.c src/ls_log.c src/mkv.c src/audio_kind.c src/langs.c $(pkg-config --cflags --libs sdl2) -Wno-unused
bad=0
if [ $# -gt 0 ]; then "$d/test" "$u" "$d/data" "$1" || bad=1
else
  for part in own resume lgs trouble; do "$d/test" "$u" "$d/data" $part > "$d/$part.log" 2>&1 || bad=1; grep '^  \(ok\|FAIL\)\|^[a-z].*[a-z]$\|ERROR' "$d/$part.log" || true; done
fi
exit $bad
