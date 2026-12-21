#include "art_fallback.h"
#include <pthread.h>
#include "discovery.h"
#include "net.h"
#include "js.h"
#include "trakt.h"
#include "art_sources.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Size of the resolver's memory key (arfMem, further below): the episode still
// is stored in it too.
#define ARF_KEY 32u

// images.metahub.space/<type>/<size>/<ttNNN>/img  ->  type and id.
// Only poster and background: logo has no counterpart in /find.
static int readMetahub(const char *url, char *kind, size_t tKind, char *id, size_t tId) {
  static const char PREFIX[] = "images.metahub.space/";
  const char *p = strstr(url, PREFIX), *bar;
  size_t n;
  if (!p) return 0;
  p += sizeof PREFIX - 1;
  bar = strchr(p, '/');
  if (!bar) return 0;
  n = (size_t)(bar - p);
  if (n + 1 > tKind) return 0;
  memcpy(kind, p, n); kind[n] = 0;
  if (strcmp(kind, "poster") && strcmp(kind, "background")) return 0;
  p = strchr(bar + 1, '/');               // pula o tamanho (small/medium/large)
  if (!p) return 0;
  p++;
  bar = strchr(p, '/');
  n = bar ? (size_t)(bar - p) : strlen(p);
  if (n < 3 || n + 1 > tId || p[0] != 't' || p[1] != 't') return 0;
  memcpy(id, p, n); id[n] = 0;
  return 1;
}

// episodes.metahub.space/<ttNNN>/<temp>/<ep>/<tam>.jpg  ->  id, temporada, episodio.
static int readStill(const char *url, char *id, size_t tId, int *temp, int *ep) {
  static const char PREFIX[] = "episodes.metahub.space/";
  const char *p = strstr(url, PREFIX), *bar;
  size_t n;
  if (!p) return 0;
  p += sizeof PREFIX - 1;
  bar = strchr(p, '/');
  if (!bar) return 0;
  n = (size_t)(bar - p);
  if (n < 3 || n + 1 > tId || p[0] != 't' || p[1] != 't') return 0;
  memcpy(id, p, n); id[n] = 0;
  if (sscanf(bar + 1, "%d/%d/", temp, ep) != 2 || *temp < 0 || *ep < 1) return 0;
  return 1;
}

// ---------------------------------------------------------------------------
// EPISODE STILL WHEN THE NUMBERING DOES NOT MATCH (23/09/2026, One Piece on C9).
//
// MEASURED with curl on tt0388629: Cinemeta splits One Piece into 23 seasons of
// 8, 22, 17, 13... episodes counted from 1 in each one; TMDB (37854) splits it
// into another 23 — 61, 16, 14, 39... — and numbers it by the ABSOLUTE (season
// 2 starts at episode 62). Cinemeta's S2E3 is TMDB's episode 11;
// /tv/37854/season/2/episode/3 answers 404, and the metahub does not have
// those images either (404 on 2/3, 3/1...). Only Cinemeta's season 1 fit
// TMDB's, which is why the art vanished "from the 2nd season onwards".
//
// The matching, in this order (simulated on the series' 1179 episodes):
//   1. /tv/{id}/season/{t}/episode/{e} directly — and the date check: with
//      Cinemeta's `released` registered, a TMDB episode aired more than a day
//      away from it is ANOTHER episode, not the requested one.
//   2. by Cinemeta's absolute (position among the season > 0 episodes) the TMDB
//      season is found by the /tv/{id} counts; inside it the episode with the
//      SAME air date (or +-1 day) wins, the closest to the absolute when there
//      are two on the same day. 1120 of 1179 match by title. The absolute alone
//      would give 556: Cinemeta skips and merges specials, and the difference
//      grows along the series (S22E1 = absolute 1085 on Cinemeta, 1086 on TMDB).
//   3. with no matching date, the position by the absolute.
// Without the registered episodes (the series page has not opened yet in this
// session) only step 1 exists.
//
// Everything learned stays in the resolver's memory (arfMem): the TMDB id, the
// season counts and each episode's still — positive forever, "TMDB answered
// and there is none" for ARF_NEG_MS. Without that, every round of tex_cache's
// fallback (and every scroll that recreates the card) repeated the /find and the
// episode's 404: the three "HTTP 404 em api.themoviedb.org" lines in the log.
// ---------------------------------------------------------------------------
static int arfRead(const char *key2, char *value, size_t n);
static void arfWrite(const char *key2, const char *value);

// Days since 1970-01-01 of "YYYY-MM-DD..." (civil algorithm, no time zone: it
// is only to compare dates with each other). 0 = no date.
static long dayCivil(const char *s) {
  int a, m, d;
  long was, year, doy, doe;
  if (!s || sscanf(s, "%4d-%2d-%2d", &a, &m, &d) != 3 || a < 1900 || m < 1 || m > 12 || d < 1 || d > 31)
    return 0;
  year = a - (m <= 2);
  was = year / 400;
  doe = year - was * 400;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = doe * 365 + doe / 4 - doe / 100 + doy;
  return was * 146097L + doe - 719468L;
}

// CINEMETA'S EPISODES, PER SERIES: (season, episode, air day), in order; the
// absolute is the position + 1. Few series matter per session (the open one and
// the Continue watching one): 4 with LRU, ~38 KiB in BSS.
#define AEP_SERIES 4
#define AEP_MAX 1200
typedef struct { uint16_t temp, ep; int32_t day; } AepItem;
typedef struct { char imdb[16]; int n; unsigned long use; AepItem v[AEP_MAX]; } AepSeries;
static AepSeries aep[AEP_SERIES];
static unsigned long aepUse;
static pthread_mutex_t aepLock = PTHREAD_MUTEX_INITIALIZER;

static int aepCmp(const void *a, const void *b) {
  const AepItem *x = a, *y = b;
  if (x->temp != y->temp) return x->temp < y->temp ? -1 : 1;
  return x->ep < y->ep ? -1 : x->ep > y->ep;
}

