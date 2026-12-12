// XTREAM PROXY FOR SAMSUNG (#112, route POST /v1/xtream, panel url in the
// BODY).
//
// WHY IT EXISTS: on Tizen EVERY `http://` request the app makes dies before
// leaving, and `https://` goes through (D1 log id 1647, Samsung 1.4.1: "servidor
// nao respondeu a lista de canais" (server did not answer the channel list)
// and the http icons from 24horas.cc, with the same server answering CORS).
// It is Tizen's Chromium blocking plain http coming from the app, and most
// Xtream panels only speak http. This worker is https, and from here to the
// panel it is server talking to server: the block does not exist. LG (libcurl)
// still goes direct — only the __EMSCRIPTEN__ branch uses this.
//
// WHAT IT SEES, and hence the rules below: the player_api.php url carries the
// Xtream username and password IN THE QUERY. They pass through here in transit
// and are not stored: no D1, no cache (not even the edge one — response with
// `cache-control: no-store` and no cache.put), and the log only has host and
// action. NEVER log `u`, the built url, nor the fetch e.message (the message
// may carry the url).
//
// WHY POST AND NOT GET: the first version (deploy 748f61f7) was GET ?u=, and
// `wrangler tail` printed the whole INCOMING url — with the credential inside
// u= — before any line of ours. Sanitizing console.log does not help with what
// the platform itself records. In the body, the url appears neither in tail
// nor in Workers Logs. The body is the raw url in text/plain (a CORS "simple"
// type: the XHR does not even preflight) or JSON {"u": "..."}. GET was kept
// ONLY for credential-free images — it is what an old client or a manual test
// sends —, and a u= with username/password is refused without logging (the
// leak already happened on the platform, but at least the panel does not
// receive it and nobody gets used to doing it this way). THE VIDEO DOES NOT
// GO THROUGH HERE: the .m3u8 url goes straight to AVPlay, which is not the
// browser's XHR and does not suffer the block.
//
// TWO MODES, by the url path:
//  - LIST: `/player_api.php` (and `/xmltv.php` NO: the app reads the EPG from
//    other sources, and a path nobody uses is surface with no reason). Only
//    the actions in LISTA_ACOES, and the query is REBUILT with only the known
//    parameters — nothing else the client sends reaches the panel.
//  - IMAGE: any other path, but the response only comes back if the panel
//    says `image/*`. It is the channel icon (stream_icon), which comes http
//    from the same panel or from a CDN of its own. It is not an open page
//    proxy: HTML, JSON and video are refused by type, and the size cap is
//    smaller.
//
// SSRF: the destination must be a PUBLIC host. Refuses localhost, a name
// without a dot, .local/.internal/.lan/.home.arpa, IPv6 literal and private
// IPv4, loopback, CGNAT, link-local (169.254 = cloud metadata) and multicast.
// The URL parser normalizes 2130706433 and 0x7f.1 to 127.0.0.1 before the
// test. Redirects are followed BY HAND (up to 3) so the destination of each
// hop goes through the same sieve. A public name that resolves to a private IP
// (rebinding) is not resolved here: the Workers fetch leaves from Cloudflare's
// network, which does not route to anyone's private network.

const LIST_ACTIONS = new Set([
  "get_live_categories", "get_live_streams",
  "get_vod_categories", "get_vod_streams", "get_vod_info",
  "get_series_categories", "get_series", "get_series_info",
  "get_short_epg",
]);
// Parameters that player_api.php knows and the app (or any Xtream app) uses.
// Everything outside this is discarded on rebuild.
const LIST_PARAMS = ["username", "password", "action", "category_id", "stream_id",
                      "vod_id", "series_id", "limit"];
