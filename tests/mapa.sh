#!/bin/bash
# Reading TMDB and crossing the taste map (Explore). Pure: no network,
# no GL, no catalog — NV_MAPA_PURO compiles only parts 1 and 2 of mapa.c.
set -eu
cd "$(dirname "$0")/.."
cc -std=c99 -Wall -Wextra -O1 -g -DNV_MAPA_PURO -Isrc \
  src/mapa.c src/js.c tests/mapa.c -lm -o /tmp/nuvio-mapa-teste
/tmp/nuvio-mapa-teste
