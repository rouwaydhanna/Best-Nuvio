// Recommendations between friends for the native Nuvio.
//
// WHY THIS SERVICE EXISTS: Nuvio's Supabase has nothing social. Measured on
// 09/15/2026 on the PostgREST OpenAPI index (`GET /rest/v1/` with the anon
// key): 13 tables and 52 RPCs, none about friends, recommendations or
// notices. And this repository is an unofficial fork — creating a table there
// is not our decision. See PLANO-SOCIAL-RECOMENDACOES.md.
//
// WHAT IT DELIBERATELY DOES NOT STORE: token (only the SHA-256, and for 10
// min), e-mail, IP. The identity is a stable identifier and a display name.

import { rotaXtream } from "./xtream.js";
import { rotaTrailerImdb, rotaTrailerYoutube } from "./trailer.js";

const DIA = 86400;
const RETENCAO = 90 * DIA;
const SESSAO_TTL = 600;          // 10 min de cache da verificacao de identidade
const LIM_DIA = 20;              // recomendacoes enviadas por pessoa por dia
const LIM_PAR = 5;               // ... para a MESMA pessoa
const TEXTO_MAX = 60;
// Cap on the suggestion list. Twenty because the TV draws one row per
// suggestion in a 688px column and nobody scrolls forty names with a remote
// control; and because the friend-of-friend query grows with the SQUARE of the
// size of the contact circle, and a cap in the SQL is cheaper than a cap in
// the client.
const SUG_MAX = 20;
const CODIGO_ABC = "abcdefghijkmnpqrstuvwxyz23456789"; // sem l/o/0/1

const agora = () => Math.floor(Date.now() / 1000);

// Open CORS: the client is the app on the TV (the .wgt skips the check, but
// the same code runs in desktop Chrome in tests) and no route answers
// anything without the Bearer — the origin is not what protects here.
const CORS = {
  "access-control-allow-origin": "*",
  "access-control-allow-headers": "authorization, content-type, x-nuvio-auth, if-none-match",
  "access-control-allow-methods": "GET, POST, OPTIONS",
  "cross-origin-resource-policy": "cross-origin",
};
function json(dados, status = 200, extra = {}) {
  return new Response(JSON.stringify(dados), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", ...CORS, ...extra },
  });
}
const erro = (msg, status) => json({ erro: msg }, status);

async function sha256(s) {
  const b = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s));
  return [...new Uint8Array(b)].map((x) => x.toString(16).padStart(2, "0")).join("");
}

// The TV keyboard is lowercase `a-z0-9` (search.c:106). Anything that does not
// fit in it does not need to get into the database either.
function limparTexto(s) {
  return String(s || "")
    .toLowerCase()
    .replace(/[^a-z0-9 ]+/g, " ")
    .replace(/\s+/g, " ")
    .trim()
    .slice(0, TEXTO_MAX);
}
const limpar = (s, n) => String(s == null ? "" : s).slice(0, n);

// --- Identity ----------------------------------------------------------------
//
// The client says who it thinks it is; the server confirms with whoever issued
// the token. The request body is never trusted for this.

// THE USER-AGENT IS NOT DECORATION, and it is what cost us the first real TV:
// the Workers fetch sends no User-Agent at all, and Trakt answers 403 to a
// request WITHOUT it — the same 403 it would give for a wrong client id.
// Measured with curl: invalid token WITH a user-agent gives 401, the SAME
// request with `-A ""` gives 403.
const UA = "better-nuvio-recomendacoes/1 (+https://github.com/alenkpedro/better-nuvio)";

// `?extended=full` IS NOT DECORATION: without it Trakt returns the user
// without the `images` block, and the profile picture simply does not come.
// trakt.c already asks this way for the same reason (see the users/settings
// call in trakt.c, "the avatar may be WebP on the new Trakt"). The slug, which
// is the identity, comes in both cases — so the missing parameter only cost
// the picture, silently.
async function idTrakt(token, env) {
  const r = await fetch("https://api.trakt.tv/users/settings?extended=full", {
    headers: {
      authorization: `Bearer ${token}`,
      "trakt-api-version": "2",
      "trakt-api-key": env.TRAKT_CLIENT_ID,
      "user-agent": UA,
    },
  });
  if (!r.ok) {
    // THE TRAKT CODE GOES TO THE LOG, and only that. Without this the client sees
    // a 401 from us and there is no way to tell whether the token expired,
    // whether the client id belongs to another application or whether Trakt was
    // down — three different fixes.
    console.log(`trakt /users/settings -> ${r.status}`);
    return null;
  }
  const d = await r.json();
  const slug = d?.user?.ids?.slug || d?.user?.username;
  if (!slug) return null;
  return {
    id: `trakt:${slug}`,
    nome: limpar(d?.user?.name || d?.user?.username || slug, 64),
    // `full` is the largest of the three (full/medium/thumb) and the only one
    // Trakt always fills in. The TV downsizes it in the texture; asking for
    // `thumb` would give a 64px picture stretched over a 56 disc on the 1080p
    // screen.
    avatar: limpar(d?.user?.images?.avatar?.full || "", 512),
  };
}

