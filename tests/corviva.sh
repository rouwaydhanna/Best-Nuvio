#!/bin/bash
# Live color ("Dinâmica" theme): extraction, contrast, debounce and interpolation.
# See tests/corviva.c.
set -eu
cd "$(dirname "$0")/.."
cc -Wall -Wextra -O2 tests/corviva.c src/corviva.c -Isrc -o /tmp/nuvio-corviva-test -lm
/tmp/nuvio-corviva-test
