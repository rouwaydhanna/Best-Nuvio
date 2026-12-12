// Test of the /v1/trailer/* routes (src/trailer.js) in plain Node, without
// wrangler and without network: the IMDb fetch is a double that records what
// it received.
//
//   node server/recommendations/test-trailer.mjs
import assert from "node:assert/strict";
import { rotaTrailerImdb, rotaTrailerYoutube, consultaImdb } from "./src/trailer.js";

const ok = (name, cond) => { assert.ok(cond, name); console.log("ok", name); };
const U = (s) => new URL("https://rec.exemplo.dev" + s);

// --- IMDb
let requests = [];
const imdb = (status, corpo) => async (alvo, opts) => {
  requests.push({ alvo, opts });
  return new Response(corpo, { status });
};
const RESP = '{"data":{"title":{"primaryVideos":{"edges":[{"node":{"playbackURLs":[{"url":"https://imdb-video.media-imdb.com/x.mp4?Expires=1","videoMimeType":"MP4","videoDefinition":"DEF_720p"}]}}]}}}}';

let r = await rotaTrailerImdb(U("/v1/trailer/imdb?id=tt0903747"), imdb(200, RESP));
ok("imdb: 200 with open CORS", r.status === 200 && r.headers.get("access-control-allow-origin") === "*");
ok("imdb: corpo cru repassado", (await r.text()) === RESP);
ok("imdb: request goes with Referer imdb.com and Accept json",
  requests[0].opts.headers.referer === "https://www.imdb.com/" && requests[0].opts.headers.accept === "application/json");
ok("imdb: query is the client's (api.graphql.imdb.com, the id inside)",
  requests[0].alvo === consultaImdb("tt0903747") && requests[0].alvo.startsWith("https://api.graphql.imdb.com/?query=") &&
  decodeURIComponent(requests[0].alvo).includes('title(id:"tt0903747")'));

requests = [];
for (const bad of ["", "tt", "nm0000001", "tt123\"){x}", "tt0903747&a=b", "tt12345678901"]) {
  r = await rotaTrailerImdb(U("/v1/trailer/imdb?id=" + encodeURIComponent(bad)), imdb(200, RESP));
  assert.equal(r.status, 400, "id " + bad);
}
ok("imdb: id outside tt+digits is refused without asking anything", requests.length === 0);

r = await rotaTrailerImdb(U("/v1/trailer/imdb?id=tt0903747"), imdb(403, "no"));
ok("imdb: 403 from IMDb becomes 502 (doesn't pass on the error page)", r.status === 502);
r = await rotaTrailerImdb(U("/v1/trailer/imdb?id=tt0903747"), async () => { throw new Error("x"); });
ok("imdb: rede caida vira 502", r.status === 502);

// edge cache: the second request does not go out
{
  const map = new Map();
  const cache = { match: async (k) => map.get(k.url)?.clone(), put: async (k, v) => { map.set(k.url, v); } };
  requests = [];
  await rotaTrailerImdb(U("/v1/trailer/imdb?id=tt0903747"), imdb(200, RESP), cache);
  r = await rotaTrailerImdb(U("/v1/trailer/imdb?id=tt0903747"), imdb(200, RESP), cache);
  ok("imdb: cached reply doesn't repeat the request", requests.length === 1 && (await r.text()) === RESP);
}

// --- YouTube
r = rotaTrailerYoutube(U("/v1/trailer/yt?id=dQw4w9WgXcQ&mute=1"));
const html = await r.text();
ok("yt: pagina html", r.status === 200 && /text\/html/.test(r.headers.get("content-type")));
ok("yt: embed with origin and widget_referrer of this origin",
  html.includes("https://www.youtube.com/embed/dQw4w9WgXcQ?") &&
  html.includes("origin=" + encodeURIComponent("https://rec.exemplo.dev")) &&
  html.includes("widget_referrer=" + encodeURIComponent("https://rec.exemplo.dev")));
ok("yt: mudo por padrao e enablejsapi", /mute=1/.test(html) && /enablejsapi=1/.test(html));
ok("yt: sends the origin as Referer", r.headers.get("referrer-policy") === "strict-origin-when-cross-origin" &&
  html.includes('referrerpolicy="strict-origin-when-cross-origin"'));
ok("yt: CSP so deixa o frame do YouTube", /frame-src https:\/\/www\.youtube\.com/.test(r.headers.get("content-security-policy")) &&
  /default-src 'none'/.test(r.headers.get("content-security-policy")));
ok("yt: repassa postMessage nos dois sentidos", html.includes("parent.postMessage(e.data,'*')") &&
  html.includes("p.contentWindow.postMessage(e.data,'https://www.youtube.com')"));
ok("yt: mute=0 desmuta", /mute=0/.test(await rotaTrailerYoutube(U("/v1/trailer/yt?id=dQw4w9WgXcQ&mute=0")).text()));
for (const bad of ["", "abc", "<script>", "dQw4w9WgXcQ\"onload=1", "a".repeat(21)]) {
  const x = rotaTrailerYoutube(U("/v1/trailer/yt?id=" + encodeURIComponent(bad)));
  assert.equal(x.status, 400, "id " + bad);
}
ok("yt: id outside [A-Za-z0-9_-]{6,20} is refused (nothing gets into the html)", true);

console.log("teste-trailer: tudo ok");