async function idNuvio(token, env) {
  const r = await fetch(`${env.SUPABASE_URL}/auth/v1/user`, {
    headers: { apikey: env.SUPABASE_ANON_KEY, authorization: `Bearer ${token}`,
               "user-agent": UA },
  });
  if (!r.ok) {
    console.log(`supabase /auth/v1/user -> ${r.status}`);
    return null;
  }
  const d = await r.json();
  if (!d?.id) return null;
  const nome = d?.user_metadata?.name || d?.user_metadata?.full_name || "";
  // NO PICTURE, AND THAT IS FINAL HERE. `/auth/v1/user` returns the account
  // identity, not the profile chosen on the TV — and the Nuvio picture lives in
  // `profiles`, which this service has no permission (nor reason) to read.
  // Guessing `user_metadata.avatar_url` would be inventing a field that was not
  // measured. The client resolves this case, with the initial on a colored
  // disc.
  return { id: `nuvio:${d.id}`, nome: limpar(nome, 64), avatar: "" };
}

async function quemE(req, env) {
  const aut = req.headers.get("authorization") || "";
  const token = aut.startsWith("Bearer ") ? aut.slice(7).trim() : "";
  const via = (req.headers.get("x-nuvio-auth") || "").toLowerCase();
  if (!token || (via !== "trakt" && via !== "nuvio")) return null;

  const hash = await sha256(`${via}:${token}`);
  const t = agora();
  const cache = await env.DB.prepare("SELECT id, nome FROM sessao WHERE hash = ? AND expira > ?")
    .bind(hash, t).first();
  // THE CACHED SESSION CARRIES NO PICTURE, and there is no missing column for
  // that: `avatar: ""` here means "I did not ask just now", and `registrar`
  // only overwrites the stored picture when it comes from a REAL verification.
  // Without this rule, the 10 min of cache would erase everyone's picture.
  if (cache) return { id: cache.id, nome: cache.nome, avatar: "" };

  const quem = via === "trakt" ? await idTrakt(token, env) : await idNuvio(token, env);
  if (!quem) return null;
  await env.DB.prepare(
    "INSERT INTO sessao (hash, id, nome, expira) VALUES (?, ?, ?, ?) " +
    "ON CONFLICT(hash) DO UPDATE SET id = excluded.id, nome = excluded.nome, expira = excluded.expira"
  ).bind(hash, quem.id, quem.nome, t + SESSAO_TTL).run();
  return quem;
}

async function codigoLivre(db) {
  for (let tentativa = 0; tentativa < 8; tentativa++) {
    const bytes = crypto.getRandomValues(new Uint8Array(6));
    const c = [...bytes].map((b) => CODIGO_ABC[b % CODIGO_ABC.length]).join("");
    const ja = await db.prepare("SELECT 1 FROM pessoa WHERE codigo = ?").bind(c).first();
    if (!ja) return c;
  }
  return null;
}

