#!/bin/bash
# Person filmography (title page person screen and player Cast panel):
# filter and order of TMDB's combined_credits. See tests/pessoa.c.
set -eu
cd "$(dirname "$0")/.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cc -Isrc tests/pessoa.c src/pessoa.c src/js.c -o "$D/t" -O1 -g -Wall -lpthread
"$D/t"
