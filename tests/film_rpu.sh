#!/bin/bash
# The Dolby Vision data of a two-layer film rewritten for one layer (src/film_rpu.c): bit
# for bit what quietvoid's library makes of it, for real films and made-up ones, and any
# damaged data refused. film_rpu.bin comes from tools/dolby/rpu/src/bin/vectors.rs.
#   bash tests/film_rpu.sh
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d /tmp/nuvio-film-rpu.XXXXXX); trap 'rm -rf "$d"' EXIT
cc tests/film_rpu.c src/film_rpu.c -Isrc -Wall -Wextra -g -fsanitize=address,undefined -o "$d/test"
"$d/test" tests/film_rpu.bin
