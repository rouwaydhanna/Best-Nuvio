#include "streams.h"
#include "badges.h"
#include "source_badges.h"
#include "js.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int contains(const char *s, const char *term) {
  for (; *s; s++) if (!strncasecmp(s, term, strlen(term))) return 1;
  return 0;
}

// Token isolado reconhece .DV., DV/HDR e [DV], mas nunca DVD/DVDRip.
static int token(const char *s, const char *t) {
  size_t n = strlen(t);
  const char *p;
  for (p = s; *p; p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) &&
        !strncasecmp(p, t, n) && !isalnum((unsigned char)p[n])) return 1;
  return 0;
}

// CABECALHOS EXIGIDOS PELO ADDON: behaviorHints.proxyHeaders.request.
//
// MEDIDO em 17/09 contra o addon de um relato: o CDN devolve 403 sem
// Referer/Origin/User-Agent e 200 com eles. O parser entrava em behaviorHints
// so para pegar bingeGroup, entao esses cabecalhos eram descartados e QUALQUER
// addon que dependa de Referer ficava sem tocar, nos dois alvos.
//
// A MAO, e nao com js_text: os nomes das chaves aqui sao escolhidos pelo
// ADDON (sao nomes de cabecalho HTTP), entao nao ha lista de chaves conhecidas
// para procurar — e preciso varrer os pares que existirem. So profundidade 1
// de "request", que e onde a convencao do Stremio poe os cabecalhos.
//
// Saida no formato que net.h aceita: uma linha "Nome: valor" por cabecalho.
static void readProxyHeaders(const char *bh, const char *end_pos, char *dst, unsigned size) {
  const char *ph, *rq, *q;
  unsigned u = 0;
  dst[0] = 0;
  ph = strstr(bh, "\"proxyHeaders\"");
  if (!ph || ph >= end_pos) return;
  rq = strstr(ph, "\"request\"");
  if (!rq || rq >= end_pos) return;
  q = strchr(rq, '{');
  if (!q || q >= end_pos) return;
  q++;
  // Varre pares "nome":"valor" ate a chave que fecha o objeto. Valor de
  // cabecalho e string, entao um '{' aqui e coisa que nao se esperava: encerra
  // em vez de tentar adivinhar.
  while (q < end_pos && *q && *q != '}' && *q != '{') {
    char name_str[96], value[320];
    unsigned k;
    const char *f;
    while (q < end_pos && *q && *q != '"' && *q != '}') q++;
    if (q >= end_pos || *q != '"') break;
    q++;
    f = q;
    while (f < end_pos && *f && *f != '"') f++;
    if (f >= end_pos || *f != '"') break;
    k = (unsigned)(f - q);
    if (k >= sizeof name_str) k = sizeof name_str - 1;
    memcpy(name_str, q, k); name_str[k] = 0;
    q = f + 1;
    while (q < end_pos && *q && *q != ':') q++;
    if (q >= end_pos || *q != ':') break;
    q++;
    while (q < end_pos && (*q == ' ' || *q == '\t')) q++;
    if (q >= end_pos || *q != '"') break;   // valor nao-string: nao e cabecalho
    q++;
    f = q;
    while (f < end_pos && *f && *f != '"') f++;
    if (f >= end_pos || *f != '"') break;
    k = (unsigned)(f - q);
    if (k >= sizeof value) k = sizeof value - 1;
    memcpy(value, q, k); value[k] = 0;
    q = f + 1;
    if (name_str[0] && value[0]) {
      int esc = snprintf(dst + u, size - u, "%s%s: %s", u ? "\n" : "", name_str, value);
      if (esc < 0 || (unsigned)esc >= size - u) { dst[u] = 0; break; }
      u += (unsigned)esc;
    }
    while (q < end_pos && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
    if (q < end_pos && *q == ',') q++;
  }
}

// "FORA DE CACHE" DITO PELO ADDON. As marcas sao as que os addons mandam de
// verdade: "⏳" e o que o AIOStreams poe no nome de toda fonte nao cacheada
// (registros 1136, 2191, 2501: "⏳ UHD", "⏳ FHD"; a cacheada vem com "⚡"), o
// Torrentio escreve "[TB download]" / "[RD download]" (a cacheada e "[TB+]"),
// e outros usam "⬇" ou a palavra "uncached". "download]" e nao "download"
// solto: "WEB-DL"/"Download" aparecem em titulo de fonte cacheada.
int stream_text_outside_of_cache(const char *t) {
  if (!t) return 0;
  return strstr(t, "\xe2\x8f\xb3") != NULL          // U+23F3 ⏳
      || strstr(t, "\xe2\xac\x87") != NULL          // U+2B07 ⬇
      || contains(t, " download]") || contains(t, "uncached");
}

int stream_extract(const char *json, const char *provider, Stream **out2) {
  const char *p, *end_pos;
  int n = 0, cap = 0;
  Stream *v = NULL;
  *out2 = NULL;
  if (!json) return 0;
  p = js_array(json, json + strlen(json), "streams");
  while (p && *p == '{') {
    Stream s = {0};
    char title_text[2048] = "", text[5000];
    end_pos = js_end(p);
    if (!end_pos || end_pos <= p) break;
    js_text(p, end_pos, "url", s.url, sizeof s.url);
    if (!s.url[0]) js_text(p, end_pos, "externalUrl", s.url, sizeof s.url);
    s.fileIdx = -1;
    // Torrent puro: sem url, com infoHash (no topo ou dentro de clientResolve,
    // como o AIOStreams manda). A url nasce depois, no debrid.
    if (!s.url[0] || strncmp(s.url, "http", 4)) {
      const char *cr = strstr(p, "\"clientResolve\"");
      s.url[0] = 0;
      if (!js_text(p, end_pos, "infoHash", s.infoHash, sizeof s.infoHash) && cr && cr < end_pos)
        js_text(cr, end_pos, "infoHash", s.infoHash, sizeof s.infoHash);
      s.fileIdx = (int)js_num(p, end_pos, "fileIdx", -1);
    }
    // Nao tocar URL cortada; sem url e sem hash nao ha o que tocar.
    if ((s.infoHash[0] || !strncmp(s.url, "http", 4)) &&
        strlen(s.url) < sizeof s.url - 1) {
      js_text(p, end_pos, "name", s.label2, sizeof s.label2);
      js_text_lines(p, end_pos, "description", s.description, sizeof s.description);
      js_text(p, end_pos, "title", title_text, sizeof title_text);
      snprintf(s.title_text, sizeof s.title_text, "%s", title_text);
      js_text(p, end_pos, "filename", s.file, sizeof s.file);
      js_text(p, end_pos, "videoHash", s.videoHash, sizeof s.videoHash);
      // behaviorHints.bingeGroup — ANCORADO NO OBJETO, e nao procurado solto.
      //
      // Duas coisas separadas, e as duas custam uma linha:
      //
      // 1. `bh < fim` E O QUE IMPORTA DE VERDADE. strstr varre ate o fim do
      //    documento, nao ate o fim DESTE stream: sem a guarda, uma fonte que
      //    nao manda behaviorHints herdaria o bingeGroup da fonte SEGUINTE do
      //    array — e herdaria calada, com o sintoma sendo o app lembrar da
      //    fonte errada no episodio seguinte. Mesma guarda que o
      //    "clientResolve" logo acima ja usa, e pelo mesmo motivo.
      // 2. js_text_root_em le so as chaves de PROFUNDIDADE 1 de
      //    behaviorHints. behaviorHints tem objeto dentro dele
      //    (proxyHeaders.request/response, com nomes de cabecalho que o addon
      //    escolhe), e a regra da casa para chave aninhada de Stremio esta em
      //    js.h: procurar solto pega a primeira ocorrencia, que nem sempre e a
      //    que se quer. Nas respostas que deu para inspecionar aqui o js_text
      //    solto daria o mesmo resultado; ancorar e seguro de graca.
      { const char *bh = strstr(p, "\"behaviorHints\"");
        if (bh && bh < end_pos) {
          js_text_root_em(bh, end_pos, "bingeGroup", s.bingeGroup, sizeof s.bingeGroup);
          readProxyHeaders(bh, end_pos, s.headers, sizeof s.headers);
        } }
      if (!s.description[0]) snprintf(s.description, sizeof s.description, "%s", title_text);
      if (!s.label2[0]) snprintf(s.label2, sizeof s.label2, "%s", provider);
      if (!js_text(p, end_pos, "provider", s.provider, sizeof s.provider))
        snprintf(s.provider, sizeof s.provider, "%s", provider);
      snprintf(s.addonName, sizeof s.addonName, "%s", provider);
      snprintf(text, sizeof text, "%s %s %s %s", s.label2, s.description, title_text, s.file);
      s.height_px = contains(text, "2160") || token(text, "4k") || token(text, "uhd") ? 2160 :
                 contains(text, "1440") ? 1440 : contains(text, "1080") ? 1080 :
                 contains(text, "720") ? 720 : contains(text, "480") ? 480 : 0;
      s.dolbyVision = token(text, "dv") || token(text, "dovi") ||
                      contains(text, "dolby vision") || contains(text, "dolbyvision");
      s.dolbyAtmos = token(text, "atmos");
      s.badges = badges_detect(text);
      s.mp4 = token(text, "mp4") || contains(s.url, ".mp4");
      s.outsideCache = stream_text_outside_of_cache(text);
      { int sd = source_seeders(text);
        if (sd >= 0) { s.seeders = sd; s.hasSeeders = 1; } }
      double bytes = js_num(p, end_pos, "videoSize", 0);
      if (bytes > 0) { s.videoSize=(uint64_t)bytes;s.sizeMB = (long)(bytes / (1024.0 * 1024.0)); }
      else {
        const char *u = strstr(text, " GB");
        double scale = 1024;
        if (!u) { u = strstr(text, " MB"); scale = 1; }
        if (u) {
          const char *ini = u;
          while (ini > text && (isdigit((unsigned char)ini[-1]) || ini[-1] == '.')) ini--;
          if (ini < u) s.sizeMB = (long)(atof(ini) * scale);
        }
      }
      if (n == cap) {
        int new2 = cap ? cap * 2 : 32;
        Stream *tmp = realloc(v, (size_t)new2 * sizeof *tmp);
        if (!tmp) { free(v); return -1; }
        v = tmp; cap = new2;
      }
      v[n++] = s;
    }
    p = js_next(end_pos);
  }
  *out2 = v;
  return n;
}
