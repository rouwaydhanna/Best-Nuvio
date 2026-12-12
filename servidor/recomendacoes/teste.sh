#!/usr/bin/env bash
# End-to-end test against `wrangler dev --local`.
#
# Identity is the ONLY point that talks to the outside network (Trakt /
# Supabase); here it is short-circuited by writing the session straight into
# the local D1, which is what the cache would do after the first verification.
# The rest of the service is genuinely exercised. WHO WRITES THESE SESSIONS is
# preparar-local.sh, which must run first — without it no token in this file
# exists and EVERYTHING answers 401:
#
#   bash servidor/recomendacoes/preparar-local.sh
#   npx wrangler@4 dev --local --port 8799 --config servidor/recomendacoes/wrangler.toml
#   bash servidor/recomendacoes/teste.sh
#
# THE AVATAR HAS NO WAY IN HERE, and that is why it has a door of its own: the
# picture is only stored when the server VERIFIES the identity against Trakt,
# and verification is exactly what this test short-circuits. Pass the path of
# the local D1 SQLite in NV_D1 and the test seeds the picture by hand to
# exercise the `deAvatar` JOIN; without it, those two checks are SKIPPED and
# the rest runs the same.
#
#   NV_D1=servidor/recomendacoes/.wrangler/state/v3/d1/miniflare-D1DatabaseObject/<hash>.sqlite \
#     bash servidor/recomendacoes/teste.sh
set -u
BASE="${1:-http://127.0.0.1:8799}"
NV_D1="${NV_D1:-}"
A=(-H "authorization: Bearer tok-a" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
B=(-H "authorization: Bearer tok-b" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
# C, D and E exist for the friend-of-friend circle: C knows D, D knows E, and E
# can only be suggested to C if HE has accepted appearing. P is a TRAKT one, for
# the other suggestion branch (see preparar-local.sh).
C=(-H "authorization: Bearer tok-c" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
D=(-H "authorization: Bearer tok-d" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
E=(-H "authorization: Bearer tok-e" -H "x-nuvio-auth: nuvio" -H "content-type: application/json")
P=(-H "authorization: Bearer tok-t" -H "x-nuvio-auth: trakt" -H "content-type: application/json")
ok=0; falhou=0
checa() { # name, expected, got
  if [ "$2" = "$3" ]; then ok=$((ok+1)); printf 'ok   %s\n' "$1"
  else falhou=$((falhou+1)); printf 'FAILED %s\n  expected: %s\n  got:      %s\n' "$1" "$2" "$3"; fi
}

checa "no token gives 401" 401 "$(curl -s -o /dev/null -w '%{http_code}' "$BASE/v1/rec")"

eu_a=$(curl -s -X POST "${A[@]}" "$BASE/v1/eu")
eu_b=$(curl -s -X POST "${B[@]}" "$BASE/v1/eu")
cod_b=$(printf '%s' "$eu_b" | sed -E 's/.*"codigo":"([a-z0-9]{6})".*/\1/')
checa "codigo de 6 chars" 6 "${#cod_b}"

checa "non-contact doesn't receive" 403 "$(curl -s -o /dev/null -w '%{http_code}' -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0111161","titulo":"Shawshank"}' "$BASE/v1/rec")"

curl -s -X POST "${A[@]}" -d "{\"codigo\":\"$cod_b\"}" "$BASE/v1/contatos" > /dev/null
checa "A sees B in the list" 1 "$(curl -s "${A[@]}" "$BASE/v1/contatos" | grep -c 'nuvio:bbb')"
checa "vinculo e simetrico" 1 "$(curl -s "${B[@]}" "$BASE/v1/contatos" | grep -c 'nuvio:aaa')"

checa "envio aceito" 1 "$(curl -s -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0111161","tipo":"movie","titulo":"Shawshank","ano":"1994","modelo":2,"nota":93}' \
  "$BASE/v1/rec" | grep -c '"ok":1')"

r=$(curl -s -D /tmp/rec.h "${B[@]}" "$BASE/v1/rec?desde=0")
checa "B recebe 1" 1 "$(printf '%s' "$r" | grep -c '"novas":1')"
checa "titulo chegou" 1 "$(printf '%s' "$r" | grep -c 'Shawshank')"
# THE RATING TRAVELS WITH THE RECOMMENDATION, in hundredths. It is NOT looked
# up in the recipient's catalog — the title may not be there, which is
# precisely the case a recommendation covers.
checa "nota chegou em centesimos" 1 "$(printf '%s' "$r" | grep -c '"nota":93')"
# THE PICTURE FIELD ALWAYS EXISTS, even when empty: the client tells "no
# picture" from "field absent" to decide between the picture and the initial on
# the colored disc, and a key that disappears depending on the data would leave
# the TV without that answer.
checa "photo field exists" 1 "$(printf '%s' "$r" | grep -c '"deAvatar":""')"
checa "contato tem campo de foto" 1 "$(curl -s "${A[@]}" "$BASE/v1/contatos" \
  | grep -c '"avatar":""')"
etag=$(grep -i '^etag:' /tmp/rec.h | tr -d '\r' | cut -d' ' -f2)
checa "304 with the same etag" 304 "$(curl -s -o /dev/null -w '%{http_code}' "${B[@]}" \
  -H "if-none-match: $etag" "$BASE/v1/rec?desde=0")"

id=$(printf '%s' "$r" | sed -E 's/.*"itens":\[\{"id":([0-9]+).*/\1/')
curl -s -X POST "${B[@]}" -d "{\"ids\":[$id]}" "$BASE/v1/rec/visto" > /dev/null
checa "marked as seen" 1 "$(curl -s "${B[@]}" "$BASE/v1/rec?desde=0" | grep -c '"novas":0')"

checa "texto livre e limpo" 1 "$(curl -s -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0111161","modelo":-1,"texto":"OLHA ISSO!!! <script>alert(1)</script>"}' \
  "$BASE/v1/rec" | grep -c '"ok":1')"
# The cleanup does not "escape" markup: it drops everything that is not a-z0-9
# or space, so what remains of a <script> is loose letters, with no sign of
# markup. That is why the test looks for the EXACT text, not the word.
checa "texto guardado em a-z0-9" 1 "$(curl -s "${B[@]}" "$BASE/v1/rec?desde=0" \
  | grep -c '"texto":"olha isso script alert 1 script"')"
checa "no trace of markup" 0 "$(curl -s "${B[@]}" "$BASE/v1/rec?desde=0" | grep -c '[<>]')"

# OUT-OF-RANGE RATING BECOMES 0 AND THE SEND GOES THROUGH. It is decorative:
# dropping a whole recommendation because of a field that only paints a badge
# would be trading a wrong badge for a function that does not work.
curl -s -o /dev/null -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt1375666","titulo":"Origem","nota":9999}' "$BASE/v1/rec"
checa "out-of-range rating becomes 0" 1 "$(curl -s "${B[@]}" "$BASE/v1/rec?desde=0" \
  | grep -c '"titulo":"Origem","poster":"","ano":"","modelo":0,"texto":"","nota":0')"

if [ -n "$NV_D1" ] && command -v sqlite3 > /dev/null 2>&1; then
  sqlite3 "$NV_D1" \
    "UPDATE pessoa SET avatar = 'https://walter.trakt.tv/a/1a2b3c.jpg' WHERE id = 'nuvio:aaa';"
  checa "a foto de quem mandou chega em deAvatar" 1 \
    "$(curl -s "${B[@]}" "$BASE/v1/rec?desde=0" | grep -c 'walter.trakt.tv/a/1a2b3c.jpg')"
  checa "the photo also shows in the contact list" 1 \
    "$(curl -s "${B[@]}" "$BASE/v1/contatos" | grep -c 'walter.trakt.tv/a/1a2b3c.jpg')"
  sqlite3 "$NV_D1" "UPDATE pessoa SET avatar = '' WHERE id = 'nuvio:aaa';"
else
  printf 'skipped  deAvatar filled (set NV_D1 to the local D1 sqlite)\n'
fi

checa "imdb invalido recusado" 400 "$(curl -s -o /dev/null -w '%{http_code}' -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"nao-e-imdb"}' "$BASE/v1/rec")"

for _ in 1 2 3 4 5; do curl -s -o /dev/null -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0068646","titulo":"Poderoso Chefao"}' "$BASE/v1/rec"; done
checa "limite por par barra" 429 "$(curl -s -o /dev/null -w '%{http_code}' -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0068646"}' "$BASE/v1/rec")"