int art_fallback_episodes(const char *imdb, const char *body_text) {
  AepItem *tmp;
  const char *p;
  int n = 0, i, target = 0;
  unsigned long smaller = (unsigned long)-1;
  char id[16];
  if (!imdb || strncmp(imdb, "tt", 2) || !body_text) return 0;
  snprintf(id, sizeof id, "%.*s", (int)strcspn(imdb, ":"), imdb);
  tmp = malloc(sizeof(AepItem) * AEP_MAX);
  if (!tmp) return 0;
  for (p = js_array(body_text, NULL, "videos"); p && n < AEP_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char d[32] = "";
    int t = (int)js_num(p, f, "season", -1), e = (int)js_num(p, f, "episode", -1);
    if (t <= 0 || e <= 0 || t > 65535 || e > 65535) continue;
    js_text(p, f, "released", d, sizeof d);
    tmp[n].temp = (uint16_t)t; tmp[n].ep = (uint16_t)e; tmp[n].day = (int32_t)dayCivil(d);
    n++;
  }
  if (n) qsort(tmp, (size_t)n, sizeof *tmp, aepCmp);
  pthread_mutex_lock(&aepLock);
  for (i = 0; i < AEP_SERIES; i++) {
    if (aep[i].use && !strcmp(aep[i].imdb, id)) { target = i; break; }
    if (aep[i].use < smaller) { smaller = aep[i].use; target = i; }
  }
  snprintf(aep[target].imdb, sizeof aep[target].imdb, "%s", id);
  memcpy(aep[target].v, tmp, sizeof(AepItem) * (size_t)n);
  aep[target].n = n;
  aep[target].use = ++aepUse;
  pthread_mutex_unlock(&aepLock);
  free(tmp);
  return n;
}

// 1 = found (absolute and day); 0 = series or episode not registered.
static int aepRead(const char *id, int temp, int ep, int *absolute, long *day) {
  int i, k, ok = 0;
  pthread_mutex_lock(&aepLock);
  for (i = 0; i < AEP_SERIES && !ok; i++) {
    if (!aep[i].use || strcmp(aep[i].imdb, id)) continue;
    for (k = 0; k < aep[i].n; k++)
      if (aep[i].v[k].temp == temp && aep[i].v[k].ep == ep) {
        *absolute = k + 1; *day = aep[i].v[k].day; ok = 1; break;
      }
    if (ok) aep[i].use = ++aepUse;
  }
  pthread_mutex_unlock(&aepLock);
  return ok;
}

// ONE TMDB SEASON, reduced to (day, still). Season 21 of One Piece is 532 KB of
// JSON and 197 episodes: without storing it, each of its cards would download
// the whole file again. 3 cells with LRU, ~53 KiB in BSS.
#define UNTIL_SLOTS 3
#define UNTIL_MAX 400
typedef struct { int32_t day; char still[40]; } UntilEp;
typedef struct { long idTv; int temp, n; unsigned long use; UntilEp v[UNTIL_MAX]; } UntilTemp;
static UntilTemp until[UNTIL_SLOTS];
static unsigned long untilUse;
static pthread_mutex_t untilLock = PTHREAD_MUTEX_INITIALIZER;

// Copies the season into `dst` (from memory or from TMDB). 1 = ok, -2 = no
// response (network or 404: nothing to store).
static int untilSeason(const char *key2, long idTv, int temp, UntilTemp *dst) {
  char api[300];
  char *resp;
  const char *p;
  int i, target = 0;
  unsigned long smaller = (unsigned long)-1;
  pthread_mutex_lock(&untilLock);
  for (i = 0; i < UNTIL_SLOTS; i++)
    if (until[i].use && until[i].idTv == idTv && until[i].temp == temp) {
      until[i].use = ++untilUse;
      *dst = until[i];
      pthread_mutex_unlock(&untilLock);
      return 1;
    }
  pthread_mutex_unlock(&untilLock);
  snprintf(api, sizeof api, "https://api.themoviedb.org/3/tv/%ld/season/%d?api_key=%s", idTv, temp, key2);
  resp = net_download(api, 8);
  if (!resp) return -2;
  memset(dst, 0, sizeof *dst);
  dst->idTv = idTv; dst->temp = temp;
  for (p = js_array(resp, NULL, "episodes"); p && dst->n < UNTIL_MAX; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    char d[24] = "", c[128] = "";
    js_text(p, f, "air_date", d, sizeof d);
    js_text(p, f, "still_path", c, sizeof c);
    dst->v[dst->n].day = (int32_t)dayCivil(d);
    if (c[0] == '/' && strlen(c) < sizeof dst->v[0].still)
      snprintf(dst->v[dst->n].still, sizeof dst->v[0].still, "%s", c);
    dst->n++;
  }
  free(resp);
  pthread_mutex_lock(&untilLock);
  for (i = 0; i < UNTIL_SLOTS; i++) {
    if (until[i].use && until[i].idTv == idTv && until[i].temp == temp) { target = i; break; }
    if (until[i].use < smaller) { smaller = until[i].use; target = i; }
  }
  until[target] = *dst;
  until[target].use = ++untilUse;
  pthread_mutex_unlock(&untilLock);
  return 1;
}

// TMDB's season counts (> 0), "number:episodes,..." in the resolver's memory.
// Returns how many; -2 no response.
#define AR_TEMPS 128
static int tmdbSeasons(const char *key2, const char *id, long idTv, int *num, int *cnt) {
  char mem[ARF_KEY], value[256], api[300], *resp;
  const char *p, *s;
  int n = 0;
  snprintf(mem, sizeof mem, "tvtemps/%s", id);
  if (arfRead(mem, value, sizeof value) > 0) {
    for (s = value; *s && n < AR_TEMPS; ) {
      int a, b, k;
      if (sscanf(s, "%d:%d%n", &a, &b, &k) != 2) break;
      num[n] = a; cnt[n] = b; n++;
      s += k;
      if (*s == ',') s++;
    }
    if (n) return n;
  }
  snprintf(api, sizeof api, "https://api.themoviedb.org/3/tv/%ld?api_key=%s", idTv, key2);
  resp = net_download(api, 8);
  if (!resp) return -2;
  value[0] = 0;
  for (p = js_array(resp, NULL, "seasons"); p && n < AR_TEMPS; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    int a = (int)js_num(p, f, "season_number", -1), b = (int)js_num(p, f, "episode_count", 0);
    size_t L = strlen(value);
    if (a <= 0 || b <= 0) continue;
    num[n] = a; cnt[n] = b; n++;
    if (L + 16 < sizeof value) snprintf(value + L, sizeof value - L, "%s%d:%d", L ? "," : "", a, b);
    else value[0] = 1;             // did not fit: does not store (the request just repeats)
  }
  free(resp);
  if (n && value[0] != 1) arfWrite(mem, value);
  return n;
}