// Registers or updates the person. It is the only point that creates a row in
// `pessoa`.
async function registrar(env, quem) {
  const t = agora();
  // `descobrivel` GOES OUT OF HERE AND DOES NOT COME IN. This function runs on
  // EVERY authenticated request: if it wrote the column, any 60 s poll could
  // undo the person's choice by a client omission. Only `/v1/descobrivel`
  // writes it, which exists for that and does nothing else.
  const ja = await env.DB.prepare(
    "SELECT id, nome, codigo, avatar, descobrivel FROM pessoa WHERE id = ?"
  ).bind(quem.id).first();
  if (ja) {
    let codigo = ja.codigo;
    if (!codigo) {
      codigo = await codigoLivre(env.DB);
      await env.DB.prepare("UPDATE pessoa SET codigo = ? WHERE id = ?").bind(codigo, quem.id).run();
    }
    const nome = quem.nome || ja.nome;
    // SAME RULE AS THE NAME: what came empty does not erase what was stored.
    // A verification served from the session cache arrives without a picture,
    // and a person who changes their picture on Trakt gets the new one on the
    // next real verification.
    const avatar = quem.avatar || ja.avatar || "";
    await env.DB.prepare("UPDATE pessoa SET nome = ?, avatar = ?, visto = ? WHERE id = ?")
      .bind(nome, avatar, t, quem.id).run();
    return { id: quem.id, nome, codigo, avatar, descobrivel: ja.descobrivel ? 1 : 0 };
  }
  const codigo = await codigoLivre(env.DB);
  const avatar = quem.avatar || "";
  // THE `descobrivel` COLUMN DOES NOT APPEAR IN THE INSERT on purpose: the
  // schema's DEFAULT 0 answers for it, and writing it here would give the code
  // the chance to one day insert 1 without anyone having answered the question.
  await env.DB.prepare(
    "INSERT INTO pessoa (id, nome, codigo, avatar, criado, visto) VALUES (?, ?, ?, ?, ?, ?)"
  ).bind(quem.id, quem.nome, codigo, avatar, t, t).run();
  return { id: quem.id, nome: quem.nome, codigo, avatar, descobrivel: 0 };
}

const saoContatos = (db, a, b) =>
  db.prepare("SELECT 1 FROM contato WHERE a = ? AND b = ?").bind(a, b).first();

// --- Rotas -------------------------------------------------------------------

async function rotaContatosLer(env, quem) {
  const r = await env.DB.prepare(
    "SELECT p.id AS id, p.nome AS nome, p.avatar AS avatar FROM contato c " +
    "JOIN pessoa p ON p.id = c.b WHERE c.a = ? ORDER BY p.nome"
  ).bind(quem.id).all();
  return json({
    contatos: (r.results || []).map((x) => ({
      id: x.id,
      nome: x.nome,
      avatar: x.avatar || "",
      origem: x.id.startsWith("trakt:") ? "trakt" : "nuvio",
    })),
  });
}

async function rotaContatosVincular(env, quem, corpo) {
  const codigo = limparTexto(corpo?.codigo).replace(/ /g, "");
  if (codigo.length !== 6) return erro("codigo invalido", 400);
  const outro = await env.DB.prepare("SELECT id, nome FROM pessoa WHERE codigo = ?")
    .bind(codigo).first();
  if (!outro) return erro("codigo nao encontrado", 404);
  if (outro.id === quem.id) return erro("esse codigo e seu", 400);
  const t = agora();
  await env.DB.batch([
    env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(quem.id, outro.id, t),
    env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(outro.id, quem.id, t),
  ]);
  return json({ ok: 1, contato: { id: outro.id, nome: outro.nome } });
}

async function rotaContatoRemover(env, quem, corpo) {
  const outro = limpar(corpo?.id, 96);
  if (!outro) return erro("sem id", 400);
  await env.DB.batch([
    env.DB.prepare("DELETE FROM contato WHERE a = ? AND b = ?").bind(quem.id, outro),
    env.DB.prepare("DELETE FROM contato WHERE a = ? AND b = ?").bind(outro, quem.id),
    env.DB.prepare("DELETE FROM rec WHERE de = ? AND para = ? AND visto = 0").bind(outro, quem.id),
  ]);
  return json({ ok: 1 });
}

// A Trakt friend is already a contact by construction: they follow each other
// there. Instead of forcing a new pairing, the client sends the list of slugs
// that Trakt answered and the server links the ones that already use this
// service. Whoever never opened the app does not become a contact — there is
// nobody to receive.
async function rotaContatosTrakt(env, quem, corpo) {
  if (!quem.id.startsWith("trakt:")) return erro("so para conta trakt", 400);
  const slugs = Array.isArray(corpo?.slugs) ? corpo.slugs.slice(0, 200) : [];
  const ids = slugs.map((s) => `trakt:${limparTexto(s).replace(/ /g, "-")}`)
    .filter((s) => s.length > 6 && s !== quem.id);
  if (!ids.length) return json({ vinculados: 0 });
  const marcas = ids.map(() => "?").join(",");
  const r = await env.DB.prepare(`SELECT id FROM pessoa WHERE id IN (${marcas})`).bind(...ids).all();
  const t = agora();
  const cmds = [];
  for (const x of r.results || []) {
    cmds.push(env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(quem.id, x.id, t));
    cmds.push(env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(x.id, quem.id, t));
  }
  if (cmds.length) await env.DB.batch(cmds);
  return json({ vinculados: (r.results || []).length });
}