const LIST_MAX = 20 * 1024 * 1024;  // 20 mil canais dao ~5 MB; 20 e folga
const IMAGE_MAX = 2 * 1024 * 1024;  // icone de canal; 2 MB ja e absurdo
const DEADLINE_MS = 20000;              // o mesmo XT_PRAZO_S do cliente
const SALTOS = 3;
// Player UA: some panels refuse a datacenter/browser UA.
const UA = "VLC/3.0.20 LibVLC/3.0.20";

const CORS = {
  "access-control-allow-origin": "*",
  "access-control-allow-methods": "GET, POST, OPTIONS",
  "cross-origin-resource-policy": "cross-origin",
};

function falha(msg, status) {
  return new Response(JSON.stringify({ erro: msg }), {
    status,
    headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store", ...CORS },
  });
}

// IPv4 in dotted-quad (the URL parser already normalized it) -> private/reserved?
function ipv4Reservado(h) {
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(h);
  if (!m) return false;
  const [a, b] = [Number(m[1]), Number(m[2])];
  return a === 0 || a === 10 || a === 127 || a >= 224 ||
    (a === 100 && b >= 64 && b <= 127) ||   // CGNAT
    (a === 169 && b === 254) ||             // link-local, metadados
    (a === 172 && b >= 16 && b <= 31) ||
    (a === 192 && b === 168) ||
    (a === 192 && b === 0) ||               // 192.0.0.0/24 e 192.0.2.0/24
    (a === 198 && (b === 18 || b === 19));  // benchmark
}

// Returns the validated URL, or null. Only http/https, no user:password@ in
// the authority (it would be another credential traveling), public host.
export function destinoPublico(text_) {
  let u;
  try { u = new URL(text_); } catch { return null; }
  if (u.protocol !== "http:" && u.protocol !== "https:") return null;
  if (u.username || u.password) return null;
  const h = u.hostname.toLowerCase();
  if (!h || h.startsWith("[") || h.includes(":")) return null;   // IPv6 literal
  if (!h.includes(".")) return null;                            // localhost, intranet
  if (/\.(localhost|local|internal|lan|home\.arpa|intranet|corp)$/.test(h)) return null;
  if (ipv4Reservado(h)) return null;
  return u;
}

