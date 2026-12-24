#!/bin/bash
# Which pictures are one scene, and who is in it. See tests/scene_book.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc \
  tests/scene_book.c src/scene_book.c src/same_scene.c src/face_groups.c src/faces.c src/face_net.c \
  -o "$D/t" $(pkg-config --cflags --libs sdl2 SDL2_image) -lm
ASAN_OPTIONS=detect_leaks=0 "$D/t" deploy/app/art
