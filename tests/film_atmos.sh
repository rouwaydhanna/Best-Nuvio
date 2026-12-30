#!/bin/bash
# Is the sound of a film Dolby Atmos (src/film_sound.c)? Read out of the frames themselves.
#   bash tests/film_atmos.sh
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp /tmp/nuvio-film-atmos.XXXXXX); trap 'rm -f "$t"' EXIT
cc tests/film_atmos.c src/film_sound.c -Isrc -Wall -g -fsanitize=address,undefined -lm -o "$t"
"$t"
