#!/bin/bash
# Issue #130: quantas URLs a escolha automatica toca. Ver tests/auto_source.c.
#
#   bash tests/auto_source.sh
set -eu
cd "$(dirname "$0")/.."
cc -O1 -g -Wall -Wextra -Isrc src/auto_source.c tests/auto_source.c -o /tmp/nuvio-fonteauto-tests
/tmp/nuvio-fonteauto-tests

# CONTRACT: the movie check doesn't go back to opening threads. The parallel
# batch of 4 threads was the cause of the 6 files on TorBox; whoever brings the
# parallelism back for speed has to go through this test and streams.c's comment
# first.
body=$(awk '/^int stream_first_good\(/,/^}/' src/streams.c)
if [ -z "$body" ]; then echo "fonteauto: stream_first_good sumiu de streams.c"; exit 1; fi
if printf '%s' "$body" | grep -q 'pthread_create'; then
  echo "fonteauto: stream_first_good voltou a criar fios (issue #130)"; exit 1
fi
if ! printf '%s' "$body" | grep -q 'auto_source_first'; then
  echo "auto_source: stream_first_good doesn't go through auto_source_first"; exit 1
fi
echo "fonteauto: contrato de streams.c ok"
