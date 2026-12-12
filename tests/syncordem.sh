#!/bin/bash
# Issue #125: the home order comes back from the local cache in the real flow of
# sync.c (boot -> profile question -> choice), and the account's response with the
# same order reorders nothing. See the header of tests/syncordem.c. No network.
#
#   bash tests/syncordem.sh
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -pthread -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
       -Wall -Wno-deprecated-declarations -Wno-macro-redefined)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
bin=/tmp/nuvio-syncordem-tests
cc "${flags[@]}" src/sync.c src/cat_order.c src/cat_order_cache.c src/js.c src/jsw.c \
  tests/syncordem.c -o "$bin"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
export NV_T_DIR="$dir"

session() {
  local out
  if ! out=$("$bin" "$@" 2>&1); then echo "$out"; echo "syncordem.sh: FAILED"; exit 1; fi
  echo "$out" | grep -E '^(--|  )|restored|saved|in the account order' || true
  SAIDA="$out"
}

# 1. First time on this TV: nothing saved, chooses 2, the account sends the order.
session 2 livre frio
echo "$SAIDA" | grep -qF '[cat_order] order saved in the local cache (profile 2)' \
  || { echo "FAILED: session 1 didn't write the cache"; exit 1; }
# 2. Next opening, same person, answering after the interrupted cycle.
session 2
echo "$SAIDA" | grep -qF '[cat_order] order restored from the local cache (profile 2)' \
  || { echo "FAILED: session 2 didn't restore the cache"; exit 1; }
# 3. Same person answering with the first cycle still in the air.
session 2 segura
# 4. Switch to profile 1, which never ran on this TV.
session 1 livre frio
# 5. The field log case: saved 1, the person chooses 2 with the thread alive.
session 2 segura
echo "$SAIDA" | grep -qF '[cat_order] order restored from the local cache (profile 2)' \
  || { echo "FAILED: session 5 didn't restore the chosen profile's cache"; exit 1; }
# 6. Saved 2, chooses 1 in the frame where the interrupted thread ended: the
#    full cycle cannot be left for the sync_periodico (5 min).
session 1 tarde
# 7. On profile 1, goes back to 2 with 1's cycle in the air: 1's whole cycle is
#    discarded, and 2's runs.
session troca
echo "$SAIDA" | grep -qF '[sync] profile 1 cycle discarded: the active profile is now ' \
  || { echo "FAILED: session 7 didn't discard profile 1's cycle"; exit 1; }
# 8. Server that does not accept a trakt/simkl credential (400 "Unsupported
#    provider credential"): one question per provider in the session, not one
#    per cycle.
session credencial
echo "$SAIDA" | grep -qF 'not trying again this session' \
  || { echo "FAILED: session 8 didn't note the refusal"; exit 1; }
session addons18
session addons33
echo "syncordem.sh: ok"
