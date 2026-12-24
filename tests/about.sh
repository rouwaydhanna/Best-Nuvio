#!/bin/bash
# What a title is about, for Yours and the Library (src/about.c). See tests/about.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -Isrc tests/about.c src/about.c src/js.c -o "$D/t" -O1 -g -Wall $(sdl2-config --cflags --libs) -lpthread
"$D/t"
