#!/bin/bash
# ASS/SSA parser (#92). Only subtitle.c + ASS adapter + network stub: no SDL,
# no network.
#   bash tests/subtitle_ass.sh
set -eu
cd "$(dirname "$0")/.."
cc src/ass_render.c src/subtitle.c src/sub_case.c tests/subtitle_ass.c -Isrc -o /tmp/nuvio-legenda-ass -O1 -g \
  -Wall -Wno-deprecated-declarations
/tmp/nuvio-legenda-ass