// --- "May I appear to other people?" -----------------------------------------
//
// THE ROUTE DOES NOT ACCEPT AN ID, and that absence is the whole mechanism.
// The writer is always `quem.id`, which came out of verifying the token
// against Trakt or Supabase — there is no body field that points to another
// person, so there is no malformed, forged or well-intentioned request that
// turns on a third party's flag. A `{"id":"...","descobrivel":1}` is accepted
// and the `id` is ignored: the effect falls on whoever sent it.
//
// TURNING IT OFF MUST BE AS CHEAP AS TURNING IT ON. It is the same POST with
// 0, with no confirmation and no grace period — and, since the suggestion
// query reads the column on every request, the instant after that the person
// vanished from everyone's suggestions. There is no copy of the "discoverable"
// list anywhere to go stale.
async function rotaDescobrivel(env, quem, corpo) {
  const v = corpo?.descobrivel ? 1 : 0;
  await env.DB.prepare("UPDATE pessoa SET descobrivel = ? WHERE id = ?")
    .bind(v, quem.id).run();
  return json({ ok: 1, descobrivel: v });
}

// --- Suggestions of people to add --------------------------------------------
//
// THE TWO SOURCES, and nothing beyond them. Neither needs new data leaving
// the TV:
//
//   (a) WHO THEY ALREADY FOLLOW ON TRAKT and also use this service. The list
//       of slugs is the SAME one that `/v1/contatos/trakt` already receives
//       today — it is not new information, and Trakt itself publishes it. The
//       difference is what is done with it: there it becomes a contact right
//       away, here it becomes a SUGGESTION that the person accepts.
//
//   (b) FRIEND OF A FRIEND: a JOIN of `contato` with itself. The client sends
//       nothing for this, and could not — it does not know its contacts'
//       contact lists, and never will: what comes back from here is "so and
//       so, reachable through Gustavo", never Gustavo's friend list.
//
// THE `descobrivel = 1` FILTER APPLIES TO BOTH. It could apply only to (b) —
// in (a) the person already follows the other on Trakt and therefore already
// knows they exist. It applies to both anyway, because the question the
// consent screen asks is "do you accept appearing in other people's
// suggestions?" and a silent exception would make that sentence a lie.
//
// COST: (a) is an `IN (...)` over the primary key of `pessoa`, i.e. one lookup
// per requested row, at most 200. (b) walks HER contacts and, for each one,
// THEIR contacts — both legs by the PK of `contato` — and cuts at SUG_MAX. For
// a circle of 20 contacts with 20 contacts each, that is 400 rows examined by
// index. There is no table scan in either one.
async function sugestoesDe(env, quem, corpo) {
  const vistos = new Set([quem.id]);
  const saida = [];

  const slugs = Array.isArray(corpo?.slugs) ? corpo.slugs.slice(0, 200) : [];
  const ids = [...new Set(
    slugs.map((s) => `trakt:${limparTexto(s).replace(/ /g, "-")}`)
         .filter((s) => s.length > 6 && s !== quem.id)
  )];
  if (ids.length) {
    const marcas = ids.map(() => "?").join(",");
    const r = await env.DB.prepare(
      `SELECT p.id AS id, p.nome AS nome, p.avatar AS avatar FROM pessoa p ` +
      `WHERE p.id IN (${marcas}) AND p.descobrivel = 1 ` +
      // ALREADY A CONTACT IS NOT A SUGGESTION. Without this NOT EXISTS the tab would
      // open asking you to add someone who is already in the contact list right
      // above.
      `AND NOT EXISTS (SELECT 1 FROM contato c WHERE c.a = ? AND c.b = p.id) ` +
      `ORDER BY p.nome LIMIT ?`
    ).bind(...ids, quem.id, SUG_MAX).all();
    for (const x of r.results || []) {
      if (vistos.has(x.id)) continue;
      vistos.add(x.id);
      saida.push({ id: x.id, nome: x.nome || "", avatar: x.avatar || "",
                   origem: "trakt", viaNome: "" });
    }
  }

  const r2 = await env.DB.prepare(
    `SELECT p.id AS id, p.nome AS nome, p.avatar AS avatar, ` +
    // THE INTERMEDIARY'S NAME, and only that: it is what the TV row shows
    // ("friend of Gustavo"). MIN() because the GROUP BY collapses several paths
    // to the same person into one, and showing "friend of Gustavo, Marina and 3
    // more" would tell the recipient how many contacts in common exist — which
    // is information about the OTHER two, not about her. COALESCE/NULLIF
    // because someone who never filled in their name on Trakt has an empty
    // `nome` and "friend of" alone says nothing.
    `MIN(COALESCE(NULLIF(v.nome, ''), v.id)) AS viaNome ` +
    `FROM contato c1 ` +
    `JOIN contato c2 ON c2.a = c1.b ` +
    `JOIN pessoa  p  ON p.id = c2.b ` +
    `JOIN pessoa  v  ON v.id = c1.b ` +
    `WHERE c1.a = ? AND c2.b <> ? AND p.descobrivel = 1 ` +
    `AND NOT EXISTS (SELECT 1 FROM contato x WHERE x.a = ? AND x.b = p.id) ` +
    `GROUP BY p.id, p.nome, p.avatar ORDER BY p.nome LIMIT ?`
  ).bind(quem.id, quem.id, quem.id, SUG_MAX).all();
  for (const x of r2.results || []) {
    if (vistos.has(x.id)) continue;
    if (saida.length >= SUG_MAX) break;
    vistos.add(x.id);
    saida.push({ id: x.id, nome: x.nome || "", avatar: x.avatar || "",
                 origem: "amigo", viaNome: x.viaNome || "" });
  }
  return saida.slice(0, SUG_MAX);
}