curl -s -X POST "${B[@]}" -d '{"id":"nuvio:aaa"}' "$BASE/v1/contatos/remover" > /dev/null
checa "bloquear corta o envio" 403 "$(curl -s -o /dev/null -w '%{http_code}' -X POST "${A[@]}" \
  -d '{"para":"nuvio:bbb","imdb":"tt0111161"}' "$BASE/v1/rec")"

# --- APPEARING TO OTHER PEOPLE, AND THE SUGGESTIONS --------------------------
#
# The circle: C knows D by code, D knows E by code. Nobody has accepted
# appearing yet, so the right answer to "who could I add?" is
# NOBODY — and that is the first thing checked.

eu_c=$(curl -s -X POST "${C[@]}" "$BASE/v1/eu")
eu_d=$(curl -s -X POST "${D[@]}" "$BASE/v1/eu")
eu_e=$(curl -s -X POST "${E[@]}" "$BASE/v1/eu")
eu_p=$(curl -s -X POST "${P[@]}" "$BASE/v1/eu")
cod_d=$(printf '%s' "$eu_d" | sed -E 's/.*"codigo":"([a-z0-9]{6})".*/\1/')
cod_e=$(printf '%s' "$eu_e" | sed -E 's/.*"codigo":"([a-z0-9]{6})".*/\1/')

