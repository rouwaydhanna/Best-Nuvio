#!/bin/bash
# Only a file with a font signature goes to libass (the C9 firmware .bin
# does not). See tests/ass_pasta_fontes.c. The function under test does not depend on libass.
set -eu
cd "$(dirname "$0")/.."
cc -Isrc tests/ass_pasta_fontes.c src/assrender.c -o /tmp/nuvio-ass-pasta-fontes-test -Wall
/tmp/nuvio-ass-pasta-fontes-test