const rotaSugestoes = async (env, quem, corpo) =>
  json({ sugestoes: await sugestoesDe(env, quem, corpo) });

// Adds ONE suggestion as a contact.
//
// IT RECOMPUTES THE LIST INSTEAD OF TRUSTING THE ID THAT ARRIVED, and it is
// the same function that drew the screen — not a second, similar rule. Without
// this the route would be "link me to any id", and whoever knew (or guessed)
// someone's `nuvio:<sub>` would become their contact without going through a
// code, through Trakt, or through consent. It costs one extra query on a
// request that happens when someone presses OK, not on a poll.
async function rotaContatoSugerido(env, quem, corpo) {
  const alvo = limpar(corpo?.id, 96);
  if (!alvo) return erro("sem id", 400);
  const lista = await sugestoesDe(env, quem, corpo);
  const achado = lista.find((x) => x.id === alvo);
  if (!achado) return erro("nao esta nas suas sugestoes", 403);
  const t = agora();
  await env.DB.batch([
    env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(quem.id, alvo, t),
    env.DB.prepare("INSERT OR IGNORE INTO contato (a, b, criado) VALUES (?, ?, ?)")
      .bind(alvo, quem.id, t),
  ]);
  return json({ ok: 1, contato: { id: alvo, nome: achado.nome } });
}

async function rotaEnviar(env, quem, corpo) {
  const para = limpar(corpo?.para, 96);
  const imdb = limpar(corpo?.imdb, 16);
  if (!para || !/^tt\d+$/.test(imdb)) return erro("para/imdb invalidos", 400);
  if (!(await saoContatos(env.DB, quem.id, para))) return erro("voces nao sao contatos", 403);

  const t = agora();
  const desde = t - DIA;
  const nDia = await env.DB.prepare("SELECT COUNT(*) AS n FROM rec WHERE de = ? AND criado > ?")
    .bind(quem.id, desde).first();
  if ((nDia?.n || 0) >= LIM_DIA) return erro("limite diario", 429);
  const nPar = await env.DB.prepare(
    "SELECT COUNT(*) AS n FROM rec WHERE de = ? AND para = ? AND criado > ?"
  ).bind(quem.id, para, desde).first();
  if ((nPar?.n || 0) >= LIM_PAR) return erro("limite para este amigo", 429);

  const modelo = Number.isInteger(corpo?.modelo) ? corpo.modelo : 0;
  const texto = modelo === -1 ? limparTexto(corpo?.texto) : "";
  if (modelo === -1 && !texto) return erro("texto vazio", 400);

  // THE RATING COMES FROM THE SENDER, in hundredths (83 = 8.3), because only
  // they have the title at hand. Out of range it becomes 0 instead of 400: the
  // client draws "0.0" for any number that arrives, and a send should not die
  // because of a decorative field.
  const nota = Number.isFinite(corpo?.nota) ? Math.round(corpo.nota) : 0;
  const notaOk = nota >= 0 && nota <= 100 ? nota : 0;

  const r = await env.DB.prepare(
    "INSERT INTO rec (de, para, criado, imdb, tipo, titulo, poster, ano, modelo, texto, nota) " +
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"
  ).bind(
    quem.id, para, t, imdb,
    limpar(corpo?.tipo, 8) || "movie",
    limpar(corpo?.titulo, 160),
    limpar(corpo?.poster, 512),
    limpar(corpo?.ano, 16),
    modelo, texto, notaOk
  ).run();
  return json({ ok: 1, id: r.meta?.last_row_id || 0 });
}

