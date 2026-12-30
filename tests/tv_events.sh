#!/bin/bash
# What the TV says of a film's sound, as Roro's C4 sent it. See tests/tv_events.c. No
# network, no TV.
#
#   bash tests/tv_events.sh
set -eu
cd "$(dirname "$0")/.."
# The rest of the app isn't needed: what is called and missing would crash, and nothing is.
cc -c -w -DNV_MAC_VIDEO -Isrc src/film_out.c -o /tmp/nuvio-tv-events-film.o     # no player of our own here, see tests/film_tv.sh
cc -O1 -g -w -Isrc $(pkg-config --cflags sdl2) tests/tv_events.c /tmp/nuvio-tv-events-film.o src/media_clock.c src/ls_log.c src/mkv.c src/audio_kind.c src/langs.c src/js.c \
  -Wl,--unresolved-symbols=ignore-all -Wl,-z,lazy -o /tmp/nuvio-tv-events $(pkg-config --libs sdl2) -lm -ldl -lpthread
/tmp/nuvio-tv-events
