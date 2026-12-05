#!/usr/bin/env bash
# Prepares the LOCAL D1 for `wrangler dev` and for teste.sh.
#
# WHY IT EXISTS. teste.sh always assumed that the identities `nuvio:aaa` and
# `nuvio:bbb` already answered to the tokens `tok-a` and `tok-b` — identity
# verification is the ONLY point of the service that talks to the outside
# network (Trakt / Supabase), and it is short-circuited by writing the session
# straight into the database, which is exactly what the cache would do after
# the first real verification. That seeding lived in the head of whoever wrote
# the test; with five identities (suggestions need a circle of friends) it no
# longer fits in a comment.
#
# IT TOUCHES NOTHING REMOTE. Every call carries `--local`: the database
# changed is the miniflare SQLite in .wrangler/state/, which is born and dies
# with this machine.
#
#   bash servidor/recomendacoes/preparar-local.sh
#   npx wrangler@4 dev --local --port 8799 --config servidor/recomendacoes/wrangler.toml
#   bash servidor/recomendacoes/teste.sh
set -u
cd "$(dirname "$0")/../.."
CFG=servidor/recomendacoes/wrangler.toml
W="npx wrangler@4 d1 execute nuvio-recomendacoes --local --config $CFG"

exec_arquivo() { $W --file "$1" > /tmp/nv-d1.log 2>&1; }
exec_sql()     { $W --command "$1" > /tmp/nv-d1.log 2>&1; }

echo "== esquema"
exec_arquivo servidor/recomendacoes/schema.sql || { tail -20 /tmp/nv-d1.log; exit 1; }

# THE MIGRATIONS MAY FAIL HERE, AND THAT IS EXPECTED. `schema.sql` above
# already creates the table WITH the new columns on an empty database, so the
# ALTER TABLE answers "duplicate column name". On an old database (created by
# an earlier schema.sql) it is the ALTER that does the work. One of the two is
# always redundant, and there is no way to know which without asking the
# database — asking would cost more code than ignoring the error, which can
# only have this cause.
for m in servidor/recomendacoes/migracao-*.sql; do
  echo "== $(basename "$m")"
  exec_arquivo "$m" || echo "   (ja aplicada)"
done

# THE FIVE IDENTITIES. The hash is the SHA-256 of "<via>:<token>", the same one
# quemE() computes; `expira` is far in the future so the test does not depend
# on the clock.
#
#   tok-a -> nuvio:aaa  Henrique    tok-d -> nuvio:ddd  Daniel
#   tok-b -> nuvio:bbb  Gustavo     tok-e -> nuvio:eee  Elisa
#   tok-c -> nuvio:ccc  Carolina    tok-t -> trakt:pedrinho  Pedrinho
#
# THE SIXTH IS A TRAKT ONE, and the difference is not cosmetic: the first
# suggestion source only looks at ids that start with "trakt:" (which is what
# a Trakt slug becomes), so without such an identity that whole branch would go
# untested. Its hash is that of "trakt:tok-t", with the VIA prefix, and the
# request must send `x-nuvio-auth: trakt`.
echo "== sessoes"
exec_sql "
DELETE FROM sessao;
INSERT INTO sessao (hash, id, nome, expira) VALUES
 ('7dff4dfa9cf8d6ef75ac848f15b6e4560baf9b5a27920a28fb9e9a0d0fe56623','nuvio:aaa','Henrique',9999999999),
 ('d5446ac7de7ef1a4d40fedd4e192ed4eca6a73898735cd3da689282d4a3b3a36','nuvio:bbb','Gustavo',9999999999),
 ('95f2937f171b75f0d1591ff4458254979b8b59b982d61595b86862dbe9cbffa0','nuvio:ccc','Carolina',9999999999),
 ('7e4ba5a52843391d31227f027f5313a438abef42894010aa09f2a1a9372fe351','nuvio:ddd','Daniel',9999999999),
 ('8e25cb48137fb326f871eee317e055db8e5e07d62ea06dbbe11c7446d260fc64','nuvio:eee','Elisa',9999999999),
 ('a8cbd03defa6a0b09930e16fb608647fc347f04ede826c7e1ab8a1ac60a22a60','trakt:pedrinho','Pedrinho',9999999999);
" || { tail -20 /tmp/nv-d1.log; exit 1; }

# CLEAN STATE ON EVERY RUN. teste.sh counts recommendations ("B receives 1")
# and runs into the per-pair limit (5 per day): running twice in a row without
# wiping would make the second run fail on a limit that is RIGHT, and a test
# that only passes on the first execution is a test nobody runs.
echo "== zerando dados de teste"
exec_sql "DELETE FROM rec; DELETE FROM contato; DELETE FROM pessoa;" \
  || { tail -20 /tmp/nv-d1.log; exit 1; }

echo "pronto."