async function rotaReceber(env, quem, url, req) {
  const desde = Math.max(0, parseInt(url.searchParams.get("desde") || "0", 10) || 0);
  const r = await env.DB.prepare(
    // `deAvatar` comes from the JOIN and not from the `rec` row: the picture
    // belongs to WHOEVER SENT IT, not to the recommendation, and copying it
    // into `rec` would leave the TV showing the old picture of a friend who
    // changed theirs.
    // COALESCE because the LEFT JOIN finds nobody when the person who sent it
    // was deleted — the row remains valid, it just has no name and no picture.
    "SELECT r.id, r.de, COALESCE(p.nome, '') AS deNome, " +
    "COALESCE(p.avatar, '') AS deAvatar, r.criado, r.imdb, r.tipo, r.titulo, " +
    "r.poster, r.ano, r.modelo, r.texto, r.nota, r.visto " +
    "FROM rec r LEFT JOIN pessoa p ON p.id = r.de " +
    "WHERE r.para = ? AND r.id > ? ORDER BY r.id DESC LIMIT 50"
  ).bind(quem.id, desde).all();
  const itens = r.results || [];
  const maiorId = itens.reduce((m, x) => (x.id > m ? x.id : m), desde);
  const naoVistas = itens.filter((x) => !x.visto).length;

  // Cheap ETag: in the common case (nothing new) the TV spends a 304 and no
  // body. It counts IDs and UNSEEN ones, not the content: changing the profile
  // picture (or the name) of the sender does not invalidate the 304, so the new
  // face only appears on the next recommendation. It is the agreed price of one
  // poll per minute per TV, not an oversight.
  const etag = `"${quem.id.length}-${maiorId}-${naoVistas}"`;
  if (req.headers.get("if-none-match") === etag) {
    return new Response(null, { status: 304, headers: { etag } });
  }
  return json({ cursor: maiorId, novas: naoVistas, itens }, 200, { etag });
}

async function rotaVisto(env, quem, corpo) {
  const ids = (Array.isArray(corpo?.ids) ? corpo.ids : [])
    .map((x) => parseInt(x, 10)).filter(Number.isInteger).slice(0, 100);
  if (!ids.length) return json({ ok: 1, n: 0 });
  const marcas = ids.map(() => "?").join(",");
  const r = await env.DB.prepare(
    `UPDATE rec SET visto = 1 WHERE para = ? AND id IN (${marcas})`
  ).bind(quem.id, ...ids).run();
  return json({ ok: 1, n: r.meta?.changes || 0 });
}

