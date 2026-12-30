#!/bin/bash
# needs: gstreamer
# Two threads that open LG's library and start GStreamer at the same moment, as the Dolby
# Vision test does: neither may wait for the other forever (src/lg_opening.h).
#   bash tests/lg_opening.sh
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d /tmp/nuvio-lg-opening.XXXXXX); trap 'rm -rf "$d"' EXIT
gst=$(pkg-config --cflags --libs gstreamer-1.0)
# shellcheck disable=SC2086
cc -DLIB -fPIC -shared tests/lg_opening.c $gst -Wl,-soname,libplayerAPIs.so.1 -o "$d/libplayerAPIs.so.1"
mkdir "$d/plugins"
# shellcheck disable=SC2086
for i in 1 2 3 4; do cc -DPLUGIN -fPIC -shared tests/lg_opening.c $gst -o "$d/plugins/libslow$i.so"; done
# shellcheck disable=SC2086
cc tests/lg_opening.c src/starfish.c src/truehd_out.c src/js.c -Isrc -DNV_TRUEHD_TEST -DNV_STARFISH_TEST -DSWITCH_MS=1500 -g \
  $gst -Wl,--export-dynamic-symbol=module_appsrc_push_event -Wl,--export-dynamic-symbol=gst_pipeline_new -lz -lm -ldl -lpthread -o "$d/test"
# No list of plugins yet, and read here: GStreamer opens all of them itself.
GST_PLUGIN_PATH="$d/plugins" GST_REGISTRY="$d/registry" GST_REGISTRY_FORK=no LD_LIBRARY_PATH="$d" "$d/test" 2> /dev/null
