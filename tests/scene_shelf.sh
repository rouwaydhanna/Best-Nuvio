#!/bin/bash
# The books of the last films, kept on the TV. See tests/scene_shelf.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc \
  tests/scene_shelf.c src/scene_shelf.c src/scene_book.c src/same_scene.c src/face_groups.c src/faces.c src/face_net.c -o "$D/t" -lm -lpthread
"$D/t"
