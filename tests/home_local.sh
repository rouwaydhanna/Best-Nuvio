#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Isrc -I/opt/homebrew/include -pthread \
  tests/home_local.c src/home_local.c src/js.c \
  -o /tmp/better-nuvio-homelocal-test
/tmp/better-nuvio-homelocal-test
