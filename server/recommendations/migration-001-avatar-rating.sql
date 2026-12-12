-- MIGRATION 001 — profile photo of the sender, and the title's IMDb rating.
--
-- O BANCO ESTA NO AR e a TV do dono ja esta registrada nele, entao esta
-- migration is ADDITIVE ONLY: two new columns with DEFAULT, no column
-- renamed, none deleted, no index rebuilt. The rows that already exist
-- get `avatar = ''` and `nota = 0`, which are exactly the two states
-- the client already has to know how to draw anyway (a Nuvio account
-- friend has no photo; a title without a rating shows no badge).
--
-- APPLY TO THE REAL DATABASE, from the repository root:
--
--   npx wrangler@4 d1 execute nuvio-recomendacoes --remote \
--     --config server/recommendations/wrangler.toml \
--     --file server/recommendations/migration-001-avatar-rating.sql
--
-- And to the test's LOCAL D1 (`--local` instead of `--remote`). After it,
-- `npx wrangler@4 deploy` publishes the Worker that uses the columns — in this order:
-- the new code reads `p.avatar` and `r.nota`, and against the old table that is a
-- erro de SQL em TODA sondagem de TODA TV.
--
-- RUN ONLY ONCE. `ALTER TABLE ... ADD COLUMN` has no "IF NOT EXISTS" in
-- SQLite: the second run answers "duplicate column name" and changes
-- nothing. That error is the sign that the migration already ran, not that it broke.

ALTER TABLE pessoa ADD COLUMN avatar TEXT NOT NULL DEFAULT '';
ALTER TABLE rec    ADD COLUMN nota INTEGER NOT NULL DEFAULT 0;
