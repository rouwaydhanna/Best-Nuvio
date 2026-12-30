#!/bin/bash
# needs: gstreamer
# The Dolby Vision test's way out (src/dolby_out.c, src/starfish.c, src/truehd_out.c) with a
# pretend LG player and sound sink on this machine's GStreamer: what the player is told and
# fed, that picture and sound start together on one clock, and that everything is given back.
#   bash tests/dolby_out.sh
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d /tmp/nuvio-dolby-out.XXXXXX); trap 'rm -rf "$d"' EXIT
gst=$(pkg-config --cflags --libs gstreamer-1.0 gstreamer-base-1.0)
# shellcheck disable=SC2086
c++ -x c++ -DPF_LIB -fPIC -shared tests/dolby_player.h $gst -o "$d/libpf-1.0.so.1"
# shellcheck disable=SC2086
c++ -x c++ -DPLAYER_LIB -fPIC -shared tests/dolby_player.h -x none "$d/libpf-1.0.so.1" $gst -lpthread -Wl,-soname,libplayerAPIs.so.1 -o "$d/libplayerAPIs.so.1"
# shellcheck disable=SC2086
cc tests/dolby_out.c src/dolby_out.c src/starfish.c src/truehd_out.c src/js.c -Isrc -Itests \
  -DNV_TRUEHD_TEST -DNV_STARFISH_TEST -DNV_DOLBY_TEST -DSWITCH_MS=1500 -Wall -Wno-deprecated-declarations -g -fsanitize=address,undefined \
  $gst -Wl,-rpath,"$d" -Wl,--export-dynamic-symbol=module_appsrc_push_event -Wl,--export-dynamic-symbol=gst_pipeline_new \
  -lz -lm -ldl -lpthread -o "$d/test"
ASAN_OPTIONS=detect_leaks=0 LD_LIBRARY_PATH="$d" "$d/test" deploy/app/art/video/dolby-test.bin deploy/app/art/sound/truehd-test.gz "$d"
