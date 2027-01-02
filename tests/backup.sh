#!/bin/bash
# The copy of the setup that survives a reinstall. See tests/backup.c. Then a question about
# every file the app writes: is it the person's own choice (KEEP in backup.c), or does it
# come back by itself? A new file name in src fails here until it has an answer.
#
#   bash tests/backup.sh
set -eu
cd "$(dirname "$0")/.."
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nv-backup-XXXXXX")"
service=
trap 'kill $service 2>/dev/null || true; rm -rf "$tmp"' EXIT
mkdir "$tmp/tv"
cc -O1 -g -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -Isrc -I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -I/usr/include/SDL2 \
  src/backup.c src/tvstore.c src/seal.c src/data.c src/net.c src/net_url.c src/js.c tests/backup.c -o "$tmp/backup" \
  $(sdl2-config --libs) -lm -lpthread -ldl -lz
# The app's own service, on a pretend TV (tests/webos).
NODE_PATH=tests/webos DB8_FILE="$tmp/db" NUVIO_PLUGIN_TEST=1 NUVIO_PLUGIN_PORT=28564 NUVIO_PLUGIN_FETCH_PORT=28565 \
  node plugin-service/src/index.js >"$tmp/service.log" 2>&1 & service=$!
export NV_SERVICE=http://127.0.0.1:28564 no_proxy=127.0.0.1 NO_PROXY=127.0.0.1
"$tmp/backup" "$tmp/tv" "$tmp/db" > "$tmp/log" 2>&1 || { cat "$tmp/log" "$tmp/service.log"; exit 1; }
tail -1 "$tmp/log"

# Not copied, and why (a number or a word filled in later is written 1):
left='
sessao.txt sessao-viva.txt cliente.txt perfil.txt perfis.txt setup-of.txt setup-forget.txt devmode.txt  # this installation and its session
progresso.txt watch-progress-v3.json recomendacoes.txt recomendacoes-eu.txt recomendacoes-cursor.txt recomendacoes-cartao.txt  # the account, Trakt or the friends service has them
home-catalog-settings-p1.json agenda.txt agenda-p1.txt addons-recomendados.txt  # asked for again
title-about.txt origlang.txt noticias-1-en.txt frases-1.txt imdb-notas.bin vitrine-imdb.txt explorar-mapa.txt disponivel.txt guia-cache.bin guia-cache-p1.bin home-estado-v1.txt home-estado-1-p1.txt corviva.txt home-releases.txt  # caches
nord-servers.txt live-list-1.txt live-list-new.txt live-guide.bin live-guide-text.txt  # the channels and what is on, and where NordVPN is: read again from the sources
face-photos.txt face-looks.txt film-colors-1.txt scene-books.txt scene-book-1.txt  # learned from the pictures, and learned again
fake-sources.txt  # found out by playing them, and found out again
screensaver-seen.txt  # which titles the screensaver showed last: written at every picture, and only an order
falha.txt falha-term.txt dolby-test.txt film-start.txt diagnostico-otimizacao.txt aviso-log.txt speed.txt film-weight.txt  # about a crash or a measurement
trakt-pending.txt  # places on their way to Trakt: two days at most, and another TV would send them twice
trakt-ratings-pending.txt  # the same, for ratings
trakt.txt trakt-fluxo.txt trakt-fluxo-p1.txt simkl.txt  # from before there were profiles, or a link half made
novidades-*.txt salvos-intro.txt recintro-social.txt trailer-1310.txt atualizacao-vista.txt  # cards already seen, of versions long gone
'
bad=0
for n in $(grep -rhoE '"[a-zA-Z0-9%._-]+\.(txt|json|bin)"' src/*.c src/*.h | tr -d '"' | sort -u); do
  case "$n" in %*) continue ;; esac                           # built from a name that is on its own elsewhere
  f="$(sed -E 's/%[-.0-9]*[dsxu]/1/g' <<<"$n")"
  "$tmp/backup" keeps "$f" && continue
  found=0; set -f
  while read -r line; do
    for l in ${line%%#*}; do
      # shellcheck disable=SC2254
      case "$f" in $l) found=1 ;; esac
    done
  done <<<"$left"
  set +f
  if [ $found = 0 ]; then echo "$n: neither in KEEP (src/backup.c) nor among what is left out (tests/backup.sh)"; bad=1; fi
done
exit $bad
