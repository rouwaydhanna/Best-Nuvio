#include "streams.h"
#include "badges.h"
#include "js.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int contem(const char *s, const char *termo) {
  for (; *s; s++) if (!strncasecmp(s, termo, strlen(termo))) return 1;
  return 0;
}

// A standalone token recognizes .DV., DV/HDR and [DV], but never DVD/DVDRip.
static int token(const char *s, const char *t) {
  size_t n = strlen(t);
  const char *p;
  for (p = s; *p; p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) &&
        !strncasecmp(p, t, n) && !isalnum((unsigned char)p[n])) return 1;
  return 0;
}

// HEADERS REQUIRED BY THE ADDON: behaviorHints.proxyHeaders.request.
//
// MEASURED on 17/09 against a report's addon: the CDN returns 403 without
// Referer/Origin/User-Agent and 200 with them. The parser entered behaviorHints
// only to pick up bingeGroup, so these headers were discarded and ANY
// addon that depends on Referer would not play, on both targets.
//
// BY HAND, and not with js_texto: the key names here are chosen by the
// ADDON (they are HTTP header names), so there is no list of known keys
// to look for — the pairs that exist have to be swept. Only depth 1
// of "request", which is where the Stremio convention puts the headers.
//
// Output in the format rede.h accepts: one "Name: value" line per header.
static void lerProxyHeaders(const char *bh, const char *fim, char *dst, unsigned tam) {
  const char *ph, *rq, *q;
  unsigned u = 0;
  dst[0] = 0;
  ph = strstr(bh, "\"proxyHeaders\"");
  if (!ph || ph >= fim) return;
  rq = strstr(ph, "\"request\"");
  if (!rq || rq >= fim) return;
  q = strchr(rq, '{');
  if (!q || q >= fim) return;
  q++;
  // Sweeps "name":"value" pairs up to the key that closes the object. A header
  // value is a string, so a '{' here is something unexpected: it stops
  // instead of trying to guess.
  while (q < fim && *q && *q != '}' && *q != '{') {
    char nome[96], valor[320];
    unsigned k;
    const char *f;
    while (q < fim && *q && *q != '"' && *q != '}') q++;
    if (q >= fim || *q != '"') break;
    q++;
    f = q;
    while (f < fim && *f && *f != '"') f++;
    if (f >= fim || *f != '"') break;
    k = (unsigned)(f - q);
    if (k >= sizeof nome) k = sizeof nome - 1;
    memcpy(nome, q, k); nome[k] = 0;
    q = f + 1;
    while (q < fim && *q && *q != ':') q++;
    if (q >= fim || *q != ':') break;
    q++;
    while (q < fim && (*q == ' ' || *q == '\t')) q++;
    if (q >= fim || *q != '"') break;   // non-string value: not a header
    q++;
    f = q;
    while (f < fim && *f && *f != '"') f++;
    if (f >= fim || *f != '"') break;
    k = (unsigned)(f - q);
    if (k >= sizeof valor) k = sizeof valor - 1;
    memcpy(valor, q, k); valor[k] = 0;
    q = f + 1;
    if (nome[0] && valor[0]) {
      int esc = snprintf(dst + u, tam - u, "%s%s: %s", u ? "\n" : "", nome, valor);
      if (esc < 0 || (unsigned)esc >= tam - u) { dst[u] = 0; break; }
      u += (unsigned)esc;
    }
    while (q < fim && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
    if (q < fim && *q == ',') q++;
  }
}

// "NOT CACHED" AS SAID BY THE ADDON. The marks are the ones addons really send:
// "⏳" is what AIOStreams puts in the name of every uncached source
// (records 1136, 2191, 2501: "⏳ UHD", "⏳ FHD"; the cached one comes with "⚡"), Torrentio
// writes "[TB download]" / "[RD download]" (the cached one is "[TB+]"),
// and others use "⬇" or the word "uncached". "download]" and not a bare "download":
// "WEB-DL"/"Download" appear in the title of cached sources.
int stream_texto_fora_de_cache(const char *t) {
  if (!t) return 0;
  return strstr(t, "\xe2\x8f\xb3") != NULL          // U+23F3 ⏳
      || strstr(t, "\xe2\xac\x87") != NULL          // U+2B07 ⬇
      || contem(t, " download]") || contem(t, "uncached");
}

int stream_extrair(const char *json, const char *provedor, Stream **saida) {
  const char *p, *fim;
  int n = 0, cap = 0;
  Stream *v = NULL;
  *saida = NULL;
  if (!json) return 0;
  p = js_array(json, json + strlen(json), "streams");
  while (p && *p == '{') {
    Stream s = {0};
    char titulo[2048] = "", texto[5000];
    fim = js_fim(p);
    if (!fim || fim <= p) break;
    js_texto(p, fim, "url", s.url, sizeof s.url);
    if (!s.url[0]) js_texto(p, fim, "externalUrl", s.url, sizeof s.url);
    s.fileIdx = -1;
    // Pure torrent: no url, with infoHash (at the top or inside clientResolve,
    // as AIOStreams sends it). The url is born later, in debrid.
    if (!s.url[0] || strncmp(s.url, "http", 4)) {
      const char *cr = strstr(p, "\"clientResolve\"");
      s.url[0] = 0;
      if (!js_texto(p, fim, "infoHash", s.infoHash, sizeof s.infoHash) && cr && cr < fim)
        js_texto(cr, fim, "infoHash", s.infoHash, sizeof s.infoHash);
      s.fileIdx = (int)js_num(p, fim, "fileIdx", -1);
    }
    // Do not play a truncated URL; with no url and no hash there is nothing to play.
    if ((s.infoHash[0] || !strncmp(s.url, "http", 4)) &&
        strlen(s.url) < sizeof s.url - 1) {
      js_texto(p, fim, "name", s.rotulo, sizeof s.rotulo);
      js_texto_linhas(p, fim, "description", s.descricao, sizeof s.descricao);
      js_texto(p, fim, "title", titulo, sizeof titulo);
      snprintf(s.titulo, sizeof s.titulo, "%s", titulo);
      js_texto(p, fim, "filename", s.arquivo, sizeof s.arquivo);
      // behaviorHints.bingeGroup — ANCHORED TO THE OBJECT, and not searched loosely.
      //
      // Two separate things, and both cost one line:
      //
      // 1. `bh < fim` IS WHAT REALLY MATTERS. strstr sweeps to the end of the
      //    document, not to the end of THIS stream: without the guard, a source that
      //    does not send behaviorHints would inherit the bingeGroup of the NEXT source in the
      //    array — and would inherit it silently, with the symptom being the app remembering the
      //    wrong source on the next episode. Same guard that the
      //    "clientResolve" just above already uses, and for the same reason.
      // 2. js_texto_raiz_em reads only the DEPTH 1 keys of
      //    behaviorHints. behaviorHints has an object inside it
      //    (proxyHeaders.request/response, with header names that the addon
      //    chooses), and the house rule for a nested Stremio key is in
      //    js.h: searching loosely catches the first occurrence, which is not always
      //    the one you want. In the responses we could inspect here the loose js_texto
      //    would give the same result; anchoring is safe for free.
      { const char *bh = strstr(p, "\"behaviorHints\"");
        if (bh && bh < fim) {
          js_texto_raiz_em(bh, fim, "bingeGroup", s.bingeGroup, sizeof s.bingeGroup);
          lerProxyHeaders(bh, fim, s.cabecalhos, sizeof s.cabecalhos);
        } }
      if (!s.descricao[0]) snprintf(s.descricao, sizeof s.descricao, "%s", titulo);
      if (!s.rotulo[0]) snprintf(s.rotulo, sizeof s.rotulo, "%s", provedor);
      if (!js_texto(p, fim, "provider", s.provedor, sizeof s.provedor))
        snprintf(s.provedor, sizeof s.provedor, "%s", provedor);
      snprintf(s.addonNome, sizeof s.addonNome, "%s", provedor);
      snprintf(texto, sizeof texto, "%s %s %s %s", s.rotulo, s.descricao, titulo, s.arquivo);
      s.altura = contem(texto, "2160") || token(texto, "4k") || token(texto, "uhd") ? 2160 :
                 contem(texto, "1440") ? 1440 : contem(texto, "1080") ? 1080 :
                 contem(texto, "720") ? 720 : contem(texto, "480") ? 480 : 0;
      s.dolbyVision = token(texto, "dv") || token(texto, "dovi") ||
                      contem(texto, "dolby vision") || contem(texto, "dolbyvision");
      s.dolbyAtmos = token(texto, "atmos");
      s.badges = badges_detectar(texto);
      s.mp4 = token(texto, "mp4") || contem(s.url, ".mp4");
      s.foraCache = stream_texto_fora_de_cache(texto);
      double bytes = js_num(p, fim, "videoSize", 0);
      if (bytes > 0) s.tamanhoMB = (long)(bytes / (1024.0 * 1024.0));
      else {
        const char *u = strstr(texto, " GB");
        double escala = 1024;
        if (!u) { u = strstr(texto, " MB"); escala = 1; }
        if (u) {
          const char *ini = u;
          while (ini > texto && (isdigit((unsigned char)ini[-1]) || ini[-1] == '.')) ini--;
          if (ini < u) s.tamanhoMB = (long)(atof(ini) * escala);
        }
      }
      if (n == cap) {
        int nova = cap ? cap * 2 : 32;
        Stream *tmp = realloc(v, (size_t)nova * sizeof *tmp);
        if (!tmp) { free(v); return -1; }
        v = tmp; cap = nova;
      }
      v[n++] = s;
    }
    p = js_prox(fim);
  }
  *saida = v;
  return n;
}
