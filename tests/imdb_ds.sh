#!/bin/bash
# IMDb ratings dataset (imdb_ds.c) against a local server. Linux/macOS.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d /tmp/nuvio-imdbds.XXXXXX)
trap 'kill $srv 2>/dev/null; rm -rf "$tmp"' EXIT
mkdir -p "$tmp/www" "$tmp/dados"
{ printf 'tconst\taverageRating\tnumVotes\n'
  printf 'tt0000001\t5.7\t2100\ntt0903747\t9.5\t2300000\n'
  for i in $(seq 1 3000); do printf 'tt%07d\t7.%d\t10\n' $((i + 5000000)) $((i % 10)); done
  printf 'tt10000000\t8.0\t12\n'; } | gzip > "$tmp/www/r.tsv.gz"
python3 -m http.server 8897 --bind 127.0.0.1 --directory "$tmp/www" >/dev/null 2>&1 &
srv=$!
sleep 1
cc src/imdb_ds.c src/net.c src/data.c tests/imdb_ds.c $(ls src/*.c | grep -v -e src/main.c -e src/imdb_ds.c -e src/net.c -e src/data.c) \
  -Isrc -o "$tmp/t" -O1 -w -DDS_URL='"http://127.0.0.1:8897/r.tsv.gz"' -DNV_VERSION='"teste"' \
  $(pkg-config --cflags --libs sdl2 SDL2_image SDL2_ttf) -lz -lGLESv2 -lm -lpthread
NUVIO_DADOS="$tmp/dados" "$tmp/t"