// Inside an already downloaded season: the index of the episode aired on `dia`
// (exact, otherwise +-1), the closest to `pos` (0-based) when there is more than
// one. -1 = none.
static int untilMatchDay(const UntilTemp *t, long day, int pos) {
  int tol, i, best = -1, dist = 1 << 30;
  if (day <= 0) return -1;
  for (tol = 0; tol <= 1 && best < 0; tol++)
    for (i = 0; i < t->n; i++) {
      long d = t->v[i].day;
      int di = i > pos ? i - pos : pos - i;
      if (d <= 0 || (d != day - tol && d != day + tol)) continue;
      if (di < dist) { dist = di; best = i; }
    }
  return best;
}

// Steps 2 and 3. 1 = `caminho` filled; -1 = TMDB answered and there is none;
// -2 = no response.
static int stillByAbsolute(const char *key2, const char *id, long idTv, int absolute,
                            long day, char *path_str, size_t n) {
  int num[AR_TEMPS], cnt[AR_TEMPS], nt, k, before = 0, i, idx, side;
  static UntilTemp t;                  // 17 KiB: off the network thread's stack
  static pthread_mutex_t tLock = PTHREAD_MUTEX_INITIALIZER;
  int r = -1;
  nt = tmdbSeasons(key2, id, idTv, num, cnt);
  if (nt < 0) return -2;
  if (nt == 0) return -1;
  for (k = 0; k < nt - 1 && before + cnt[k] < absolute; k++) before += cnt[k];
  pthread_mutex_lock(&tLock);
  if (untilSeason(key2, idTv, num[k], &t) < 0) { pthread_mutex_unlock(&tLock); return -2; }
  idx = untilMatchDay(&t, day, absolute - before - 1);
  // The date fell outside this season: the neighboring one, only once
  // (Cinemeta's absolute runs one or two behind TMDB, and that crosses the
  // boundary).
  if (idx < 0 && day > 0 && t.n > 0) {
    long first = 0, last = 0;
    for (i = 0; i < t.n; i++) if (t.v[i].day > 0) { if (!first) first = t.v[i].day; last = t.v[i].day; }
    side = (first && day < first - 1) ? -1 : (last && day > last + 1) ? 1 : 0;
    if (side && k + side >= 0 && k + side < nt) {
      int beforeV = side < 0 ? before - cnt[k - 1] : before + cnt[k];
      static UntilTemp v;
      if (untilSeason(key2, idTv, num[k + side], &v) == 1) {
        int j = untilMatchDay(&v, day, absolute - beforeV - 1);
        if (j >= 0) {
          if (v.v[j].still[0]) { snprintf(path_str, n, "%s", v.v[j].still); r = 1; }
          pthread_mutex_unlock(&tLock);
          return r;
        }
      }
    }
  }
  if (idx < 0) idx = absolute - before - 1;      // passo 3: a posicao
  if (idx >= 0 && idx < t.n && t.v[idx].still[0]) { snprintf(path_str, n, "%s", t.v[idx].still); r = 1; }
  pthread_mutex_unlock(&tLock);
  return r;
}

// Episode still. Only after the metahub fails, and the still is the whole
// Continue Watching card — worth the trips (and the memory spares them).
static int fallbackStill(const char *key2, const char *id, int temp, int ep,
                        char *out2, size_t size) {
  char api[300], path_str[128] = "", mem[ARF_KEY], tid[24], d[24] = "";
  char *resp;
  const char *v;
  long idTv = 0, day = 0;
  int absolute = 0, hasInfo, r = -1;
  snprintf(mem, sizeof mem, "still/%s/%d/%d", id, temp, ep);
  r = arfRead(mem, path_str, sizeof path_str);
  if (r < 0) return 0;                               // it is already known that there is none
  if (r == 0) {
    char keyId[ARF_KEY];
    snprintf(keyId, sizeof keyId, "tmdbid/%s", id);
    if (arfRead(keyId, tid, sizeof tid) > 0 && tid[0] == 't') idTv = atol(tid + 1);
    if (idTv <= 0) {
      snprintf(api, sizeof api,
               "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", id, key2);
      resp = net_download(api, 8);
      if (!resp) return 0;
      v = js_array(resp, NULL, "tv_results");
      if (v) idTv = (long)js_num(v, js_end(v), "id", 0.0);
      free(resp);
      if (idTv <= 0) { arfWrite(mem, NULL); return 0; }
      snprintf(tid, sizeof tid, "t%ld", idTv);
      arfWrite(keyId, tid);
    }
    hasInfo = aepRead(id, temp, ep, &absolute, &day);
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/tv/%ld/season/%d/episode/%d?api_key=%s", idTv, temp, ep, key2);
    // With the HTTP code: 404 is "TMDB does not have this number" (worth matching
    // and storing the negative); with no response at all it is the network, and
    // nothing is stored.
    { int st = 0;
      resp = net_download_st(api, 8, NULL, &st);
      if (resp && (st < 200 || st >= 300)) { free(resp); resp = NULL; }
      if (!resp && st == 0) return 0; }
    r = -1;
    if (resp) {
      js_text_root(resp, "still_path", path_str, sizeof path_str);
      js_text_root(resp, "air_date", d, sizeof d);
      free(resp);
      if (path_str[0] == '/') r = 1;
      // Same number, another episode: TMDB aired this one far from Cinemeta's
      // date. Matching by date applies.
      if (r > 0 && hasInfo && day > 0 && dayCivil(d) > 0 &&
          (dayCivil(d) > day + 1 || dayCivil(d) < day - 1)) { r = -1; path_str[0] = 0; }
    }
    if (r < 0 && hasInfo) {
      r = stillByAbsolute(key2, id, idTv, absolute, day, path_str, sizeof path_str);
      if (r > 0) { printf("[tex] still of %s S%dE%d matched by absolute %d / date\n", id, temp, ep, absolute); fflush(stdout); }
      if (r == -2) return 0;                          // no response: stores nothing
    }
    arfWrite(mem, r > 0 ? path_str : NULL);
    if (r < 0) return 0;
  }
  if (path_str[0] != '/') return 0;
  // On Samsung never `original`: the browser's decode returns the whole still
  // (3840 px on several series) and it was one such background that zeroed the
  // heap in record 1450 — see bgOriginal() in hero_art.c.
#ifdef __EMSCRIPTEN__
  snprintf(out2, size, "https://image.tmdb.org/t/p/w1280%s", path_str);
#else
  snprintf(out2, size, "https://image.tmdb.org/t/p/original%s", path_str);
#endif
  printf("[tex] TMDB fallback for still of %s S%dE%d\n", id, temp, ep);
  fflush(stdout);
  return 1;
}

