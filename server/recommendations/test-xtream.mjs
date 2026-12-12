// Test of the /v1/xtream route (src/xtream.js) in plain Node, without wrangler
// and without network: the panel fetch is a double that records what it
// received. Covers the path/action allowlist, the query rebuild, the refusal
// of a private destination (SSRF), the redirect sieve, the image type, the
// size cap and — what matters most — that username and password do NOT appear
// in the log.
//
//   node server/recommendations/test-xtream.mjs
import assert from "node:assert/strict";
import { rotaXtream, destinoPublico } from "./src/xtream.js";

const logs = [];
console.log = (...a) => logs.push(a.join(" "));
const USUARIO = "joaozinho", SENHA = "s3nh4Secreta";

let requests = [];
function painel(resp) {
  return async (u, op) => {
    requests.push({ u, op });
    return typeof resp === "function" ? resp(u) : resp;
  };
}
// The client sends POST with the raw url in text/plain (see the top of xtream.js).
const W = "https://w.test/v1/xtream";
const route = (target, fetch) =>
  rotaXtream(new Request(W, { method: "POST", headers: { "content-type": "text/plain" }, body: target }), new URL(W), fetch);
const routeGet = (target, fetch) => {
  const u = new URL(W + "?u=" + encodeURIComponent(target));
  return rotaXtream(new Request(u), u, fetch);
};
const json = (s, st = 200, cab = {}) =>
  new Response(s, { status: st, headers: { "content-type": "application/json", ...cab } });

let r, corpo;

// List: passes, with CORS, no cache, and the query rebuilt with only what is known.
requests = [];
r = await route(`http://painel.exemplo.tv:8080/player_api.php?username=${USUARIO}&password=${SENHA}&action=get_live_streams&extra=injetado`,
  painel(json("[]")));
assert.equal(r.status, 200);
assert.equal(await r.text(), "[]");
assert.equal(r.headers.get("access-control-allow-origin"), "*");
assert.equal(r.headers.get("cache-control"), "no-store");
assert.equal(requests.length, 1);
assert.ok(requests[0].u.startsWith("http://painel.exemplo.tv:8080/player_api.php?"));
assert.ok(!requests[0].u.includes("extra"), "parameter outside the allowlist doesn't reach the panel");
assert.equal(requests[0].op.redirect, "manual");
console.error("ok  lista: repassa, CORS *, no-store, query remontada");

// Login/info (no action) and the other list actions.
for (const acao of ["", "&action=get_live_categories", "&action=get_vod_streams", "&action=get_series_info&series_id=3", "&action=get_short_epg&stream_id=9&limit=4"]) {
  r = await route(`http://p.exemplo.tv/player_api.php?username=a&password=b${acao}`, painel(json("{}")));
  assert.equal(r.status, 200, acao);
}
console.error("ok  list: allowlisted actions");

// Action outside the allowlist and video path: refuse without fetching.
requests = [];
for (const target of [
  "http://p.exemplo.tv/player_api.php?username=a&password=b&action=create_line",
  "http://p.exemplo.tv/panel_api.php?username=a&password=b",
  "http://p.exemplo.tv/xmltv.php?username=a&password=b",
  "http://p.exemplo.tv/get.php?username=a&password=b&type=m3u",
  "http://p.exemplo.tv/live/a/b/1.m3u8",
  "http://p.exemplo.tv/movie/a/b/1.mp4",
  "http://p.exemplo.tv/a/b/1.ts",
]) {
  r = await route(target, painel(json("{}")));
  assert.equal(r.status, 403, target);
}
assert.equal(requests.length, 0, "nothing refused gets out");
console.error("ok  allowlist: action/path outside it and video refused without network");

// SSRF: host privado, loopback, metadados, IPv6, formas numericas, intranet.
for (const h of ["127.0.0.1", "localhost", "10.0.0.5", "172.20.1.1", "192.168.1.20", "169.254.169.254",
                 "100.64.0.1", "0.0.0.0", "[::1]", "[fd00::1]", "2130706433", "0x7f.1", "internal-host.example",
                 "tv.local", "x.internal", "224.0.0.1"]) {
  assert.equal(destinoPublico(`http://${h}:8080/player_api.php`), null, h);
  r = await route(`http://${h}:8080/player_api.php?username=a&password=b`, painel(json("{}")));
  assert.equal(r.status, 403, h);
}
assert.equal(destinoPublico("ftp://p.exemplo.tv/x"), null);
assert.equal(destinoPublico("http://u:s@p.exemplo.tv/x"), null);
assert.equal(requests.length, 0);
assert.ok(destinoPublico("http://172.32.0.1/player_api.php"));   // fora do 172.16/12
assert.ok(destinoPublico("https://8.8.8.8/player_api.php"));
console.error("ok  ssrf: privado, loopback, 169.254, IPv6, numerico e intranet recusados");

