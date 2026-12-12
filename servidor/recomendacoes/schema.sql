-- Esquema do servico de recomendacoes entre amigos.
-- Nothing here stores a token, e-mail or IP: only the person's stable identifier.

CREATE TABLE IF NOT EXISTS pessoa (
  id     TEXT PRIMARY KEY,          -- "trakt:<slug>" | "nuvio:<sub>"
  nome   TEXT NOT NULL DEFAULT '',
  codigo TEXT UNIQUE,               -- 6 chars a-z0-9, para pareamento
  -- PROFILE PHOTO, captured during identity verification and never sent
  -- by the client: who says what someone looks like is whoever issued the token.
  -- Empty is the NORMAL state of a Nuvio account (Supabase returns no photo on
  -- verification) — the TV falls back to the initial on a colored disc, like profile_picker.c.
  avatar TEXT NOT NULL DEFAULT '',
  -- "I AGREE TO APPEAR TO OTHER PEOPLE". 0 = no, and 0 is everyone's
  -- default, including whoever was already in the database before the column existed (see
  -- migracao-002). It only becomes 1 through an authenticated POST /v1/descobrivel WITH THE
  -- PERSON'S OWN TOKEN — the route accepts no third-party id, so there is no
  -- possible request that turns on another person's flag.
  --
  -- WHAT IT GOVERNS, and only this: whether the person may APPEAR in someone's
  -- suggestion list. It doesn't govern receiving recommendations, doesn't govern being
  -- found by pairing code (whoever gives out the code already chose to be
  -- found) and doesn't govern the contact list they already have.
  descobrivel INTEGER NOT NULL DEFAULT 0,
  criado INTEGER NOT NULL,
  visto  INTEGER NOT NULL
);

-- Simetrico de proposito: vincular grava as DUAS linhas, bloquear apaga as
-- duas. Ler "somos contatos?" vira um SELECT de chave primaria.
CREATE TABLE IF NOT EXISTS contato (
  a      TEXT NOT NULL,
  b      TEXT NOT NULL,
  criado INTEGER NOT NULL,
  PRIMARY KEY (a, b)
);

CREATE TABLE IF NOT EXISTS rec (
  id     INTEGER PRIMARY KEY AUTOINCREMENT,
  de     TEXT NOT NULL,
  para   TEXT NOT NULL,
  criado INTEGER NOT NULL,
  imdb   TEXT NOT NULL,
  tipo   TEXT NOT NULL DEFAULT 'movie',
  titulo TEXT NOT NULL DEFAULT '',
  poster TEXT NOT NULL DEFAULT '',
  ano    TEXT NOT NULL DEFAULT '',
  modelo INTEGER NOT NULL DEFAULT 0,   -- indice do template; -1 = texto livre
  texto  TEXT NOT NULL DEFAULT '',
  -- IMDb RATING IN HUNDREDTHS (83 = 8.3), like the CatItem's `nota`. It travels WITH
  -- the recommendation because the receiver may not have the title in their catalog —
  -- which is exactly the case a recommendation covers. 0 = unknown.
  nota   INTEGER NOT NULL DEFAULT 0,
  visto  INTEGER NOT NULL DEFAULT 0,
  aberto INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS rec_para ON rec(para, id);
CREATE INDEX IF NOT EXISTS rec_de   ON rec(de, criado);

-- Identity verification cache. Without it every TV would hit Trakt (or the
-- Nuvio Supabase) once a minute just to say who it is. Stores the SHA-256
-- do token, nunca o token.
CREATE TABLE IF NOT EXISTS sessao (
  hash   TEXT PRIMARY KEY,
  id     TEXT NOT NULL,
  nome   TEXT NOT NULL DEFAULT '',
  expira INTEGER NOT NULL
);

-- See migracao-003-registro.sql (log of a session that died).
