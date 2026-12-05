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
MODO="${2:-nuvio}"
SAIDA="nuvio-tv-$(date +%Y%m%d-%H%M%S).log"

if [ -z "$IP" ]; then
  echo "uso: bash tools/tizen-log.sh <ip-da-tv> [tudo]" >&2
  echo "     o IP aparece em Rede > Estado da rede, na propria TV" >&2
  exit 1
fi
command -v sdb >/dev/null 2>&1 || {
  echo "sdb nao encontrado. Ele vem com o Tizen Studio; costuma ficar em" >&2
  echo "  ~/tizen-studio/tools/sdb" >&2
  exit 1
}

sdb connect "$IP" >/dev/null 2>&1
sdb devices | grep -q device || { echo "nao conectou em $IP" >&2; exit 1; }
echo "conectado. Gravando em $SAIDA — use a TV normalmente, Ctrl+C para parar."

# ConsoleMessage is the TV's Chromium tag; our prefixes come in through it.
# The "tudo" (all) mode is for when the app dies BEFORE printing anything, which is
# when the clue is in the system log and not in ours.
if [ "$MODO" = "tudo" ]; then
  sdb dlog 2>&1 | tee "$SAIDA"
else
  sdb dlog 2>&1 | grep --line-buffered -E \
    "NV-DIAG|NV-ERRO|\[arranque\]|\[mem\]|\[fios\]|\[tex\]|\[video\]|\[dados\]|\[t\]|\[desc\]|FPS=|Aborted|RuntimeError|OOM" \
    | tee "$SAIDA"
fi
