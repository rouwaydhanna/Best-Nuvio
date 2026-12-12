#!/bin/bash
# Reading TMDB and crossing the taste map (Explore). Pure: no network,
# no GL, no catalog — NV_MAPA_PURO compiles only parts 1 and 2 of map.c.
set -eu
cd "$(dirname "$0")/.."
cc -std=c99 -Wall -Wextra -O1 -g -DNV_MAP_PURE -Isrc \
  src/map.c src/js.c tests/map.c -lm -o /tmp/nuvio-mapa-teste
/tmp/nuvio-mapa-teste