// LOG OF A SESSION THAT DIED (notices.h on the client). It only arrives when
// the person presses "Enviar registro" (Send log): the app never sends it by
// itself. The text already comes without credentials (rede_url_publica on the
// client) and is cut here at 200 KB anyway; it is kept 30 days and goes out in
// the daily cleanup.
const REGISTRO_MAX = 200 * 1024;
const REGISTRO_RETENCAO = 30 * 24 * 3600;
async function rotaRegistro(env, quem, corpo) {
  const versao = String(corpo?.versao || "").slice(0, 32);
  const plataforma = String(corpo?.plataforma || "").slice(0, 16);
  const quando = String(corpo?.quando || "").slice(0, 40);
  let texto = String(corpo?.texto || "");
  if (texto.length > REGISTRO_MAX) texto = texto.slice(texto.length - REGISTRO_MAX);
  const res = await env.DB.prepare(
    "INSERT INTO registro (pessoa, versao, plataforma, quando, texto, criado) VALUES (?, ?, ?, ?, ?, ?)"
  ).bind(quem.id, versao, plataforma, quando, texto, agora()).run();
  // RECEIPT: the TV (avisos_enviar_diagnostico -> extrairRegistroId) only counts
  // the send as done if the body carries the id of the stored row; without it
  // the log said "HTTP 200 (sem recibo desta execucao)" (HTTP 200, no receipt
  // for this run) with the send done.
  // execucao_id comes back echoed so the TV matches the receipt to its run.
  const recibo = { ok: 1, bytes: texto.length, registro_id: res?.meta?.last_row_id ?? null };
  const exec = String(corpo?.execucao_id ?? "").replace(/[^\w-]/g, "").slice(0, 64);
  if (exec) recibo.execucao_id = exec;
  return json(recibo);
}