# THE DEFAULT IS NOT TO APPEAR. If this check fails, the migration went in
# without the DEFAULT 0 or someone started writing the column on registration —
# and in both cases everyone who already used the service became visible
# without having answered anything.
checa "whoever registers starts not discoverable" 1 \
  "$(printf '%s' "$eu_c" | grep -c '"descobrivel":0')"
checa "and it holds for whoever comes through trakt too" 1 \
  "$(printf '%s' "$eu_p" | grep -c '"descobrivel":0')"

curl -s -o /dev/null -X POST "${C[@]}" -d "{\"codigo\":\"$cod_d\"}" "$BASE/v1/contatos"
curl -s -o /dev/null -X POST "${D[@]}" -d "{\"codigo\":\"$cod_e\"}" "$BASE/v1/contatos"

# E IS A FRIEND OF D, WHO IS A FRIEND OF C — but E did not accept appearing.
# C's list must come back empty. This is the check that separates "suggestion"
# from "list of everyone who uses the app".
checa "non-discoverable doesn't appear in suggestions" 1 \
  "$(curl -s -X POST "${C[@]}" -d '{}' "$BASE/v1/sugestoes" | grep -c '"sugestoes":\[\]')"

# NOBODY TURNS ON ANYONE ELSE'S FLAG. C sends E's id in the body; the route
# has no such field, so the effect falls on WHOEVER SENT IT.
curl -s -o /dev/null -X POST "${C[@]}" -d '{"id":"nuvio:eee","descobrivel":1}' \
  "$BASE/v1/descobrivel"
checa "C doesn't turn on E's flag" 1 \
  "$(curl -s -X POST "${E[@]}" "$BASE/v1/eu" | grep -c '"descobrivel":0')"
checa "o pedido caiu sobre o proprio C" 1 \
  "$(curl -s -X POST "${C[@]}" "$BASE/v1/eu" | grep -c '"descobrivel":1')"
curl -s -o /dev/null -X POST "${C[@]}" -d '{"descobrivel":0}' "$BASE/v1/descobrivel"

# Agora E aceita, por conta propria.
checa "E aceita aparecer" 1 "$(curl -s -X POST "${E[@]}" -d '{"descobrivel":1}' \
  "$BASE/v1/descobrivel" | grep -c '"descobrivel":1')"
