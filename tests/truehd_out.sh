#!/bin/bash
# needs: gstreamer
# The TrueHD sound test's way out (src/truehd_out.c) on this machine's GStreamer, with a
# pretend LG sink, audio service and eARC output: what reaches the sink, when it is
# silent, how LG's format notice is corrected, and that every stream says goodbye.
#   bash tests/truehd_out.sh
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d /tmp/nuvio-truehd-out.XXXXXX); trap 'rm -rf "$d"' EXIT
cc -x c -DEVENT_LIB -fPIC -shared tests/truehd_event.h -o "$d/libevent.so"
cc -x c -DSINK_LIB -fPIC -shared tests/truehd_event.h -x none -L"$d" -levent -Wl,-rpath,"$d" -o "$d/libsink.so"
# shellcheck disable=SC2046
cc tests/truehd_out.c src/truehd_out.c src/js.c -Isrc -Itests -DNV_TRUEHD_TEST -DSWITCH_MS=1500 \
  -Wall -Wno-deprecated-declarations -g -fsanitize=address,undefined \
  $(pkg-config --cflags --libs gstreamer-1.0 gstreamer-base-1.0) -L"$d" -lsink -levent -Wl,-rpath,"$d" \
  -Wl,--export-dynamic-symbol=module_appsrc_push_event -lz -lm -ldl -lpthread -o "$d/test"
ASAN_OPTIONS=detect_leaks=0 "$d/test" deploy/app/art/sound/truehd-test.gz
