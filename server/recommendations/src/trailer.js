// TRAILER ON SAMSUNG (#136). Two routes without a session, like /v1/noticias:
// nothing about the person passes through here, only the public id of a video.
//
// /v1/trailer/imdb?id=tt123  The IMDb GraphQL API answers 403 without
//   `Referer: https://www.imdb.com/` and does not send CORS for the origin of
//   a wgt (file://, "null"): the TV's fetch dies before leaving. The MP4 it
//   returns, on the other hand, plays from anywhere without a Referer (206
//   measured from the Mac on 09/24/2026) — only the QUESTION needs to go
//   through here. The response goes raw (the client already knows how to read
//   it, trailer_imdb.c) and stays 6 h at the edge: the signed URL is valid for
//   ~7 days.
//
// /v1/trailer/yt?id=XXXX&mute=1  Page that embeds the YouTube player. A direct
//   embed from a wgt goes without a Referer and without a valid origin, and
//   YouTube refuses with "Video player configuration error" (error 153). Here
//   the player iframe is born inside an https page of this worker, with
//   `origin` and `widget_referrer` of this origin and a Referrer-Policy that
//   sends the origin. The page only relays postMessage in both directions
//   (player <-> app), so the IFrame API keeps telling the app `onReady`/
//   `onStateChange`/`onError`.

const ID_IMDB = /^tt\d{5,10}$/;
const ID_YT = /^[A-Za-z0-9_-]{6,20}$/;

const CORS = {
  "access-control-allow-origin": "*",
  "cross-origin-resource-policy": "cross-origin",
};

export function consultaImdb(id) {
  // The same query as src/trailer_imdb.c, so the response has the same format.
  const q = `{title(id:"${id}"){primaryVideos(first:1){edges{node{name{value}playbackURLs{url videoMimeType videoDefinition}}}}}}`;
  return "https://api.graphql.imdb.com/?query=" + encodeURIComponent(q);
}

export async function rotaTrailerImdb(url, fetch_ = fetch, cache = null) {
  const id = url.searchParams.get("id") || "";
  if (!ID_IMDB.test(id)) return new Response('{"erro":"id invalido"}', { status: 400, headers: { "content-type": "application/json", ...CORS } });
  const target = consultaImdb(id);
  const key = cache ? new Request(target) : null;
  let r = cache ? await cache.match(key) : null;
  if (!r) {
    let up;
    try {
      up = await fetch_(target, { headers: { accept: "application/json", referer: "https://www.imdb.com/" } });
    } catch {
      return new Response('{"erro":"imdb inalcancavel"}', { status: 502, headers: { "content-type": "application/json", ...CORS } });
    }
    if (!up.ok) return new Response(`{"erro":"imdb ${up.status}"}`, { status: 502, headers: { "content-type": "application/json", ...CORS } });
    const body_ = (await up.text()).slice(0, 64 * 1024);
    r = new Response(body_, { status: 200, headers: { "content-type": "application/json; charset=utf-8", "cache-control": "public, max-age=21600" } });
    if (cache) await cache.put(key, r.clone());
  }
  return new Response(r.body, { status: 200, headers: { "content-type": "application/json; charset=utf-8", "cache-control": "public, max-age=21600", ...CORS } });
}

export function paginaYoutube(id, mute, origin_) {
  const o = encodeURIComponent(origin_);
  const src = "https://www.youtube.com/embed/" + id + "?autoplay=1&mute=" + (mute ? 1 : 0) +
    "&controls=0&enablejsapi=1&rel=0&modestbranding=1&playsinline=1&iv_load_policy=3&fs=0&disablekb=1" +
    "&origin=" + o + "&widget_referrer=" + o;
  return `<!doctype html><html><head><meta charset="utf-8"><meta name="referrer" content="strict-origin-when-cross-origin">
<style>html,body{margin:0;height:100%;background:#000;overflow:hidden}iframe{position:absolute;inset:0;border:0;width:100%;height:100%}</style></head>
<body><iframe id="p" src="${src}" allow="autoplay; encrypted-media" referrerpolicy="strict-origin-when-cross-origin" tabindex="-1"></iframe>
<script>(function(){var p=document.getElementById('p');
window.addEventListener('message',function(e){
if(e.source===p.contentWindow){try{parent.postMessage(e.data,'*')}catch(x){}return}
if(e.source===parent&&typeof e.data==='string'){try{p.contentWindow.postMessage(e.data,'https://www.youtube.com')}catch(x){}}
});})();</script></body></html>`;
}

export function rotaTrailerYoutube(url) {
  const id = url.searchParams.get("id") || "";
  if (!ID_YT.test(id)) return new Response("id invalido", { status: 400, headers: { "content-type": "text/plain", ...CORS } });
  const mute = url.searchParams.get("mute") !== "0";
  return new Response(paginaYoutube(id, mute, url.origin), {
    status: 200,
    headers: {
      "content-type": "text/html; charset=utf-8",
      "cache-control": "public, max-age=86400",
      "referrer-policy": "strict-origin-when-cross-origin",
      "content-security-policy": "default-src 'none'; frame-src https://www.youtube.com; script-src 'unsafe-inline'; style-src 'unsafe-inline'",
    },
  });
}
