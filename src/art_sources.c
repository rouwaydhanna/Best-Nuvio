#include "art_sources.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void af_encode(const char *s, char *dst, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  if (!dst || !n) return;
  for (; s && *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  dst[k] = 0;
}

static int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

const char *af_decode(const char *s, char *dst, size_t n) {
  size_t k = 0;
  if (!s) { if (dst && n) dst[0] = 0; return s; }
  while (*s && *s != '/') {
    char c = *s;
    if (c == '%' && hexval(s[1]) >= 0 && hexval(s[2]) >= 0) {
      c = (char)(hexval(s[1]) * 16 + hexval(s[2]));
      s += 3;
    } else s++;
    if (dst && k + 1 < n) dst[k++] = c;
  }
  if (dst && n) dst[k] = 0;
  return s;
}

// ---------------------------------------------------------------- TMDB
//
// WHY "OTHER" AND NOT THE DEFAULT (measured on 23/09 on 15 titles from the top
// of Cinemeta, comparing the images reduced to 64x36): the metahub background —
// which is the card's on the Cinemeta rows — is ONE of TMDB's backdrops,
// re-encoded (different bytes, same photo). In 3 of 15 it is the default
// backdrop_path itself; Trakt's fanart is TMDB's default in almost all of them.
// That is, "TMDB" and "Trakt" on the highlight showed the card's photo with
// another file. The other textless backdrop is the only TMDB photo that
// coincides only by chance (2 of 15 in the same test).
int af_tmdb_bgs(const char *body_text, const char *avoid,
                   char *default_, size_t np, char *other, size_t no) {
  const char *el;
  char best[160] = "";
  int bestText = 2;
  double bestRating = -1.0, bestVotes = -1.0;
  if (default_ && np) default_[0] = 0;
  if (other && no) other[0] = 0;
  if (!body_text) return 0;
  if (default_ && np) js_text_root(body_text, "backdrop_path", default_, np);
  for (el = js_array(body_text, NULL, "backdrops"); el; el = js_next(js_end(el))) {
    const char *end_pos = js_end(el);
    char path_str[160], language[16];
    int text;
    double rating, votes;
    if (!js_text(el, end_pos, "file_path", path_str, sizeof path_str) || path_str[0] != '/') continue;
    if (default_ && default_[0] && !strcmp(path_str, default_)) continue;
    if (avoid && avoid[0] && !strcmp(path_str, avoid)) continue;
    // iso_639_1 null (or absent) = photo with no written title.
    text = js_text(el, end_pos, "iso_639_1", language, sizeof language) ? 1 : 0;
    rating = js_num(el, end_pos, "vote_average", 0.0);
    votes = js_num(el, end_pos, "vote_count", 0.0);
    if (text < bestText ||
        (text == bestText && (rating > bestRating ||
                                  (rating == bestRating && votes > bestVotes)))) {
      snprintf(best, sizeof best, "%s", path_str);
      bestText = text; bestRating = rating; bestVotes = votes;
    }
  }
  if (!best[0] || !other || !no) return 0;
  snprintf(other, no, "%s", best);
  return 1;
}

// ---------------------------------------------------------------- Kitsu
static int kitsuItem(const char *el, int year, int series2, char *url, size_t n) {
  const char *end_pos = js_end(el), *cap;
  char sub[24] = "", data[16] = "", u[400];
  js_text(el, end_pos, "subtype", sub, sizeof sub);
  js_text(el, end_pos, "startDate", data, sizeof data);
  if (series2 ? !strcmp(sub, "movie") : (sub[0] && strcmp(sub, "movie"))) return 0;
  if (year > 0 && data[0]) {
    int a = atoi(data);
    if (a > 0 && abs(a - year) > 1) return 0;
  }
  cap = strstr(el, "\"coverImage\"");
  if (!cap || cap > end_pos) return 0;
  if (!js_text(cap, end_pos, "large", u, sizeof u) && !js_text(cap, end_pos, "original", u, sizeof u))
    return 0;
  if (strncmp(u, "http", 4)) return 0;
  snprintf(url, n, "%s", u);
  return 1;
}

int af_kitsu_cover(const char *body_text, int year, int series2, char *url, size_t n) {
  const char *el;
  if (url && n) url[0] = 0;
  if (!body_text || !url || !n) return 0;
  el = js_array(body_text, NULL, "data");
  if (el) {
    for (; el; el = js_next(js_end(el)))
      if (*el == '{' && kitsuItem(el, year, series2, url, n)) return 1;
    return 0;
  }
  // /anime/{id}: "data" is a single object.
  el = strstr(body_text, "\"data\"");
  if (!el) return 0;
  el = strchr(el + 6, '{');
  return el ? kitsuItem(el, 0, series2, url, n) : 0;
}

// ---------------------------------------------------------------- AniList
int af_anilist_banner(const char *body_text, int year, char *url, size_t n) {
  const char *m, *sd;
  char u[400];
  if (url && n) url[0] = 0;
  if (!body_text || !url || !n) return 0;
  m = strstr(body_text, "\"Media\"");
  if (!m) return 0;
  if (!js_text(m, NULL, "bannerImage", u, sizeof u) || strncmp(u, "http", 4)) return 0;
  if (year > 0 && (sd = strstr(m, "\"startDate\"")) != NULL) {
    int a = (int)js_num(sd, NULL, "year", 0.0);
    if (a > 0 && abs(a - year) > 1) return 0;
  }
  snprintf(url, n, "%s", u);
  return 1;
}

// ---------------------------------------------------------------- Apple
int af_apple_size(const char *model, int larg, char *url, size_t n) {
  const char *m;
  int alt;
  if (url && n) url[0] = 0;
  if (!model || !url || !n || larg <= 0) return 0;
  m = strstr(model, "{w}x{h}");
  if (!m || strncmp(model, "http", 4)) return 0;
  alt = larg * 9 / 16;
  snprintf(url, n, "%.*s%dx%d.jpg", (int)(m - model), model, larg, alt);
  return 1;
}
