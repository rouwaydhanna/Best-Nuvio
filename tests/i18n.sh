#!/bin/bash
# THE TABLE ANSWERS, IS SORTED, AND NOBODY IS MISSING.
#
# These are three different questions and issue #12 stumbled on all three in
# separate rounds: missing key (Portuguese text on screen), out-of-order table
# (binary search misses silently) and a sentence built with snprintf (the final string
# never matches a key). tests/idioma.c covers the first two;
# tools/varredura-i18n.py covers the third and finds the first again on its own.
set -eu
cd "$(dirname "$0")/.."
cc tests/idioma.c src/idioma.c -Isrc -I/opt/homebrew/include \
   -I/opt/homebrew/include/SDL2 -o /tmp/nuvio-idioma-tests \
   -Wno-macro-redefined -Wno-deprecated-declarations
/tmp/nuvio-idioma-tests
python3 tools/varredura-i18n.py
echo "i18n: tudo ok"
