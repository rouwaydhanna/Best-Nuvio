#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc -Wno-misleading-indentation src/collections.c src/net_url.c src/js.c tests/collections.c -o /tmp/nuvio-colecoes-tests
/tmp/nuvio-colecoes-tests
