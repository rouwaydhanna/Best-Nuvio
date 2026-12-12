#!/bin/bash
# Without network or screen: which trailer source each setting tries, on both TVs.
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Isrc -I/opt/homebrew/include tests/trailer-source.c src/trailer_source.c -o /tmp/nuvio-trailer-fonte
/tmp/nuvio-trailer-fonte