// Table (url -> imdb) for art from hosts that do not carry the id in the URL.
// The hash is only the starting point of a linear probe: the full key (bytes and
// size) is still compared, so a collision never picks another title's TMDB
// fallback.
//
// The arena stores only the bytes of the URLs actually registered, without
// duplicating those bytes in every table cell. The 2 MiB ceiling remains
// reserved in BSS by design (the table adds about 144 KiB), to keep usage
// predictable on WASM/Tizen; it is not an on-demand allocation. The registry
// lives for the process session and has no reset: after 4096 distinct URLs, or
// earlier if the arena is filled by long URLs, new fallbacks are explicitly
// omitted.
#define AR_REG 4096u
#define AR_URL_MAX 512u
#define AR_TEXT_MAX (2u * 1024u * 1024u)
typedef struct {
  uint32_t h;
  uint32_t off;
  uint16_t len;
  unsigned char poster, used;
  char imdb[24];
} ArtLog;
static ArtLog reg[AR_REG];
static char regText[AR_TEXT_MAX];
static uint32_t regTextN;
static pthread_mutex_t regLock = PTHREAD_MUTEX_INITIALIZER;
static int regWarnedFull, regWarnedText, regWarnedUrlLong;

static uint32_t hashUrl(const char *u) {
  uint32_t h = 2166136261u;
  for (; *u; u++) { h ^= (unsigned char)*u; h *= 16777619u; }
  return h;
}

static int regSlot(const char *url, size_t n, uint32_t h, int *found) {
  unsigned i = (unsigned)(h % AR_REG), step;
  for (step = 0; step < AR_REG; step++) {
    ArtLog *r = &reg[i];
    if (!r->used) { *found = 0; return (int)i; }
    if (r->h == h && r->len == n && !memcmp(regText + r->off, url, n)) {
      *found = 1; return (int)i;
    }
    i = (i + 1u) % AR_REG;
  }
  *found = 0;
  return -1;
}

int art_fallback_register(const char *url, const char *imdb, int poster) {
  uint32_t h;
  size_t n;
  int found, slot;
  if (!url || !url[0] || !imdb || strncmp(imdb, "tt", 2)) return 0;
  if (strstr(url, "images.metahub.space") || strstr(url, "image.tmdb.org") ||
      strstr(url, "episodes.metahub.space")) return 0; // those already resolve on their own
  n = strlen(url);
  if (n >= AR_URL_MAX) {
    pthread_mutex_lock(&regLock);
    if (!regWarnedUrlLong) {
      regWarnedUrlLong = 1;
      fprintf(stderr, "[tex] addon fallback: URL exceeds limit of %u bytes\n", AR_URL_MAX - 1u);
    }
    pthread_mutex_unlock(&regLock);
    return 0;
  }
  h = hashUrl(url);
  pthread_mutex_lock(&regLock);
  slot = regSlot(url, n, h, &found);
  if (slot < 0) {
    if (!regWarnedFull) {
      regWarnedFull = 1;
      fprintf(stderr, "[tex] addon fallback: table full (%u entries), fallback omitted\n", AR_REG);
    }
    pthread_mutex_unlock(&regLock);
    return 0;
  }
  if (!found) {
    if (regTextN + n > AR_TEXT_MAX) {
      if (!regWarnedText) {
        regWarnedText = 1;
        fprintf(stderr, "[tex] addon fallback: URL arena full (%u bytes), fallback omitted\n", AR_TEXT_MAX);
      }
      pthread_mutex_unlock(&regLock);
      return 0;
    }
    reg[slot].h = h;
    reg[slot].off = regTextN;
    reg[slot].len = (uint16_t)n;
    memcpy(regText + regTextN, url, n);
    regTextN += (uint32_t)n;
    reg[slot].used = 1;
  }
  reg[slot].poster = poster ? 1 : 0;
  snprintf(reg[slot].imdb, sizeof reg[slot].imdb, "%.*s", (int)strcspn(imdb, ":"), imdb);
  pthread_mutex_unlock(&regLock);
  return 1;
}

static int readLog(const char *url, char *id, size_t nId, int *poster) {
  uint32_t h = hashUrl(url);
  size_t n = strlen(url);
  int found, slot;
  int ok = 0;
  pthread_mutex_lock(&regLock);
  slot = regSlot(url, n, h, &found);
  if (slot >= 0 && found) {
    snprintf(id, nId, "%s", reg[slot].imdb); *poster = reg[slot].poster; ok = 1;
  }
  pthread_mutex_unlock(&regLock);
  return ok;
}

