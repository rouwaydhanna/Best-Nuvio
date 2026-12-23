#!/bin/sh
# The picture of the paused film: the service against a pretend TV, and how the app
# tells the film from a black hole.
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$dir/key.pem" -out "$dir/cert.pem" -days 2 -subj /CN=tv 2>/dev/null
node tests/scene_shot.cjs "$dir"
cc -Isrc $(pkg-config --cflags sdl2) -ffunction-sections -Wl,-dead_strip \
  tests/scene_shot.c src/scene_shot.c src/js.c $(pkg-config --libs sdl2) -lm -o "$dir/t"
"$dir/t"
