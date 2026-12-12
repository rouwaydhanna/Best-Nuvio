-- Logs of a session that died, sent by the person with the "Send
-- log" button (notices.h in the client). No token, no IP: the text is the app log,
-- which already goes out without credentials. 30-day retention in the daily cleanup.
CREATE TABLE IF NOT EXISTS registro (
  id         INTEGER PRIMARY KEY AUTOINCREMENT,
  pessoa     TEXT NOT NULL,
  versao     TEXT NOT NULL DEFAULT '',
  plataforma TEXT NOT NULL DEFAULT '',
  quando     TEXT NOT NULL DEFAULT '',
  texto      TEXT NOT NULL DEFAULT '',
  criado     INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS registro_criado ON registro (criado);
