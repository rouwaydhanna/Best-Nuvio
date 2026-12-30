#!/bin/bash
# A film that keeps stopping to load. See tests/stall_watch.c. No network.
#
#   bash tests/stall_watch.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc src/stall_watch.c tests/stall_watch.c -o /tmp/nuvio-stall-watch
/tmp/nuvio-stall-watch
