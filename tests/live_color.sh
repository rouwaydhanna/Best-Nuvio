#!/bin/bash
# Live color ("Dinâmica" theme): extraction, contrast, debounce and interpolation.
# See tests/live_color.c.
set -eu
cd "$(dirname "$0")/.."
cc -Wall -Wextra -O2 tests/live_color.c src/live_color.c -Isrc -o /tmp/nuvio-corviva-test -lm
/tmp/nuvio-corviva-test
