#!/bin/bash
# A film read straight from its address (src/film_src.c, src/film_mkv.c): every picture and
# piece of sound comes out whole and in order, whatever way the file is written and however
# often the server hangs up, and a jump lands on the right keyframe.
#   bash tests/film_read.sh
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d /tmp/nuvio-film-read.XXXXXX); server=
trap 'kill "$server" 2>/dev/null || true; rm -rf "$d"' EXIT
cc tests/film_read.c src/film_mkv.c src/film_src.c src/net.c src/net_url.c -Isrc -Wall -g -fsanitize=address,undefined \
  -DSRC_STALL_MS=1500 -ldl -lpthread -lz -o "$d/read"
mkdir "$d/files"
python3 tests/film_fixture.py "$d/files/film.mkv" "$d/want"
head -c 15000000 "$d/files/film.mkv" > "$d/files/cut.mkv"
head -c 3000000 /dev/urandom > "$d/files/noise.mkv"
python3 tests/server_range.py "$d/files" > "$d/port" & server=$!
for _ in $(seq 50); do [ -s "$d/port" ] && break; sleep .1; done
u=http://127.0.0.1:$(sed 's/porta \([0-9]*\).*/\1/' "$d/port")
export ASAN_OPTIONS=detect_leaks=0
bad=0
same() {   # name, path, ring
  "$d/read" "$u/$2" "$3" 2> "$d/log" > "$d/out" || true
  if grep '|' "$d/out" | cmp -s - "$d/want"; then echo "ok   $1"; else
    echo "FAIL $1"; grep -v '|' "$d/out" | head -5; grep '|' "$d/out" | diff - "$d/want" | head -5; bad=1; fi
}
says() {   # name, what it must say, then as film_read takes it
  local name=$1 want=$2; shift 2
  if "$d/read" "$@" 2>/dev/null | grep -v '^\[net\]\|^$' | tr '\n' ' ' | grep -q "$want"; then echo "ok   $name"; else
    echo "FAIL $name"; "$d/read" "$@" 2>/dev/null | tail -5; bad=1; fi
}
same "every piece, in order"                    film.mkv 16000000
same "through a ring smaller than the fonts"    film.mkv 600000
same "a server that hangs up every megabyte"    corta1000000/film.mkv 4000000
same "behind a redirect, hanging up"            redir/corta3000001/film.mkv 4000000
says "jumps land on the keyframe before" \
  "^0 landed 0 got 0 5000 landed 4004 got 4004 1001 landed 1001 got 1001 1000 landed 0 got 0 99999 landed 11011 got 11011 6100 landed 6006 got 6006 $" \
  "$u/film.mkv" 4000000 0 5000 1001 1000 99999 6100
says "not an MKV"                               "no: not an MKV" "$u/noise.mkv"
says "cut short: its list of keyframes is gone" "no: the source failed (416)\|no: the index" "$u/cut.mkv"
says "no such film"                             "no: the source failed (404)" "$u/nothing.mkv"
says "a server without byte ranges"             "no: the source failed (200)" "$u/norange/film.mkv"
exit $bad
