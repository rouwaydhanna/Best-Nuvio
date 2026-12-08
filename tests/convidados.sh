#!/bin/bash
# Guest stars of an episode (Cast panel): parser and store. See tests/convidados.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -Isrc tests/convidados.c src/convidados.c src/js.c -o "$D/t" -O1 -g -Wall -lpthread
"$D/t"
