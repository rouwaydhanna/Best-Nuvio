#!/bin/bash
# ASS/SSA parser (#92). Only legenda.c + ASS adapter + network stub: no SDL,
# no network.
#   bash tests/legenda_ass.sh
set -eu
cd "$(dirname "$0")/.."
cc src/assrender.c src/legenda.c tests/legenda_ass.c -Isrc -o /tmp/nuvio-legenda-ass -O1 -g \
  -Wall -Wno-deprecated-declarations
/tmp/nuvio-legenda-ass