int art_fallback_url(const char *url, char *out2, size_t size) {
  char kind[16], id[24], api[300], path_str[128] = "";
  const char *key2, *body_text, *v;
  char *resp;
  int poster, temp = 0, ep = 0;
  if (!url || !out2 || size < 80) return 0;
  key2 = desc_key_tmdb_fallback();
  if (!key2[0]) {
    // ONCE: it is the only way to know from the log that the fallback exists and
    // cannot act (#67: "the fallback didn't help" without a line to prove it).
    static int warned;
    if (!warned) { warned = 1; printf("[tex] TMDB fallback unavailable: no TMDB key in this package\n"); fflush(stdout); }
    return 0;
  }
  if (readStill(url, id, sizeof id, &temp, &ep)) return fallbackStill(key2, id, temp, ep, out2, size);
  if (readMetahub(url, kind, sizeof kind, id, sizeof id)) poster = !strcmp(kind, "poster");
  else if (readLog(url, id, sizeof id, &poster)) snprintf(kind, sizeof kind, "%s", poster ? "poster" : "background");
  else return 0;
  snprintf(api, sizeof api,
           "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
           id, key2);
  // 8 s, like the image: this runs on the decode thread and is already the
  // second request for an art that just failed.
  resp = net_download(api, 8);
  if (!resp) return 0;
  body_text = resp;
  // /find always answers both vectors; the full one tells the title's type,
  // which the metahub URL does not carry.
  v = js_array(body_text, NULL, "movie_results");
  if (!v) v = js_array(body_text, NULL, "tv_results");
  if (v) js_text(v, js_end(v), poster ? "poster_path" : "backdrop_path",
                  path_str, sizeof path_str);
  free(resp);
  if (path_str[0] != '/') return 0;
  // w342 is what the row draws (the 288 card promotes up to 2x without loss);
  // w1280 covers the hero and the detail through the same scaled decode as the
  // card.
  snprintf(out2, size, "https://image.tmdb.org/t/p/%s%s", poster ? "w342" : "w1280", path_str);
  printf("[tex] TMDB fallback for %s of %s\n", kind, id);
  fflush(stdout);
  return 1;
}

// FIRST URL OF A LIST OF Trakt IMAGES ("fanart":["media.trakt.tv/..."]).
// Short copy of trakt.c's imageTrakt, which is static and lives in a module
// that this one cannot drag into the test without network. MEASURED on 22/09
// with curl on /search/imdb/tt0111161?extended=full,images: the block comes
// inside movie/show, the url comes WITHOUT scheme and in /medium/ (.jpg.webp —
// webp.c reads it).
static int fanartTrakt(const char *body_text, char *dst, size_t n) {
  const char *p = strstr(body_text, "\"fanart\""), *ini;
  size_t L;
  if (!p) return 0;
  p = strchr(p + 8, '[');
  if (!p) return 0;
  while (*++p && (unsigned char)*p <= ' ') { }
  if (*p != '"') return 0;               // empty list: don't invent art
  ini = ++p;
  while (*p && *p != '"') p++;
  L = (size_t)(p - ini);
  if (!L || L + 9 >= n) return 0;
  if (!strncmp(ini, "http", 4)) snprintf(dst, n, "%.*s", (int)L, ini);
  else                          snprintf(dst, n, "https://%.*s", (int)L, ini);
  return 1;
}

// RESOLVER MEMORY (22/09/2026). MEASURED on C9: resolve_ms from 408 to
// 640 ms in 12% of downloads — each virtual url paid the query to TMDB or
// Trakt, serially and inside the network thread, even when the SAME title had
// already been resolved minutes before (w1280 card and original highlight are
// the same photo; art that left RAM and disk is downloaded again). It stores
// here what the query answered:
//
//   key = "<source>/<ttNNN>", WITHOUT the size: TMDB's w1280 and original are
//         the same backdrop_path, Trakt's medium and full the same fanart. Only
//         the source and IMDb id, never an API key or header.
//   value = the backdrop_path (TMDB) or the fanart's medium url (Trakt); the
//         requested size is applied on output, as before.
//   negative = the API ANSWERED and there is no background: it is valid for
//         ARF_NEG_MS and expires, because TMDB gains art over time. Network
//         failure and a missing key are not stored — they belong to the
//         connection/package, not to the title.
//
// FIXED table of ARF_N entries in BSS (~150 KiB), no malloc: when full, the
// least recently used leaves (LRU by counter). The linear search is under a
// mutex because tex_cache's two network threads resolve at the same time; 192
// strcmp do not show up next to a trip to TMDB.
// 384 and not 192 (23/09): a TMDB title now takes up to three cells (the TMDB
// id, the default and the other backdrop), plus Apple/anime.
// 512 and not 384 (23/09, One Piece): the episode still matched by date also
// lives here, one per episode, and scrolling a 197-episode season pushed out
// the backgrounds already resolved.
#define ARF_N 512u
#define ARF_VALUE 256u
#define ARF_NEG_MS (5u * 60u * 1000u)
typedef struct {
  char key2[ARF_KEY];
  char value[ARF_VALUE];    // empty = negative
  unsigned long long wins; // only for negative; 0 = positive, does not win
  unsigned long use;        // 0 = livre
} ArtSourceMem;
static ArtSourceMem arfMem[ARF_N];
static unsigned long arfUse;
static pthread_mutex_t arfLock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long clockMonotonic(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)(t.tv_nsec / 1000000);
}
static unsigned long long (*arfClock)(void) = clockMonotonic;

void art_source_cache_clear(void) {
  pthread_mutex_lock(&arfLock);
  memset(arfMem, 0, sizeof arfMem);
  arfUse = 0;
  pthread_mutex_unlock(&arfLock);
}

void art_source_cache_clock(unsigned long long (*ms)(void)) {
  arfClock = ms ? ms : clockMonotonic;
}

// 1 = positive (value copied), -1 = negative in effect, 0 = doesn't know.
static int arfRead(const char *key2, char *value, size_t n) {
  unsigned i;
  int r = 0;
  unsigned long long now = arfClock();
  pthread_mutex_lock(&arfLock);
  for (i = 0; i < ARF_N; i++) {
    ArtSourceMem *m = &arfMem[i];
    if (!m->use || strcmp(m->key2, key2)) continue;
    if (!m->value[0]) {
      if (now >= m->wins) { m->use = 0; break; }   // negativa vencida: pergunta de novo
      r = -1;
    } else {
      snprintf(value, n, "%s", m->value);
      r = 1;
    }
    m->use = ++arfUse;
    break;
  }
  pthread_mutex_unlock(&arfLock);
  return r;
}

