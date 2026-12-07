#!/bin/bash
# Trakt <-> addon episode numbering. See tests/trakt_mapa.c. No network.
#
#   bash tests/trakt_mapa.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc tests/trakt_mapa.c src/trakt_mapa.c src/js.c -lm -lpthread -o /tmp/nv-trakt-mapa
/tmp/nv-trakt-mapa