// Url mode: "lista" (list, with the rebuilt url), "imagem" (image), or null
// (refuse).
export function classificar(u) {
  if (u.pathname === "/player_api.php") {
    const acao = u.searchParams.get("action");
    if (acao !== null && !LIST_ACTIONS.has(acao)) return null;
    const clears = new URL(u.origin + u.pathname);
    for (const k of LIST_PARAMS) {
      const v = u.searchParams.get(k);
      if (v !== null) clears.searchParams.set(k, v);
    }
    return { modo: "lista", url: clears, acao: acao || "info" };
  }
  // The rest of the panel (live/, movie/, series/ = VIDEO, and xmltv/get.php/
  // panel_api itself) is not an image: refuse without even fetching.
  if (/^\/(live|movie|series|timeshift|hls|streaming)\//.test(u.pathname)) return null;
  if (/\.(php|m3u8?|ts|mp4|mkv|avi)$/i.test(u.pathname)) return null;
  return { modo: "imagem", url: u, acao: "imagem" };
}

// Cuts the body at the cap without keeping all of it in the worker's memory.
function limit(corpo, max) {
  let n = 0;
  return corpo.pipeThrough(new TransformStream({
    transform(block, ctl) {
      n += block.byteLength;
      if (n > max) ctl.error(new Error("resposta grande demais"));
      else ctl.enqueue(block);
    },
  }));
}

const BODY_MAX = 4096;   // a url; the client builds at most ~3.3 KB

// The panel url: from the body (POST) or from u= (GET, image only). null + an
// error response when it does not work out.
async function readTarget(req, url) {
  if (req.method === "POST") {
    const cl = Number(req.headers.get("content-length") || 0);
    if (cl > BODY_MAX) return { erro: falha("corpo grande demais", 413) };
    const raw_ = (await req.text()).trim();
    if (raw_.length > BODY_MAX) return { erro: falha("corpo grande demais", 413) };
    let u = raw_;
    if (raw_.startsWith("{")) {
      try { u = String(JSON.parse(raw_)?.u || ""); } catch { return { erro: falha("json invalido", 400) }; }
    }
    return { u, get: false };
  }
  const u = url.searchParams.get("u") || "";
  // Credential in the incoming url: 403 WITHOUT a log, not even of the host.
  if (/username|password/i.test(u)) return { erro: falha("credential in the url: use POST", 403) };
  return { u, get: true };
}

export async function rotaXtream(req, url, fetch_ = fetch) {
  const read = await readTarget(req, url);
  if (read.erro) return read.erro;
  const raw = read.u;
  if (!raw) return falha("sem url", 400);
  let target = destinoPublico(raw);
  if (!target) return falha("destino recusado", 403);
  let tipo = classificar(target);
  if (!tipo) return falha("caminho recusado", 403);
  if (read.get && tipo.modo !== "imagem") return falha("lista so por POST", 405);
  const host = target.host;   // host[:port] — it is what goes to the log, and only

  const ctl = new AbortController();
  const clock = setTimeout(() => ctl.abort(), DEADLINE_MS);
  let r;
  try {
    for (let jump = 0; ; jump++) {
      r = await fetch_(tipo.url.toString(), {
        method: "GET", redirect: "manual", signal: ctl.signal,
        headers: { "user-agent": UA, "accept": "*/*" },
      });
      if (r.status < 300 || r.status >= 400) break;
      const loc = r.headers.get("location");
      if (!loc || jump >= SALTOS) { console.log(`xtream ${host} ${tipo.acao} -> redirect demais`); return falha("redirect demais", 502); }
      // The hop goes through the same sieve, and the mode cannot change: a
      // player_api that redirects to /live/ does not become a video proxy.
      const next = destinoPublico(new URL(loc, tipo.url).toString());
      const t2 = next && classificar(next);
      if (!t2 || t2.modo !== tipo.modo) { console.log(`xtream ${host} ${tipo.acao} -> redirect recusado`); return falha("redirect recusado", 403); }
      tipo = t2;
    }
  } catch (e) {
    clearTimeout(clock);
    const nome = e && e.name === "AbortError" ? "prazo" : "rede";
    console.log(`xtream ${host} ${tipo.acao} -> falha ${nome}`);
    return falha(nome === "prazo" ? "panel did not answer in time" : "painel inacessivel", 504);
  }

  console.log(`xtream ${host} ${tipo.acao} -> ${r.status}`);
  const ct = r.headers.get("content-type") || "";
  const max = tipo.modo === "lista" ? LIST_MAX : IMAGE_MAX;
  if (tipo.modo === "imagem" && r.ok && !/^image\//i.test(ct)) {
    clearTimeout(clock);
    return falha("nao e imagem", 415);
  }
  const cl = Number(r.headers.get("content-length") || 0);
  if (cl > max) { clearTimeout(clock); return falha("resposta grande demais", 502); }
  // The panel's status passes as is (401/403/404/5xx): the client tells
  // "credential refused" from "server down" by the body and the status, as
  // when it went direct. The clock keeps running during the body.
  const corpo = r.body ? limit(r.body, max) : null;
  if (!corpo) clearTimeout(clock);
  return new Response(corpo ? bodyWithDeadline(corpo, clock) : null, {
    status: r.status,
    headers: {
      "content-type": ct || (tipo.modo === "lista" ? "application/json" : "application/octet-stream"),
      "cache-control": "no-store",
      ...CORS,
    },
  });
}

// Releases the clock when the body ends (or fails), so the abort does not
// fire after the response has already gone out in full.
function bodyWithDeadline(corpo, clock) {
  return corpo.pipeThrough(new TransformStream({
    flush() { clearTimeout(clock); },
  }));
}
