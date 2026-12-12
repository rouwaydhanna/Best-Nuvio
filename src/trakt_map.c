// See trakt_map.h.
#include "trakt_map.h"
#include "trakt.h"
#include "net.h"
#include "js.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int s, e; char t[64]; } MapEp;
typedef struct {
  char imdb[24];
  MapEp *tk; int nTk;      // Trakt's list, NULL = not fetched / failed
  MapEp *ad; int nAd;      // last addon list seen
  long long use;
} MapSeries;

#define MAP_MAX 24
static MapSeries series[MAP_MAX];
static long long clock_;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// Lowercase letters and digits only; "Episode 12"-style placeholders are
// dropped, they would "match" across numberings.
static void normalize(const char *in, char *out, size_t cap) {
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < cap; p++)
    if (isalnum(*p)) out[n++] = (char)tolower(*p);
    else if (*p >= 0x80) out[n++] = (char)*p;
  out[n] = 0;
  if (!strncmp(out, "episode", 7)) {
    const char *q = out + 7;
    while (isdigit((unsigned char)*q)) q++;
    if (!*q) out[0] = 0;
  }
}

static int cmpEp(const void *a, const void *b) {
  const MapEp *x = a, *y = b;
  return x->s != y->s ? x->s - y->s : x->e - y->e;
}

// Episodes of a "videos" array (addon) or of Trakt's seasons?extended=episodes.
static MapEp *readAddon(const char *meta, int *n) {
  int cap = 0; MapEp *v = NULL; *n = 0;
  for (const char *p = js_array(meta, js_end(meta), "videos"); p; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    int s = (int)js_num(p, f, "season", -1), e = (int)js_num(p, f, "episode", -1);
    if (s < 1 || e < 1) continue;
    int dup = 0;
    for (int i = 0; i < *n && !dup; i++) dup = v[i].s == s && v[i].e == e;
    if (dup) continue;
    if (*n == cap) { cap = cap ? cap * 2 : 64; MapEp *nv = realloc(v, cap * sizeof *v); if (!nv) break; v = nv; }
    char t[160] = "";
    js_text(p, f, "title", t, sizeof t);
    if (!t[0]) js_text(p, f, "name", t, sizeof t);
    v[*n].s = s; v[*n].e = e; normalize(t, v[*n].t, sizeof v[*n].t);
    (*n)++;
  }
  if (*n) qsort(v, *n, sizeof *v, cmpEp);
  return v;
}

static MapEp *downloadTrakt(const char *imdb, int *n) {
  const char *cab[4]; char aut[200], key2[140], url[160];
  *n = 0;
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2) &&
      !trakt_headers_public(cab, key2, sizeof key2)) return NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/seasons?extended=episodes", imdb);
  char *b = net_download_with(url, 15, cab);
  if (!b) return NULL;
  int cap = 0; MapEp *v = NULL;
  for (const char *sp = js_root_array(b); sp; sp = js_next(js_end(sp))) {
    const char *sf = js_end(sp);
    for (const char *ep = js_array(sp, sf, "episodes"); ep; ep = js_next(js_end(ep))) {
      const char *ef = js_end(ep);
      int s = (int)js_num(ep, ef, "season", -1), e = (int)js_num(ep, ef, "number", -1);
      if (s < 1 || e < 1) continue;
      if (*n == cap) { cap = cap ? cap * 2 : 64; MapEp *nv = realloc(v, cap * sizeof *v); if (!nv) goto end_pos; v = nv; }
      char t[160] = "";
      js_text(ep, ef, "title", t, sizeof t);
      v[*n].s = s; v[*n].e = e; normalize(t, v[*n].t, sizeof v[*n].t);
      (*n)++;
    }
  }
end_pos:
  free(b);
  // An empty list is an answer too (Trakt doesn't know the show): keep it
  // non-NULL so it is cached and not fetched again on every rebuild.
  if (*n) qsort(v, *n, sizeof *v, cmpEp);
  else if (!v) v = malloc(sizeof *v);
  return v;
}

static int idx_(const MapEp *v, int n, int s, int e) {
  for (int i = 0; i < n; i++) if (v[i].s == s && v[i].e == e) return i;
  return -1;
}

