#include "streams.h"
#include "badges.h"
#include "source_badges.h"
#include "source_rank.h"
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

// An isolated token recognizes .DV., DV/HDR and [DV], but never DVD/DVDRip.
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
// Referer/Origin/User-Agent and 200 with them. The parser went into
// behaviorHints only to get bingeGroup, so those headers were discarded and ANY
// addon depending on Referer didn't play, on both targets.
//
// BY HAND, and not with js_text: the key names here are chosen by the ADDON
// (they're HTTP header names), so there's no list of known keys to look for —
// the pairs that exist must be swept. Only depth 1 of "request", which is where
// Stremio's convention puts the headers.
//
// Output in the format net.h accepts: one "Name: value" line per header.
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
  // Sweeps "name":"value" pairs until the key that closes the object. A header
  // value is a string, so a '{' here is unexpected: stops instead of trying to
  // guess.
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
    if (q >= end_pos || *q != '"') break;   // non-string value: not a header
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

// "UNCACHED" AS SAID BY THE ADDON. The marks are the ones addons really
// send: "⏳" is what AIOStreams puts in the name of every uncached source (logs
// 1136, 2191, 2501: "⏳ UHD", "⏳ FHD"; the cached one comes with "⚡"), Torrentio
// writes "[TB download]" / "[RD download]" (the cached one is "[TB+]"), and
// others use "⬇" or the word "uncached". "download]" and not a loose
// "download":
// "WEB-DL"/"Download" appear in cached source titles.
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
    // Pure torrent: no url, with infoHash (at the top or inside clientResolve,
    // as AIOStreams sends). The url is born later, in debrid.
    if (!s.url[0] || strncmp(s.url, "http", 4)) {
      const char *cr = strstr(p, "\"clientResolve\"");
      s.url[0] = 0;
      if (!js_text(p, end_pos, "infoHash", s.infoHash, sizeof s.infoHash) && cr && cr < end_pos)
        js_text(cr, end_pos, "infoHash", s.infoHash, sizeof s.infoHash);
      s.fileIdx = (int)js_num(p, end_pos, "fileIdx", -1);
    }
    // Don't play a cut URL; with no url and no hash there's nothing to play.
    if ((s.infoHash[0] || !strncmp(s.url, "http", 4)) &&
        strlen(s.url) < sizeof s.url - 1) {
      js_text(p, end_pos, "name", s.label2, sizeof s.label2);
      js_text_lines(p, end_pos, "description", s.description, sizeof s.description);
      js_text(p, end_pos, "title", title_text, sizeof title_text);
      snprintf(s.title_text, sizeof s.title_text, "%s", title_text);
      js_text(p, end_pos, "filename", s.file, sizeof s.file);
      js_text(p, end_pos, "videoHash", s.videoHash, sizeof s.videoHash);
      // behaviorHints.bingeGroup — ANCHORED ON THE OBJECT, and not searched
      // loose.
      //
      // Two separate things, and both cost one line:
      //
      // 1. `bh < fim` IS WHAT REALLY MATTERS. strstr sweeps to the end of the
      // document, not to the end of THIS stream: without the guard, a source
      // that
      // doesn't send behaviorHints would inherit the bingeGroup of the NEXT
      // source in the
      // array — and inherit it silently, with the symptom being the app
      // remembering the
      // wrong source on the next episode. Same guard the
      // "clientResolve" just above already uses, and for the same reason.
      // 2. js_text_root_em reads only the DEPTH 1 keys of
      // behaviorHints. behaviorHints has an object inside it
      // (proxyHeaders.request/response, with header names the addon
      // chooses), and the house rule for nested Stremio keys is in
      // js.h: searching loose takes the first occurrence, which isn't always
      // the
      // one you want. In the responses available to inspect here the loose
      // js_text
      // would give the same result; anchoring is safe for free.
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
      source_facts(&s);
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
