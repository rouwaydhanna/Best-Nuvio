#!/bin/bash
# A film's pictures made ready for LG's player (src/film_nal.c): the decoder's settings in
# front of the keyframes, and of a two-layer Dolby Vision film one layer with its data
# rewritten. ffmpeg decodes what comes out and must see the same pictures as in the file.
#   bash tests/film_nal.sh
set -eu
cd "$(dirname "$0")/.."
command -v ffmpeg > /dev/null || exit 77
d=$(mktemp -d /tmp/nuvio-film-nal.XXXXXX); server=
trap 'kill "$server" 2>/dev/null || true; rm -rf "$d"' EXIT
mkdir "$d/f"
cc tests/film_nal.c src/film_nal.c src/film_rpu.c src/film_mkv.c src/film_src.c src/net.c src/net_url.c -Isrc -Wall -g \
  -fsanitize=address,undefined -ldl -lpthread -lz -o "$d/nal"
for v in "libx264 -pix_fmt yuv420p" "libx265 -pix_fmt yuv420p10le -x265-params log-level=error:keyint=24:open-gop=1"; do
  # shellcheck disable=SC2086
  ffmpeg -v error -f lavfi -i testsrc2=s=320x180:r=24000/1001:d=5 -c:v $v -bf 3 -g 24 "$d/f/$(echo "$v" | cut -c4-7).mkv" < /dev/null
done
python3 tests/film_layers.py tests/film_rpu.bin "$d/f/x265.mkv" "$d/f/two.mkv"
python3 tests/server_range.py "$d/f" > "$d/port" & server=$!
for _ in $(seq 50); do [ -s "$d/port" ] && break; sleep .1; done
u=http://127.0.0.1:$(sed 's/porta \([0-9]*\).*/\1/' "$d/port")
export ASAN_OPTIONS=detect_leaks=0
bad=0
seen() { ffmpeg -v quiet -i "$1" -map 0:v -f framemd5 - < /dev/null | grep -v '^#' | awk '{print $NF}'; }
check() {   # name, file, what it must say, [one]
  local said; said=$("$d/nal" "$u/$2.mkv" "$d/es" ${4:-} 2>&1 | grep -v '^$' | tr '\n' ' ')
  if [ "$said" != "$3 " ]; then echo "FAIL $1: $said"; bad=1
  elif [ "$(seen "$d/es" | md5sum)" != "$(seen "$d/f/${2/two/x265}.mkv" | md5sum)" ]; then echo "FAIL $1: other pictures"; bad=1
  else echo "ok   $1"; fi
}
check "H.264"            x264 "dolby 0 second 0 profile 0 120 pictures, 0 with Dolby Vision, 0 refused"
check "HEVC"             x265 "dolby 0 second 0 profile 0 120 pictures, 0 with Dolby Vision, 0 refused"
check "two layers"       two  "dolby 1 second 1 profile 7 120 pictures, 120 with Dolby Vision, 0 refused" one
python3 tests/film_layers.py check "$d/es" 120 || bad=1
exit $bad
