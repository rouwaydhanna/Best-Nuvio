#!/bin/bash
# Saves the Samsung TV's log to a file, without a photo and without a server.
#
# WHY THIS SCRIPT EXISTS: the whole port was investigated by SCREEN PHOTO.
# The panel keeps 34 lines, the beginning scrolls off, and each new question cost
# another trip to the device. The full log was always in the TV's Chromium
# console, which `sdb dlog` carries — what was missing was the ready-made command.
#
#   bash tools/tizen-log.sh 192.168.1.50
#   bash tools/tizen-log.sh 192.168.1.50 tudo     # no filter
#
# Leave it running while you use the TV. Ctrl+C ends it and the file stays.
set -u
IP="${1:-}"
MODE="${2:-nuvio}"
SAIDA="nuvio-tv-$(date +%Y%m%d-%H%M%S).log"

if [ -z "$IP" ]; then
  echo "usage: bash tools/tizen-log.sh <tv-ip> [all]" >&2
  echo "     the IP shows in Network > Network status, on the TV itself" >&2
  exit 1
fi
command -v sdb >/dev/null 2>&1 || {
  echo "sdb not found. It comes with Tizen Studio; it's usually in" >&2
  echo "  ~/tizen-studio/tools/sdb" >&2
  exit 1
}

sdb connect "$IP" >/dev/null 2>&1
sdb devices | grep -q device || { echo "didn't connect to $IP" >&2; exit 1; }
echo "connected. Writing to $SAIDA — use the TV normally, Ctrl+C to stop."

# ConsoleMessage is the TV's Chromium tag; our prefixes come in through it.
# The "tudo" (all) mode is for when the app dies BEFORE printing anything, which is
# when the clue is in the system log and not in ours.
if [ "$MODE" = "tudo" ]; then
  sdb dlog 2>&1 | tee "$SAIDA"
else
  sdb dlog 2>&1 | grep --line-buffered -E \
    "NV-DIAG|NV-ERRO|\[arranque\]|\[mem\]|\[fios\]|\[tex\]|\[video\]|\[dados\]|\[t\]|\[desc\]|FPS=|Aborted|RuntimeError|OOM" \
    | tee "$SAIDA"
fi
