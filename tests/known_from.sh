#!/bin/bash
# Where one knows an actor from: which watched title is told, and when none is.
# No SDL, no network. See tests/known_from.c.
#
#   bash tests/known_from.sh
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -Isrc tests/known_from.c src/known_from.c src/person.c src/watched_ep.c src/js.c \
  -fsanitize=address,undefined -fno-omit-frame-pointer -o "$D/t" -O1 -g -Wall -lpthread
ASAN_OPTIONS=detect_leaks=0 "$D/t"
