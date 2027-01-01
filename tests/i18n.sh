#!/bin/bash
# NO PORTUGUESE ON THE ENGLISH SCREEN, AND THE OLD TABLES ANSWER AND ARE SORTED.
#
# New text is English only and needs no entry (Roro, 2027-01-01).
#
# These are three different questions and issue #12 stumbled on all three in
# separate rounds: missing key (Portuguese text on screen), out-of-order table
# (binary search misses silently) and a sentence built with snprintf (the final string
# never matches a key). tests/lang.c covers the first two;
# tools/i18n-scan.py covers the third and finds the first again on its own.
set -eu
cd "$(dirname "$0")/.."
cc tests/lang.c src/lang.c -Isrc -I/opt/homebrew/include \
   -I/opt/homebrew/include/SDL2 -o /tmp/nuvio-idioma-tests \
   -Wno-macro-redefined -Wno-deprecated-declarations
/tmp/nuvio-idioma-tests
python3 tools/i18n-scan.py
echo "i18n: tudo ok"