sug_c=$(curl -s -X POST "${C[@]}" -d '{}' "$BASE/v1/sugestoes")
checa "E appears as a friend of a friend" 1 "$(printf '%s' "$sug_c" | grep -c 'nuvio:eee')"
checa "the suggestion says where it came from" 1 "$(printf '%s' "$sug_c" | grep -c '"origem":"amigo"')"
# THE INTERMEDIARY'S NAME IS WHAT THE TV WRITES on the row ("friend of
# Daniel"). Without it the suggestion would be a loose name, which is what makes
# someone refuse.
checa "e por quem" 1 "$(printf '%s' "$sug_c" | grep -c '"viaNome":"Daniel"')"
# D IS ALREADY C'S CONTACT: suggesting again someone who is already in the
# contact list right above is the easiest defect to commit in this JOIN.
checa "whoever is already a contact doesn't become a suggestion" 0 "$(printf '%s' "$sug_c" | grep -c 'nuvio:ddd')"
checa "I don't suggest myself" 0 "$(printf '%s' "$sug_c" | grep -c 'nuvio:ccc')"

# THE TRAKT BRANCH. C sends the slugs of whoever they follow — the SAME list
# that /v1/contatos/trakt already receives. Pedrinho uses the service and still
# does not appear until he accepts.
checa "followed on trakt without accepting doesn't appear" 0 \
  "$(curl -s -X POST "${C[@]}" -d '{"slugs":["pedrinho","fulano"]}' "$BASE/v1/sugestoes" \
     | grep -c 'trakt:pedrinho')"
curl -s -o /dev/null -X POST "${P[@]}" -d '{"descobrivel":1}' "$BASE/v1/descobrivel"
sug_t=$(curl -s -X POST "${C[@]}" -d '{"slugs":["pedrinho","fulano"]}' "$BASE/v1/sugestoes")
checa "followed on trakt who accepted appears" 1 "$(printf '%s' "$sug_t" | grep -c 'trakt:pedrinho')"
checa "and comes marked as trakt" 1 "$(printf '%s' "$sug_t" | grep -c '"origem":"trakt"')"

# ADD IN ONE ACTION, and only someone who was in the person's own suggestion
# list. Any id — here A's, which has no relation to C — is refused with 403
# even though it is a valid and existing id.
checa "adicionar sugestao vincula" 1 "$(curl -s -X POST "${C[@]}" \
  -d '{"id":"trakt:pedrinho","slugs":["pedrinho"]}' "$BASE/v1/contatos/sugerido" \
  | grep -c '"ok":1')"
checa "e o vinculo e simetrico" 1 \
  "$(curl -s "${P[@]}" "$BASE/v1/contatos" | grep -c 'nuvio:ccc')"
checa "id outside the suggestions is refused" 403 \
  "$(curl -s -o /dev/null -w '%{http_code}' -X POST "${C[@]}" \
     -d '{"id":"nuvio:aaa"}' "$BASE/v1/contatos/sugerido")"

# REVOKING TAKES YOU OUT OF EVERYONE'S SUGGESTIONS, instantly. There is no
# copy of the list anywhere: the query reads the column on every request.
curl -s -o /dev/null -X POST "${E[@]}" -d '{"descobrivel":0}' "$BASE/v1/descobrivel"
checa "revoking removes from the suggestions" 0 \
  "$(curl -s -X POST "${C[@]}" -d '{}' "$BASE/v1/sugestoes" | grep -c 'nuvio:eee')"
checa "and also from D's, who was the common contact" 0 \
  "$(curl -s -X POST "${D[@]}" -d '{}' "$BASE/v1/sugestoes" | grep -c 'nuvio:eee')"
# WHOEVER REVOKES LOSES NO CONTACT. The flag governs appearing in other
# people's suggestions, and nothing more — turning it off cannot undo a link
# that the two people already accepted.
checa "revoking doesn't undo a contact" 1 \
  "$(curl -s "${E[@]}" "$BASE/v1/contatos" | grep -c 'nuvio:ddd')"

printf '\n%d ok, %d falharam\n' "$ok" "$falhou"
[ "$falhou" -eq 0 ]