// `valor` NULL/empty = negative. A value larger than the cell is not stored (the
// query just repeats; truncating would give a wrong url).
static void arfWrite(const char *key2, const char *value) {
  unsigned i, target = 0;
  unsigned long smaller = (unsigned long)-1;
  if (value && strlen(value) >= ARF_VALUE) return;
  pthread_mutex_lock(&arfLock);
  for (i = 0; i < ARF_N; i++) {
    ArtSourceMem *m = &arfMem[i];
    if (m->use && !strcmp(m->key2, key2)) { target = i; break; }
    if (m->use < smaller) { smaller = m->use; target = i; }  // free (0) beats everything
  }
  { ArtSourceMem *m = &arfMem[target];
    snprintf(m->key2, sizeof m->key2, "%s", key2);
    snprintf(m->value, sizeof m->value, "%s", value ? value : "");
    m->wins = (value && value[0]) ? 0 : arfClock() + ARF_NEG_MS;
    m->use = ++arfUse; }
  pthread_mutex_unlock(&arfLock);
}

// THE REQUEST FOR A VIRTUAL URL, already parsed:
//   <source>/<size>/<id>[/<rest>]
// `resto` depends on the source (art_fallback.h): the TMDB id ("m278"/"t1399") in
// tmdb/tmdbalt, and type/year/title in apple and anime.
typedef struct {
  char source2[10], size2[12], id[40];
  char kindTmdb;          // 'm' movie, 't' series, 0 = not given
  long tmdbId;
  int series2, year;
  char title_text[200];
} ArfRequest;

static int (*arfApple)(const char *imdb, const char *title_text, int year, int series2,
                       char *model, size_t n);
void art_source_set_apple(int (*fetch)(const char *imdb, const char *title_text,
                                            int year, int series2, char *model, size_t n)) {
  arfApple = fetch;
}

static int idValid(const char *source2, const char *id) {
  if (!strncmp(id, "tt", 2) && id[2] >= '0' && id[2] <= '9') return 1;
  if (strcmp(source2, "anime")) return 0;
  return !strncmp(id, "kitsu:", 6) || !strncmp(id, "mal:", 4) || !strncmp(id, "anilist:", 8);
}

// 1 = parsed; 0 = not virtual; -1 = malformed virtual.
static int readRequest(const char *url, ArfRequest *p) {
  static const char PRE[] = ART_VIRTUAL_PREFIX;
  const char *s, *b;
  size_t n;
  if (!url || strncmp(url, PRE, sizeof PRE - 1)) return 0;
  memset(p, 0, sizeof *p);
  s = url + sizeof PRE - 1;
  // fonte
  b = strchr(s, '/'); if (!b || (n = (size_t)(b - s)) == 0 || n >= sizeof p->source2) return -1;
  memcpy(p->source2, s, n); s = b + 1;
  b = strchr(s, '/'); if (!b || (n = (size_t)(b - s)) == 0 || n >= sizeof p->size2) return -1;
  memcpy(p->size2, s, n); s = b + 1;
  b = strchr(s, '/'); n = b ? (size_t)(b - s) : strlen(s);
  if (!n || n >= sizeof p->id) return -1;
  memcpy(p->id, s, n);
  s = b ? b + 1 : s + n;
  if (!idValid(p->source2, p->id)) return -1;
  if (!strcmp(p->source2, "tmdb") || !strcmp(p->source2, "tmdbalt")) {
    if ((*s == 'm' || *s == 't') && s[1] >= '0' && s[1] <= '9') {
      p->kindTmdb = *s; p->tmdbId = atol(s + 1); p->series2 = *s == 't';
    }
  } else if (!strcmp(p->source2, "apple") || !strcmp(p->source2, "anime")) {
    if (*s == 'm' || *s == 's') { p->series2 = *s == 's'; s++; }
    if (*s == '/') s++;
    p->year = atoi(s);
    b = strchr(s, '/');
    if (b) af_decode(b + 1, p->title_text, sizeof p->title_text);
    if (!strcmp(p->source2, "apple") && (!p->title_text[0] || p->year <= 0)) return -1;
  }
#ifdef __EMSCRIPTEN__
  // Samsung: never the 3840 background (bgOriginal() in hero_art.c). The
  // virtual url is already born small there; this is the second lock, for a url
  // saved by another build or assembled by another path.
  if (!strcmp(p->size2, "original")) snprintf(p->size2, sizeof p->size2, "w1280");
  if (!strcmp(p->size2, "full") && !strcmp(p->source2, "trakt"))
    snprintf(p->size2, sizeof p->size2, "medium");
#endif
  if (!strcmp(p->source2, "tmdb") || !strcmp(p->source2, "tmdbalt")) {
    if (strcmp(p->size2, "w780") && strcmp(p->size2, "w1280") && strcmp(p->size2, "original")) return -1;
  } else if (!strcmp(p->source2, "trakt")) {
    if (strcmp(p->size2, "medium") && strcmp(p->size2, "full")) return -1;
  } else if (!strcmp(p->source2, "apple")) {
    if (strcmp(p->size2, "1920") && strcmp(p->size2, "1280")) return -1;
  } else if (!strcmp(p->source2, "anime")) {
    // Kitsu's wide strip always uses the large size.
  } else return -1;
  return 1;
}