// Redirect: follows to a public destination in the same mode; refuses private and video.
requests = [];
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b",
  painel((u) => u.includes("p.exemplo.tv")
    ? new Response(null, { status: 302, headers: { location: "http://lb2.exemplo.tv:25461/player_api.php?username=a&password=b" } })
    : json("{\"ok\":1}")));
assert.equal(r.status, 200);
assert.equal(requests.length, 2);
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b",
  painel(new Response(null, { status: 302, headers: { location: "http://192.168.0.1/player_api.php" } })));
assert.equal(r.status, 403);
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b",
  painel(new Response(null, { status: 302, headers: { location: "http://cdn.exemplo.tv/live/a/b/1.m3u8" } })));
assert.equal(r.status, 403);
console.error("ok  redirect: publico segue, privado e video recusados");

// Panel status passes as is (credential refused, server down).
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b", painel(json("{\"user_info\":{\"auth\":0}}", 401)));
assert.equal(r.status, 401);
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b", painel(json("x", 503)));
assert.equal(r.status, 503);
r = await route("http://p.exemplo.tv/player_api.php?username=a&password=b", async () => { throw new TypeError("falhou http://p.exemplo.tv/?password=" + SENHA); });
assert.equal(r.status, 504);
console.error("ok  upstream: 4xx/5xx passed on, network failure becomes 504");

// Image: only image/*, with a cap.
const png = new Uint8Array([0x89, 0x50, 0x4e, 0x47, 1, 2, 3]);
r = await route("http://24horas.exemplo.cc/logos/espn.png", painel(new Response(png, { headers: { "content-type": "image/png" } })));
assert.equal(r.status, 200);
assert.equal(r.headers.get("content-type"), "image/png");
assert.equal((await r.arrayBuffer()).byteLength, png.length);
r = await route("http://24horas.exemplo.cc/index.html", painel(new Response("<html>", { headers: { "content-type": "text/html" } })));
assert.equal(r.status, 415);
r = await route("http://24horas.exemplo.cc/logo.png", painel(new Response("x", { headers: { "content-type": "image/png", "content-length": String(3 * 1024 * 1024) } })));
assert.equal(r.status, 502);
// No content-length: the cut is on the stream.
const big = new Uint8Array(3 * 1024 * 1024);
r = await route("http://24horas.exemplo.cc/logo.png", painel(new Response(big, { headers: { "content-type": "image/png" } })));
await assert.rejects(r.arrayBuffer());
console.error("ok  imagem: so image/*, teto de 2 MB por cabecalho e por fluxo");

assert.equal((await route("", painel(json("{}")))).status, 400);

// POST with JSON {"u"} is also valid; a giant body is refused.
r = await rotaXtream(new Request(W, { method: "POST", headers: { "content-type": "application/json" },
  body: JSON.stringify({ u: "http://p.exemplo.tv/player_api.php?username=a&password=b" }) }), new URL(W), painel(json("[]")));
assert.equal(r.status, 200);
r = await route("http://p.exemplo.tv/" + "x".repeat(5000), painel(json("{}")));
assert.equal(r.status, 413);
console.error("ok  post: text/plain e JSON {u}; corpo > 4 KB recusado");

// GET: image only. List via GET = 405; credential in u= = 403 with NO log at all.
requests = [];
r = await routeGet("http://24horas.exemplo.cc/logos/espn.png", painel(new Response(png, { headers: { "content-type": "image/png" } })));
assert.equal(r.status, 200);
const before = logs.length;
r = await routeGet(`http://p.exemplo.tv/player_api.php?username=${USUARIO}&password=${SENHA}`, painel(json("[]")));
assert.equal(r.status, 403);
r = await routeGet("http://p.exemplo.tv/logo.png?Password=x", painel(json("[]")));
assert.equal(r.status, 403);
assert.equal(logs.length, before, "refusing a credential in GET doesn't log");
r = await routeGet("http://p.exemplo.tv/player_api.php", painel(json("[]")));
assert.equal(r.status, 405);
assert.equal(requests.length, 1, "so a imagem saiu");
console.error("ok  get: image passes, list 405, credential in url 403 without log");

// No log line has username, password or query.
assert.ok(logs.length > 10, "houve log");
for (const l of logs) {
  assert.ok(!l.includes(USUARIO) && !l.includes(SENHA) && !l.includes("password") && !l.includes("?"), l);
}
console.error("ok  log: " + logs.length + " lines, none with credential or query (e.g.: " + logs[0] + ")");
