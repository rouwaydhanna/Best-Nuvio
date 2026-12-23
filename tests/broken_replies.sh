#!/bin/bash
# Broken replies (cut, stretched, absurd) to every reader of add-on and account
# documents, under AddressSanitizer: see tests/broken_replies.c.
#
#   bash tests/broken_replies.sh
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-broken-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
sources=()
for source in src/*.c; do
  if [ "$source" != src/main.c ]; then sources+=("$source"); fi
done
cc "${sources[@]}" tests/broken_replies.c -Isrc -o "$tmp/test" \
  -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
  -O1 -g -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
  -L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL \
  -Wno-deprecated-declarations -Wno-macro-redefined
# The last line of the log is the reply that was being read.
if ! NUVIO_DADOS="$tmp/data" ASAN_OPTIONS=detect_leaks=0 "$tmp/test" tests/fixtures/replies > "$tmp/out" 2> "$tmp/log"; then
  grep -a "^ok" "$tmp/out" || true
  echo "FAILED at: $(grep -aE '^r[A-Z][A-Za-z]*, ' "$tmp/log" | tail -1)"
  grep -aE "ERROR: AddressSanitizer|runtime error|^    #[0-6] " "$tmp/log" | head -12
  exit 1
fi
cat "$tmp/out"
