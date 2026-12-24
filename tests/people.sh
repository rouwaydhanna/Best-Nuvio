#!/bin/bash
# Search by actor or director (src/people.c). See tests/people.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -Isrc tests/people.c src/people.c src/person.c src/js.c -o "$D/t" -O1 -g -Wall -lpthread
"$D/t"
