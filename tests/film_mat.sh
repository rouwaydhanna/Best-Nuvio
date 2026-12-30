#!/bin/bash
# TrueHD packed for HDMI (src/film_mat.c): byte for byte what ffmpeg makes of the same film,
# and where two recordings meet, which ffmpeg's releases can't do yet, every piece of sound
# still there and in its place.
#   bash tests/film_mat.sh
set -eu
cd "$(dirname "$0")/.."
command -v ffmpeg > /dev/null || exit 77
d=$(mktemp -d /tmp/nuvio-film-mat.XXXXXX); server=
trap 'kill "$server" 2>/dev/null || true; rm -rf "$d"' EXIT
mkdir "$d/f"
cc tests/film_mat.c src/film_mat.c src/film_mkv.c src/film_src.c src/net.c src/net_url.c -Isrc -Wall -g \
  -fsanitize=address,undefined -ldl -lpthread -lz -o "$d/mat"
noise="anoisesrc=r=48000:a=0.3:d=6"
for n in 1 2; do ffmpeg -v error -f lavfi -i "$noise:s=$n" -af "volume='if(gt(mod(t,2),1),1,0.01)':eval=frame,aformat=channel_layouts=5.1" -c:a truehd -strict -2 "$d/$n.thd" < /dev/null; done
python3 tests/film_sound.py make "$d/1.thd" "$d/f/one.mkv"
python3 tests/film_sound.py make "$d/1.thd" "$d/2.thd" "$d/f/two.mkv"
python3 tests/server_range.py "$d/f" > "$d/port" & server=$!
for _ in $(seq 50); do [ -s "$d/port" ] && break; sleep .1; done
u=http://127.0.0.1:$(sed 's/porta \([0-9]*\).*/\1/' "$d/port")
export ASAN_OPTIONS=detect_leaks=0
bad=0
ffmpeg -v error -i "$d/1.thd" -c copy -spdif_flags be -f spdif "$d/one.ref" < /dev/null 2> /dev/null
"$d/mat" "$u/one.mkv" "$d/one.mat"
cmp "$d/one.mat" "$d/one.ref" && echo "ok   as ffmpeg packs it" || { echo "FAIL not as ffmpeg packs it"; bad=1; }
"$d/mat" "$u/two.mkv" "$d/two.mat"
python3 tests/film_sound.py check "$d/one.mat" "$d/1.thd" || bad=1
python3 tests/film_sound.py check "$d/two.mat" "$d/1.thd" "$d/2.thd" || bad=1
exit $bad
