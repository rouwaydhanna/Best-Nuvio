#!/bin/bash
# Whose faces these are, and what is remembered of them. See tests/face_groups.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc \
  tests/face_groups.c src/face_groups.c src/face_memory.c -o "$D/t" -lm
"$D/t"
