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
cc "${flags[@]}" src/sync.c src/catordem.c src/catordemcache.c src/js.c src/jsw.c \
  tests/syncordem.c -o "$bin"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
export NV_T_DIR="$dir"

sessao() {
  local saida
  if ! saida=$("$bin" "$@" 2>&1); then echo "$saida"; echo "syncordem.sh: FALHOU"; exit 1; fi
  echo "$saida" | grep -E '^(--|  )|restaurada|guardada|ordem da conta' || true
  SAIDA="$saida"
}

# 1. First time on this TV: nothing saved, chooses 2, the account sends the order.
sessao 2 livre frio
echo "$SAIDA" | grep -qF '[catordem] ordem guardada no cache local (perfil 2)' \
  || { echo "FALHOU: sessao 1 nao gravou o cache"; exit 1; }
# 2. Next opening, same person, answering after the interrupted cycle.
sessao 2
echo "$SAIDA" | grep -qF '[catordem] ordem restaurada do cache local (perfil 2)' \
  || { echo "FALHOU: sessao 2 nao restaurou o cache"; exit 1; }
# 3. Same person answering with the first cycle still in the air.
sessao 2 segura
# 4. Switch to profile 1, which never ran on this TV.
sessao 1 livre frio
# 5. The field log case: saved 1, the person chooses 2 with the thread alive.
sessao 2 segura
echo "$SAIDA" | grep -qF '[catordem] ordem restaurada do cache local (perfil 2)' \
  || { echo "FALHOU: sessao 5 nao restaurou o cache do perfil escolhido"; exit 1; }
# 6. Saved 2, chooses 1 in the frame where the interrupted thread ended: the
#    full cycle cannot be left for the sync_periodico (5 min).
sessao 1 tarde
# 7. On profile 1, goes back to 2 with 1's cycle in the air: 1's whole cycle is
#    discarded, and 2's runs.
sessao troca
echo "$SAIDA" | grep -qF '[sync] ciclo do perfil 1 descartado' \
  || { echo "FALHOU: sessao 7 nao descartou o ciclo do perfil 1"; exit 1; }
# 8. Server that does not accept a trakt/simkl credential (400 "Unsupported
#    provider credential"): one question per provider in the session, not one
#    per cycle.
sessao credencial
echo "$SAIDA" | grep -qF 'nao tento de novo nesta sessao' \
  || { echo "FALHOU: sessao 8 nao anotou a recusa"; exit 1; }
sessao addons18
sessao addons33
echo "syncordem.sh: ok"
