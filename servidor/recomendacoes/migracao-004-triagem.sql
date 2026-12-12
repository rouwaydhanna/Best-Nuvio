-- State of the automatic triage of logs (tools/triagem.py, run by the
-- Action .github/workflows/triagem.yml). It lives HERE, and not in the repository,
-- because the repository is public and the logs carry person ids; what
-- goes to GitHub is only the aggregate (counts per pattern/version/platform).
--
-- One row per (run, pattern, version, platform). `ultimo_log` is the highest
-- registro.id the run read: the next one starts from it.
CREATE TABLE IF NOT EXISTS triagem (
  id          INTEGER PRIMARY KEY AUTOINCREMENT,
  criado      INTEGER NOT NULL,
  ultimo_log  INTEGER NOT NULL,
  padrao      TEXT NOT NULL,
  versao      TEXT NOT NULL DEFAULT '',
  plataforma  TEXT NOT NULL DEFAULT '',
  ocorrencias INTEGER NOT NULL DEFAULT 0,
  pessoas     INTEGER NOT NULL DEFAULT 0,
  issue       INTEGER,
  estado      TEXT NOT NULL DEFAULT 'novo'
);
CREATE INDEX IF NOT EXISTS triagem_padrao ON triagem (padrao, versao);
CREATE INDEX IF NOT EXISTS triagem_ultimo ON triagem (ultimo_log);
