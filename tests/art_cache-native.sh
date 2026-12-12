#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
cc -std=gnu11 -Wall -Wextra -Werror -Isrc tests/art_cache.c src/art_cache.c \
  -pthread -o /tmp/nuvio-cachearte-native
/tmp/nuvio-cachearte-native
