#include "art_size.h"
#include <stdio.h>
#include <string.h>

// `original` has no fixed width (3840 on the backdrop, 2000 on the poster, 1920
// or 3840 on the metahub still): it counts as larger than any variant.
#define ORIGINAL 1000000

// "original" -> ORIGINAL, "wNNN" -> NNN, anything else (the profile's hNNN,
// unknown token) -> 0, which means "do not touch".
static int widthOfToken(const char *t, size_t n) {
  size_t i;
  int v = 0;
  if (n == 8 && !strncmp(t, "original", 8)) return ORIGINAL;
  if (n < 2 || n > 6 || t[0] != 'w') return 0;
  for (i = 1; i < n; i++) {
    if (t[i] < '0' || t[i] > '9') return 0;
    v = v * 10 + (t[i] - '0');
  }
  return v;
}

// The smallest on the ladder that covers the ceiling, if it is at least 1.5x
// smaller than the current one. 0 = stays as it is.
static int choose(const int *ladder, int n, int current, int limit) {
  int i;
  for (i = 0; i < n; i++)
    if (ladder[i] >= limit)
      return current >= ladder[i] + ladder[i] / 2 ? ladder[i] : 0;
  return 0;
}

static int swap(const char *url, const char *tok, size_t nTok,
                  const char *new_one, char *out2, size_t size) {
  int r = snprintf(out2, size, "%.*s%s%s", (int)(tok - url), url, new_one, tok + nTok);
  return r > 0 && (size_t)r < size;
}

// The host must come right after the scheme: "algo.com/?u=https://image.tmdb..."
// is not TMDB's.
static const char *afterOfHost(const char *url, const char *host) {
  const char *p;
  if (!strncmp(url, "https://", 8)) p = url + 8;
  else if (!strncmp(url, "http://", 7)) p = url + 7;
  else return NULL;
  return strncmp(p, host, strlen(host)) ? NULL : p + strlen(host);
}

static int tmdb(const char *url, int limit, char *out2, size_t size) {
  static const int LADDER[] = { 300, 780, 1280 };
  const char *tok = afterOfHost(url, "image.tmdb.org/t/p/"), *end_pos;
  int current, new2;
  char new_one[16];
  if (!tok || !(end_pos = strchr(tok, '/'))) return 0;
  current = widthOfToken(tok, (size_t)(end_pos - tok));
  if (!current) return 0;
  new2 = choose(LADDER, 3, current, limit);
  if (!new2) return 0;
  snprintf(new_one, sizeof new_one, "w%d", new2);
  return swap(url, tok, (size_t)(end_pos - tok), new_one, out2, size);
}

// episodes.metahub.space/<tt>/<season>/<episode>/<size>.jpg — the ladder that
// hero_art.h describes: w780 780x439, w1280 1280x720, original whatever the
// source has.
static int episode2(const char *url, int limit, char *out2, size_t size) {
  static const int LADDER[] = { 780, 1280 };
  const char *p = afterOfHost(url, "episodes.metahub.space/"), *tok, *point;
  int bars = 0, current, new2;
  char new_one[16];
  if (!p || strchr(p, '?')) return 0;
  for (tok = p; *tok; tok++) if (*tok == '/') bars++;
  if (bars != 3) return 0;
  tok = strrchr(p, '/') + 1;
  point = strchr(tok, '.');
  if (!point || strncmp(point, ".jpg", 4)) return 0;
  current = widthOfToken(tok, (size_t)(point - tok));
  if (!current) return 0;
  new2 = choose(LADDER, 2, current, limit);
  if (!new2) return 0;
  snprintf(new_one, sizeof new_one, "w%d", new2);
  return swap(url, tok, (size_t)(point - tok), new_one, out2, size);
}

// images.metahub.space/background/<size>/<tt>/img: small is 480x270 and the
// rest is the same 1920x1080. Background only: the metahub's poster and logo
// have no measured ladder.
static int bgMetahub(const char *url, int limit, char *out2, size_t size) {
  static const char *BIG[] = { "medium", "big", "large", "original" };
  const char *tok = afterOfHost(url, "images.metahub.space/background/"), *end_pos;
  size_t i;
  if (!tok || limit > 480 || !(end_pos = strchr(tok, '/'))) return 0;
  for (i = 0; i < sizeof BIG / sizeof BIG[0]; i++)
    if ((size_t)(end_pos - tok) == strlen(BIG[i]) && !strncmp(tok, BIG[i], strlen(BIG[i])))
      return swap(url, tok, (size_t)(end_pos - tok), "small", out2, size);
  return 0;
}

int art_size_url(const char *url, int limit, char *out2, size_t size) {
  if (!url || !out2 || !size || limit <= 0) return 0;
  return tmdb(url, limit, out2, size) ||
         episode2(url, limit, out2, size) ||
         bgMetahub(url, limit, out2, size);
}
