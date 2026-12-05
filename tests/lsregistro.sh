#!/bin/bash
# LSRegister policy (src/lsregistro.c). No webOS: video.c calls the lib
# through dlopen, and what decides when to try and what the code means lives
# in a pure module precisely so it can run here.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/lsregistro.c tests/lsregistro.c -o /tmp/nuvio-lsregistro
/tmp/nuvio-lsregistro
