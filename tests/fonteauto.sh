#!/bin/bash
# Issue #130: quantas URLs a escolha automatica toca. Ver tests/fonteauto.c.
#
#   bash tests/fonteauto.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/fonteauto.c tests/fonteauto.c -o /tmp/nuvio-fonteauto-tests
/tmp/nuvio-fonteauto-tests

# CONTRACT: the movie check doesn't go back to opening threads. The parallel
# batch of 4 threads was the cause of the 6 files on TorBox; whoever brings the
# parallelism back for speed has to go through this test and streams.c's comment
# first.
corpo=$(awk '/^int stream_primeira_boa\(/,/^}/' src/streams.c)
if [ -z "$corpo" ]; then echo "fonteauto: stream_primeira_boa sumiu de streams.c"; exit 1; fi
if printf '%s' "$corpo" | grep -q 'pthread_create'; then
  echo "fonteauto: stream_primeira_boa voltou a criar fios (issue #130)"; exit 1
fi
if ! printf '%s' "$corpo" | grep -q 'fonteauto_primeira'; then
  echo "fonteauto: stream_primeira_boa nao passa por fonteauto_primeira"; exit 1
fi
echo "fonteauto: contrato de streams.c ok"