// (s,e) of list `de` to list `para`. 1 and *os/*oe when it changes.
static int map(const MapEp *of, int nOf, const MapEp *to, int nTo,
                  int s, int e, int *os, int *oe) {
  if (!of || !to || idx_(to, nTo, s, e) >= 0) return 0;
  int i = idx_(of, nOf, s, e);
  if (i < 0) return 0;
  int target = -1;
  if (of[i].t[0]) {
    int howmany = 0;
    for (int k = 0; k < nOf; k++) if (!strcmp(of[k].t, of[i].t)) howmany++;
    for (int k = 0; k < nTo && howmany == 1; k++)
      if (!strcmp(to[k].t, of[i].t)) { if (target >= 0) { target = -1; break; } target = k; }
  }
  if (target < 0 && i < nTo) target = i;
  if (target < 0) return 0;
  *os = to[target].s; *oe = to[target].e;
  return *os != s || *oe != e;
}

static MapSeries *find(const char *imdb) {
  for (int i = 0; i < MAP_MAX; i++) if (series[i].imdb[0] && !strcmp(series[i].imdb, imdb)) return &series[i];
  return NULL;
}

static void idShow(const char *in, char *out, size_t cap) {
  size_t i = 0;
  for (; in[i] && in[i] != ':' && i + 1 < cap; i++) out[i] = in[i];
  out[i] = 0;
}

int trakt_map_to_addon(const char *imdb0, int s, int e, const char *meta, int *os, int *oe) {
  char imdb[24];
  if (!imdb0 || !meta || s < 1 || e < 1) return 0;
  idShow(imdb0, imdb, sizeof imdb);
  if (strncmp(imdb, "tt", 2)) return 0;
  int nAd; MapEp *ad = readAddon(meta, &nAd);
  if (!ad) return 0;
  if (idx_(ad, nAd, s, e) >= 0) {
    // Addon already has it: nothing to do, but remember the list for writes.
    pthread_mutex_lock(&lock);
    MapSeries *m = find(imdb);
    if (m) { free(m->ad); m->ad = ad; m->nAd = nAd; ad = NULL; m->use = ++clock_; }
    pthread_mutex_unlock(&lock);
    free(ad);
    return 0;
  }
  pthread_mutex_lock(&lock);
  MapSeries *m = find(imdb);
  int hasTk = m && m->tk;
  pthread_mutex_unlock(&lock);
  MapEp *tk = NULL; int nTk = 0;
  if (!hasTk) {
    tk = downloadTrakt(imdb, &nTk);
    if (!tk) { free(ad); return 0; }
  }
  pthread_mutex_lock(&lock);
  m = find(imdb);
  if (!m) {
    m = &series[0];
    for (int i = 0; i < MAP_MAX; i++) {
      if (!series[i].imdb[0]) { m = &series[i]; break; }
      if (series[i].use < m->use) m = &series[i];
    }
    free(m->tk); free(m->ad);
    memset(m, 0, sizeof *m);
    snprintf(m->imdb, sizeof m->imdb, "%s", imdb);
  }
  if (tk) { free(m->tk); m->tk = tk; m->nTk = nTk; }
  free(m->ad); m->ad = ad; m->nAd = nAd; m->use = ++clock_;
  int r = map(m->tk, m->nTk, m->ad, m->nAd, s, e, os, oe);
  pthread_mutex_unlock(&lock);
  if (r) { printf("[trakt map] %s S%dE%d -> S%dE%d\n", imdb, s, e, *os, *oe); fflush(stdout); }
  return r;
}

int trakt_map_to_trakt(const char *imdb0, int s, int e, int *os, int *oe) {
  char imdb[24];
  if (!imdb0 || s < 1 || e < 1) return 0;
  idShow(imdb0, imdb, sizeof imdb);
  pthread_mutex_lock(&lock);
  MapSeries *m = find(imdb);
  int r = m ? map(m->ad, m->nAd, m->tk, m->nTk, s, e, os, oe) : 0;
  pthread_mutex_unlock(&lock);
  return r;
}