async function rotaApagar(env, quem, corpo) {
  const id = parseInt(corpo?.id, 10);
  if (!Number.isInteger(id)) return erro("sem id", 400);
  await env.DB.prepare("DELETE FROM rec WHERE id = ? AND para = ?").bind(id, quem.id).run();
  return json({ ok: 1 });
}

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    const rota = url.pathname;

    if (req.method === "OPTIONS") return new Response(null, { status: 204, headers: CORS });
    if (rota === "/v1/saude") return json({ ok: 1, t: agora() });

    // DIAGNOSTIC BUILD (#77, 09/20/2026): a TV that does not even reach the
    // login has no session or Trakt to sign the send, and the owner asked for
    // a build that sends the log by itself. It comes with the token DIAG_TOKEN
    // (a worker secret) and can only do THIS: store a log under the person
    // "diag:<TV mark>". No other route accepts this token.
    if (rota === "/v1/registro" && req.method === "POST" &&
        (req.headers.get("x-nuvio-auth") || "").toLowerCase() === "diagnostico") {
      const aut = req.headers.get("authorization") || "";
      const token = aut.startsWith("Bearer ") ? aut.slice(7).trim() : "";
      if (!env.DIAG_TOKEN || !token || token !== env.DIAG_TOKEN) return erro("nao autenticado", 401);
      let corpo = {};
      try { corpo = JSON.parse((await req.text()).trim() || "{}"); } catch { return erro("json invalido", 400); }
      const tv = String(corpo?.tv || "?").replace(/[^\w.:-]/g, "").slice(0, 64);
      return rotaRegistro(env, { id: "diag:" + tv }, corpo);
    }

    // XTREAM PROXY FOR SAMSUNG (#112): no session, like /v1/noticias, because
    // whoever authenticates is the Xtream panel, with the credential that
    // travels in the url. Rules (allowlist, SSRF, no credential log or cache)
    // and the reason for the route are in xtream.js.
    // The preflight (OPTIONS) is already answered above with CORS * and
    // content-type allowed; the client sends text/plain, which does not even
    // need a preflight.
    if (rota === "/v1/xtream" && (req.method === "POST" || req.method === "GET"))
      return rotaXtream(req, url);

    // TRAILER ON SAMSUNG (#136): the query to IMDb (which requires a Referer) and
    // the page that embeds YouTube with a valid origin. Rules in trailer.js.
    if (rota === "/v1/trailer/imdb" && req.method === "GET") return rotaTrailerImdb(url, fetch, caches.default);
    if (rota === "/v1/trailer/yt" && req.method === "GET") return rotaTrailerYoutube(url);

    // NEWS FOR A TITLE (Agenda, 1.3.11). The Google News search RSS does not
    // send CORS, and on Samsung (wgt on file://) the fetch dies before leaving
    // — 12 of 12 "rede falhou" (network failed) in the 09/21 log. This worker
    // only relays the XML with CORS, with no key and no session: the query is
    // a series title, nothing about the person. 1 h cache at the edge; query
    // limited to 200 characters and only the four parameters the client uses.
    if (rota === "/v1/noticias" && req.method === "GET") {
      const q = (url.searchParams.get("q") || "").slice(0, 200);
      if (!q) return erro("sem consulta", 400);
      const lp = (k, padrao) => (url.searchParams.get(k) || padrao).replace(/[^\w:-]/g, "").slice(0, 12);
      const alvo = "https://news.google.com/rss/search?q=" + encodeURIComponent(q) +
        "&hl=" + lp("hl", "pt-BR") + "&gl=" + lp("gl", "BR") + "&ceid=" + lp("ceid", "BR:pt-419");
      const cache = caches.default;
      const chave = new Request(alvo);
      let r = await cache.match(chave);
      if (!r) {
        // Google returns 503 to Cloudflare's network (measured on the 09/21
        // deploy). Try with a browser UA; if it refuses, Bing News has the
        // same RSS (title/pubDate; the source comes as <News:Source>, which here
        // becomes <source> so the client reads a single format).
        const UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0 Safari/537.36";
        let xml = null;
        try {
          const up = await fetch(alvo, { headers: { "user-agent": UA, "accept": "application/rss+xml,text/xml;q=0.9,*/*;q=0.8" } });
          if (up.ok) xml = await up.text();
        } catch {}
        if (!xml) {
          const lang = lp("hl", "pt-BR"), cc = lp("gl", "BR");
          const bing = "https://www.bing.com/news/search?q=" + encodeURIComponent(q) + "&format=rss&setlang=" + lang + "&cc=" + cc;
          const up2 = await fetch(bing, { headers: { "user-agent": UA } });
          if (!up2.ok) return erro("noticias indisponiveis (" + up2.status + ")", 502);
          xml = (await up2.text()).replace(/<News:Source>/g, "<source>").replace(/<\/News:Source>/g, "</source>");
        }
        r = new Response(xml, { status: 200, headers: {
          "content-type": "application/rss+xml; charset=utf-8", "cache-control": "public, max-age=3600" } });
        await cache.put(chave, r.clone());
      }
      return new Response(r.body, { status: 200, headers: {
        "content-type": "application/rss+xml; charset=utf-8", "cache-control": "public, max-age=3600", ...CORS } });
    }

    const quemBruto = await quemE(req, env);
    if (!quemBruto) return erro("nao autenticado", 401);

    // An EMPTY body is legitimate: `/v1/eu` has nothing to say beyond who is
    // sending, and the C client is not going to build a "{}" just to please the
    // parser.
    let corpo = {};
    if (req.method === "POST") {
      const cru = (await req.text()).trim();
      if (cru) {
        try { corpo = JSON.parse(cru); } catch { return erro("json invalido", 400); }
      }
    }

    // `/v1/eu` is also the registration: a TV's first call creates the person.
    if (rota === "/v1/eu" && req.method === "POST") return json(await registrar(env, quemBruto));

    const quem = await registrar(env, quemBruto);

    if (rota === "/v1/contatos" && req.method === "GET")  return rotaContatosLer(env, quem);
    if (rota === "/v1/contatos" && req.method === "POST") return rotaContatosVincular(env, quem, corpo);
    if (rota === "/v1/contatos/trakt" && req.method === "POST") return rotaContatosTrakt(env, quem, corpo);
    if (rota === "/v1/contatos/remover" && req.method === "POST") return rotaContatoRemover(env, quem, corpo);
    if (rota === "/v1/contatos/sugerido" && req.method === "POST") return rotaContatoSugerido(env, quem, corpo);
    if (rota === "/v1/sugestoes" && req.method === "POST") return rotaSugestoes(env, quem, corpo);
    if (rota === "/v1/descobrivel" && req.method === "POST") return rotaDescobrivel(env, quem, corpo);
    if (rota === "/v1/rec" && req.method === "POST")      return rotaEnviar(env, quem, corpo);
    if (rota === "/v1/rec" && req.method === "GET")       return rotaReceber(env, quem, url, req);
    if (rota === "/v1/rec/visto" && req.method === "POST") return rotaVisto(env, quem, corpo);
    if (rota === "/v1/rec/apagar" && req.method === "POST") return rotaApagar(env, quem, corpo);
    if (rota === "/v1/registro" && req.method === "POST")   return rotaRegistro(env, quem, corpo);

    return erro("rota desconhecida", 404);
  },

  async scheduled(_evt, env) {
    const t = agora();
    await env.DB.batch([
      env.DB.prepare("DELETE FROM rec WHERE criado < ?").bind(t - RETENCAO),
      env.DB.prepare("DELETE FROM sessao WHERE expira < ?").bind(t),
      env.DB.prepare("DELETE FROM registro WHERE criado < ?").bind(t - REGISTRO_RETENCAO),
    ]);
  },
};