// TMDB. `alt` 0 = the default backdrop_path, 1 = the OTHER backdrop (/images).
//
// WITH THE TMDB ID (Cinemeta sends `moviedb_id` in the catalog: 49 of 49 movies
// and 49 of 50 series at the top on 23/09, and the id matches the /find one in
// the 29 checked) there is no /find: ONE request,
// /{movie|tv}/{id}?append_to_response=images&include_image_language=null,en,
// answers the default and the other at once and fills both memory cells.
// Without the id, the usual /find (and it already brings the default); the other
// needs one more /images.
static int queryTmdb(ArfRequest *p, int alt, char *value, size_t n) {
  char api[400], keyMem[ARF_KEY], default_[160] = "", other[160] = "", tid[24];
  const char *key2 = desc_key_tmdb_fallback(), *v;
  char *resp;
  char kind = p->kindTmdb;
  long id = p->tmdbId;
  if (!key2[0]) return -2;
  snprintf(keyMem, sizeof keyMem, "tmdbid/%s", p->id);
  if (id <= 0 && arfRead(keyMem, tid, sizeof tid) > 0 && (tid[0] == 'm' || tid[0] == 't')) {
    kind = tid[0]; id = atol(tid + 1);
  }
  if (id <= 0) {
    long found = 0;
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             p->id, key2);
    resp = net_download(api, 8);
    if (!resp) return -2;
    v = js_array(resp, NULL, "movie_results");
    kind = 'm';
    if (!v) { v = js_array(resp, NULL, "tv_results"); kind = 't'; }
    if (v) {
      js_text(v, js_end(v), "backdrop_path", default_, sizeof default_);
      found = (long)js_num(v, js_end(v), "id", 0.0);
    }
    free(resp);
    if (found > 0) {
      snprintf(tid, sizeof tid, "%c%ld", kind, found);
      arfWrite(keyMem, tid);
      id = found;
    }
    snprintf(keyMem, sizeof keyMem, "tmdb/%s", p->id);
    arfWrite(keyMem, default_[0] == '/' ? default_ : NULL);
    if (!alt) {
      if (default_[0] != '/') return -1;
      snprintf(value, n, "%s", default_);
      return 1;
    }
    if (id <= 0) {
      // TMDB does not know the title: the negative applies to the other one too
      // (art_source_resolve does not store the tmdb cells on its own).
      snprintf(keyMem, sizeof keyMem, "tmdbalt/%s", p->id);
      arfWrite(keyMem, NULL);
      return -1;
    }
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld/images?include_image_language=null,en&api_key=%s",
             kind == 't' ? "tv" : "movie", id, key2);
  } else {
    snprintf(api, sizeof api,
             "https://api.themoviedb.org/3/%s/%ld?append_to_response=images&include_image_language=null,en&api_key=%s",
             kind == 't' ? "tv" : "movie", id, key2);
  }
  resp = net_download(api, 8);
  if (!resp) return -2;
  // The other excludes the default that /find gave, even when only /images
  // came (no backdrop_path at the root).
  { char defaultResp[160];
    af_tmdb_bgs(resp, default_, defaultResp, sizeof defaultResp, other, sizeof other);
    if (defaultResp[0] == '/') snprintf(default_, sizeof default_, "%s", defaultResp); }
  free(resp);
  if (default_[0] == '/') {
    snprintf(keyMem, sizeof keyMem, "tmdb/%s", p->id);
    arfWrite(keyMem, default_);
  }
  snprintf(keyMem, sizeof keyMem, "tmdbalt/%s", p->id);
  arfWrite(keyMem, other[0] == '/' ? other : NULL);
  { const char *r = alt ? other : default_;
    if (r[0] != '/') return -1;
    snprintf(value, n, "%s", r); }
  return 1;
}

static int queryTrakt(ArfRequest *p, char *value, size_t n) {
  // The app's PUBLIC key, no token: the lookup by id does not need a linked
  // account, and Trakt's background cannot depend on login.
  const char *cab[4];
  char key2[160], api[200];
  char *resp;
  int ok;
  if (!trakt_headers_public(cab, key2, sizeof key2)) return -2;
  snprintf(api, sizeof api,
           "https://api.trakt.tv/search/imdb/%s?type=movie,show&extended=full,images", p->id);
  resp = net_download_with(api, 8, cab);
  if (!resp) return -2;
  ok = fanartTrakt(resp, value, n);
  free(resp);
  return ok ? 1 : -1;
}

// Anime: its own id (kitsu:/mal:/anilist:, as the anime addons send) or a
// search by title+year for a Cinemeta tt. Kitsu first (the large strip is
// 3360 px), AniList if Kitsu does not have it.
static int anilist(const char *query, int year, char *value, size_t n) {
  static const char *const CAB[] = { "Content-Type: application/json", "Accept: application/json", NULL };
  char *resp = net_post("https://graphql.anilist.co", 8, CAB, query);
  int ok;
  if (!resp) return -2;
  ok = af_anilist_banner(resp, year, value, n);
  free(resp);
  return ok ? 1 : -1;
}
static int queryAnime(ArfRequest *p, char *value, size_t n) {
  char api[600], enc[400];
  char *resp;
  int ok;
  if (!strncmp(p->id, "kitsu:", 6)) {
    snprintf(api, sizeof api,
             "https://kitsu.io/api/edge/anime/%ld?fields[anime]=coverImage,subtype,startDate",
             atol(p->id + 6));
    resp = net_download(api, 8);
    if (!resp) return -2;
    ok = af_kitsu_cover(resp, 0, p->series2, value, n);
    free(resp);
    return ok ? 1 : -1;
  }
  if (!strncmp(p->id, "mal:", 4) || !strncmp(p->id, "anilist:", 8)) {
    int badly = p->id[0] == 'm';
    snprintf(api, sizeof api,
             "{\"query\":\"query{Media(%s:%ld,type:ANIME){bannerImage startDate{year}}}\"}",
             badly ? "idMal" : "id", atol(strchr(p->id, ':') + 1));
    return anilist(api, 0, value, n);
  }
  if (!p->title_text[0]) return -1;
  af_encode(p->title_text, enc, sizeof enc);
  snprintf(api, sizeof api,
           "https://kitsu.io/api/edge/anime?filter[text]=%s&page[limit]=5"
           "&fields[anime]=coverImage,subtype,startDate", enc);
  resp = net_download(api, 8);
  if (resp) {
    ok = af_kitsu_cover(resp, p->year, p->series2, value, n);
    free(resp);
    if (ok) return 1;
  }
  { char ttl[200]; size_t i, k = 0;
    // The title goes INSIDE a JSON string: quotes and backslash are dropped.
    for (i = 0; p->title_text[i] && k + 1 < sizeof ttl; i++)
      if (p->title_text[i] != '"' && p->title_text[i] != '\\') ttl[k++] = p->title_text[i];
    ttl[k] = 0;
    snprintf(api, sizeof api,
             "{\"query\":\"query($s:String){Media(search:$s,type:ANIME){bannerImage startDate{year}}}\","
             "\"variables\":{\"s\":\"%s\"}}", ttl); }
  return anilist(api, p->year, value, n);
}

static int queryApple(ArfRequest *p, char *value, size_t n) {
  int r;
  if (!arfApple) return -2;
  r = arfApple(p->id, p->title_text, p->year, p->series2, value, n);
  return r > 0 ? 1 : r == 0 ? -1 : -2;
}

