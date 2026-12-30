# shellcheck shell=bash
# For tests/film_out.sh and tests/film_tv.sh, to be sourced: a pretend LG library in $d, films
# in $d/f, a server that hands them out at $u, and `build PROGRAM.c MORE...` -> $d/test.
command -v ffmpeg > /dev/null || exit 77
d=$(mktemp -d /tmp/nuvio-film-out.XXXXXX); server=
trap 'kill "$server" 2>/dev/null || true; rm -rf "$d"' EXIT
mkdir "$d/f"
gst=$(pkg-config --cflags --libs gstreamer-1.0 gstreamer-base-1.0)
# shellcheck disable=SC2086
c++ -x c++ -DPF_LIB -fPIC -shared tests/dolby_player.h $gst -o "$d/libpf-1.0.so.1"
# shellcheck disable=SC2086
c++ -x c++ -DPLAYER_LIB -fPIC -shared tests/dolby_player.h -x none "$d/libpf-1.0.so.1" $gst -lpthread -Wl,-soname,libplayerAPIs.so.1 -o "$d/libplayerAPIs.so.1"
build() {
  # shellcheck disable=SC2086
  cc "$@" src/film_{out,src,mkv,nal,rpu,mat,sound}.c src/dolby_out.c src/starfish.c src/truehd_out.c src/js.c src/net.c src/net_url.c -Isrc -Itests \
    -DNV_FILM_TEST -DNV_TRUEHD_TEST -DNV_STARFISH_TEST -DNV_DOLBY_TEST -DSRC_STALL_MS=3000 -DRING=4000000 -DFILM_SWITCH_MS=6000 \
    -Wall -Wno-deprecated-declarations -g -fsanitize=address,undefined \
    $gst -Wl,-rpath,"$d" -Wl,--export-dynamic-symbol=module_appsrc_push_event -Wl,--export-dynamic-symbol=gst_pipeline_new \
    -lz -lm -ldl -lpthread -o "$d/test"
}
make() { ffmpeg -v error "$@" < /dev/null; }
make -f lavfi -i testsrc2=s=320x180:r=24000/1001:d=30 -c:v libx265 -pix_fmt yuv420p10le -x265-params log-level=error:keyint=48:open-gop=1 -bf 3 "$d/plain.mkv"
noise="anoisesrc=r=48000:a=0.3:d=31"
make -f lavfi -i "$noise:s=1" -af aformat=channel_layouts=5.1 -c:a truehd -strict -2 "$d/s.thd"
make -f lavfi -i "$noise:s=2" -af aformat=channel_layouts=5.1 -c:a ac3 -b:a 640k "$d/s.ac3"
make -f lavfi -i "$noise:s=3" -af aformat=channel_layouts=5.1 -c:a eac3 -b:a 640k "$d/s.eac3"
make -f lavfi -i "$noise:s=4" -c:a flac "$d/s.flac"
python3 tests/film_layers.py tests/film_rpu.bin "$d/plain.mkv" "$d/two.mkv"
python3 tests/film_whole.py "$d/two.mkv" 7 "$d/f/whole.mkv" "thd=$d/s.thd" "ac3=$d/s.ac3" "eac3:swe=$d/s.eac3" "flac=$d/s.flac" sub:swe=S_TEXT/UTF8 sub:eng=S_HDMV/PGS sub:eng=S_TEXT/ASS
python3 tests/film_whole.py "$d/plain.mkv" 0 "$d/f/thd.mkv" "thd=$d/s.thd" "ac3=$d/s.ac3"
python3 tests/film_whole.py "$d/plain.mkv" 0 "$d/f/plain.mkv" "ac3=$d/s.ac3"
python3 tests/server_range.py "$d/f" > "$d/port" & server=$!
for _ in $(seq 50); do [ -s "$d/port" ] && break; sleep .1; done
u=http://127.0.0.1:$(sed 's/porta \([0-9]*\).*/\1/' "$d/port")
export ASAN_OPTIONS=detect_leaks=0 LD_LIBRARY_PATH="$d"
mkdir "$d/data"
