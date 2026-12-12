#!/bin/bash
# addons.txt read becomes a USABLE addon (on), not just visible. See the header
# of tests/addonslista.c. Does NOT need the network.
#
#   bash tests/addonslista.sh
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Isrc -ffunction-sections -fdata-sections -Wl,-dead_strip \
       -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 \
       -Wno-deprecated-declarations -Wno-macro-redefined)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# ONLY addons.c: the test calls the file reader and the accessors, which do not touch
# network, SDL or discovery. -dead_strip with per-function sections discards the rest
# of the module, so none of the neighbors needs a stub (same recipe as
# tests/manifest_cache.sh).
#
# The source search also runs here (the cause of the empty sheet, B6/D5), with network,
# parser, cache and i18n doubled in the test itself — see tests/addonslista.c.
# js.c comes in for the #112 case: the channel addon's manifest is read for
# real (capacidadesDoManifesto), because it is what decides the requested type.
cc "${flags[@]}" src/addons.c src/js.c tests/addonslista.c -o /tmp/nuvio-addonslista-tests
out=$(/tmp/nuvio-addonslista-tests)
echo "$out" | grep -v '^\[addons\]' || true
echo "$out" | grep -q 'addonslista: ok'
# a short response with no source goes to the log with the text (the 75 bytes of id 1504)
echo "$out" | grep -qF '[addons] Formato antigo: reply without sources: {"err":"Invalid debrid key"}' \
  || { echo "FAILED: sample of the reply without sources missing from the log"; exit 1; }
echo "$out" | grep -qF '[addons] Fonte e catalogo: reply without sources: {"streams":[]}' \
  || { echo "FAILED: sample of {\"streams\":[]} missing from the log"; exit 1; }
echo "addonslista.sh: ok"