// The real trip. 1 = `valor` filled; -1 = the API answered with no background
// (becomes a negative); -2 = could not ask (no key, network).
static int arfQuery(ArfRequest *p, char *value, size_t n) {
  if (!strcmp(p->source2, "tmdb"))    return queryTmdb(p, 0, value, n);
  if (!strcmp(p->source2, "tmdbalt")) return queryTmdb(p, 1, value, n);
  if (!strcmp(p->source2, "trakt"))   return queryTrakt(p, value, n);
  if (!strcmp(p->source2, "apple"))   return queryApple(p, value, n);
  if (!strcmp(p->source2, "anime"))   return queryAnime(p, value, n);
  return -2;
}

// From the stored response to the url that gets downloaded, at the requested
// size.
static int buildFinal(const ArfRequest *p, const char *value, char *out2, size_t size) {
  if (!strcmp(p->source2, "tmdb") || !strcmp(p->source2, "tmdbalt")) {
    snprintf(out2, size, "https://image.tmdb.org/t/p/%s%s", p->size2, value);
    return 1;
  }
  if (!strcmp(p->source2, "apple"))
    return af_apple_size(value, atoi(p->size2), out2, size);
  if (!strcmp(p->source2, "trakt")) {
    const char *m = strstr(value, "/medium/");
    if (m && !strcmp(p->size2, "full") && strlen(value) + 2 < size)
      snprintf(out2, size, "%.*s/full/%s", (int)(m - value), value, m + 8);
    else snprintf(out2, size, "%s", value);
    return 1;
  }
  snprintf(out2, size, "%s", value);
  return 1;
}

int art_source_resolve(const char *url, char *out2, size_t size) {
  ArfRequest p;
  char key2[ARF_KEY], value[400];
  int r = readRequest(url, &p);
  if (r == 0) return 0;
  if (r < 0 || !out2 || size < 80) return -1;
  snprintf(key2, sizeof key2, "%s/%s", p.source2, p.id);
  r = arfRead(key2, value, sizeof value);
  if (r < 0) return -1;
  if (r == 0) {
    r = arfQuery(&p, value, sizeof value);
    if (r == -2) return -1;
    // tmdb already stores both cells (default and other) on its own.
    if (strcmp(p.source2, "tmdb") && strcmp(p.source2, "tmdbalt")) arfWrite(key2, r > 0 ? value : NULL);
    if (r < 0) return -1;
    printf("[tex] background %s of %s: %.90s\n", p.source2, p.id, value);
    fflush(stdout);
  }
  return buildFinal(&p, value, out2, size) ? 1 : -1;
}

int art_source_resolved(const char *url, char *out2, size_t size) {
  ArfRequest p;
  char key2[ARF_KEY], value[400];
  if (readRequest(url, &p) != 1 || !out2 || size < 80) return 0;
  snprintf(key2, sizeof key2, "%s/%s", p.source2, p.id);
  if (arfRead(key2, value, sizeof value) <= 0) return 0;
  return buildFinal(&p, value, out2, size);
}

// SIGNATURE OF THE DOWNLOADED BYTES: url -> (FNV-1a 64 of the body, size). It
// serves for "the chosen source returned the SAME image as the card" when the
// urls differ but the file is the same (the Cinemeta catalog and the metahub by
// id are the SAME file, 1763947 bytes in both in report 1669). It does NOT catch
// the same photo re-encoded (metahub x TMDB, see af_tmdb_bgs): that needs the
// decoded image. Fixed table with LRU, like the resolver's memory.
#define ARB_N 256u
typedef struct {
  uint32_t hUrl;
  uint64_t hBytes;
  long n;
  unsigned long use;
} ArtBytes;
static ArtBytes arb[ARB_N];
static unsigned long arbUse;
static pthread_mutex_t arbLock = PTHREAD_MUTEX_INITIALIZER;

// Only the first 256 KiB go into the hash (the whole size is compared
// separately): a 1.7 MB background would cost a few ms of the TV's CPU on every
// download, and two different JPEGs with the same size and the same initial
// 256 KiB do not show up in practice.
uint64_t art_bytes_hash(const void *b, long n) {
  const unsigned char *p = (const unsigned char *)b;
  uint64_t h = 1469598103934665603ull;
  long i, lim = n < 262144L ? n : 262144L;
  for (i = 0; p && i < lim; i++) { h ^= p[i]; h *= 1099511628211ull; }
  return h;
}

void art_bytes_register(const char *url, const void *b, long n) {
  uint32_t h;
  unsigned i, target = 0;
  unsigned long smaller = (unsigned long)-1;
  uint64_t hb;
  if (!url || !url[0] || !b || n <= 0) return;
  h = hashUrl(url);
  hb = art_bytes_hash(b, n);
  pthread_mutex_lock(&arbLock);
  for (i = 0; i < ARB_N; i++) {
    if (arb[i].use && arb[i].hUrl == h) { target = i; break; }
    if (arb[i].use < smaller) { smaller = arb[i].use; target = i; }
  }
  arb[target].hUrl = h; arb[target].hBytes = hb; arb[target].n = n; arb[target].use = ++arbUse;
  pthread_mutex_unlock(&arbLock);
}

static int arbRead(const char *url, uint64_t *hb, long *n) {
  uint32_t h = hashUrl(url);
  unsigned i;
  int ok = 0;
  pthread_mutex_lock(&arbLock);
  for (i = 0; i < ARB_N; i++)
    if (arb[i].use && arb[i].hUrl == h) { *hb = arb[i].hBytes; *n = arb[i].n; ok = 1; break; }
  pthread_mutex_unlock(&arbLock);
  return ok;
}

int art_same_image(const char *a, const char *b) {
  char ra[600], rb[600];
  uint64_t ha, hb;
  long in, nb;
  if (!a || !b || !a[0] || !b[0]) return 0;
  if (art_source_resolved(a, ra, sizeof ra)) a = ra;
  if (art_source_resolved(b, rb, sizeof rb)) b = rb;
  if (!strcmp(a, b)) return 1;
  if (arbRead(a, &ha, &in) && arbRead(b, &hb, &nb)) return in == nb && ha == hb;
  return 0;
}
