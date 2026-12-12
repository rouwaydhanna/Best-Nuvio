#!/bin/bash
# Trakt <-> addon episode numbering. See tests/trakt_map.c. No network.
#
#   bash tests/trakt_map.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc tests/trakt_map.c src/trakt_map.c src/js.c -lm -lpthread -o /tmp/nv-trakt-mapa
/tmp/nv-trakt-mapa
