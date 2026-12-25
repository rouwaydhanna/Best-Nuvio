// See arrival.h.
#include "arrival.h"
#include "catalog.h"
#include "discovery.h"
#include "showcase.h"
#include "schedule.h"
#include "saved.h"
#include "data.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CH_FILE        "streaming-filmes.txt"
#define CH_MAX        160
#define CH_VALIDITY_S (12 * 3600)
#define CH_NET_S     15
#define CH_BY_ROUND 60

typedef struct {
  char imdb[24];
  long tmdb;
  char title_text[160];
  long long checked;   // epoch seconds of the last answered check; 0 = never
  char digital[12];    // ISO; "" = none known
  int  flat;           // -1 never answered, 0 not on a service, 1 on one
  char prov[64];
  char arrived[12];     // ISO day a check first saw it on a service after a 0
  int  followed;        // in the current tracked list (not saved)
} ChReg;

static ChReg regs[CH_MAX];
static int nRegs, loaded, dirty;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int threadLive;

static char *(*downloadTest)(const char *, int, const char *const *, int *);
void arrival_net_test(char *(*fn)(const char *, int, const char *const *, int *)) { downloadTest = fn; }

static char *download(const char *url) {
  int s = 0;
  char *c = downloadTest ? downloadTest(url, CH_NET_S, NULL, &s)
                        : net_download_st(url, CH_NET_S, NULL, &s);
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

static void todayIso(char *dst, size_t size) {
  time_t t = time(NULL);
  struct tm tmv;
  dst[0] = 0;
  if (localtime_r(&t, &tmv))
    snprintf(dst, size, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}

// ---- disk -------------------------------------------------------------------
// imdb \t tmdb \t checado \t digital \t flat \t prov \t chegou \t titulo
// "-" stands for an empty field (strtok-free split keeps it simple anyway).
static void field(char **p, char *dst, size_t size) {
  char *s = *p, *e = s ? strchr(s, '\t') : NULL;
  size_t k;
  dst[0] = 0;
  if (!s) return;
  k = e ? (size_t)(e - s) : strlen(s);
  if (k >= size) k = size - 1;
  memcpy(dst, s, k); dst[k] = 0;
  if (!strcmp(dst, "-")) dst[0] = 0;
  *p = e ? e + 1 : NULL;
}

static void load(void) {
  char *t, *line, *next;
  if (loaded) return;
  loaded = 1;
  t = data_read(CH_FILE);
  if (!t) return;
  for (line = t; line && *line && nRegs < CH_MAX; line = next) {
    char *p = line, f[200];
    ChReg r;
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    memset(&r, 0, sizeof r);
    field(&p, r.imdb, sizeof r.imdb);
    if (strncmp(r.imdb, "tt", 2)) continue;
    field(&p, f, sizeof f); r.tmdb = atol(f);
    field(&p, f, sizeof f); r.checked = atoll(f);
    field(&p, r.digital, sizeof r.digital);
    field(&p, f, sizeof f); r.flat = f[0] ? atoi(f) : -1;
    field(&p, r.prov, sizeof r.prov);
    field(&p, r.arrived, sizeof r.arrived);
    field(&p, r.title_text, sizeof r.title_text);
    regs[nRegs++] = r;
  }
  free(t);
}

static void writeLocked(void) {
  size_t cap = (size_t)nRegs * 480 + 16, k = 0;
  char *s = malloc(cap);
  int i;
  if (!s) return;
  s[0] = 0;
  for (i = 0; i < nRegs; i++) {
    const ChReg *r = &regs[i];
    int w = snprintf(s + k, cap - k, "%s\t%ld\t%lld\t%s\t%d\t%s\t%s\t%s\n",
                     r->imdb, r->tmdb, r->checked, r->digital[0] ? r->digital : "-",
                     r->flat, r->prov[0] ? r->prov : "-", r->arrived[0] ? r->arrived : "-",
                     r->title_text[0] ? r->title_text : "-");
    if (w < 0 || (size_t)w >= cap - k) break;
    k += (size_t)w;
  }
  data_write(CH_FILE, s);
  free(s);
}

void arrival_step(void) {
  pthread_mutex_lock(&lock);
  if (dirty && !threadLive) { writeLocked(); dirty = 0; }
  pthread_mutex_unlock(&lock);
}

static ChReg *findLocked(const char *imdb) {
  int i;
  for (i = 0; i < nRegs; i++) if (!strcmp(regs[i].imdb, imdb)) return &regs[i];
  return NULL;
}

// ---- parse --------------------------------------------------------------------
// The object value of root-ish key `chave` ("release_dates", "watch/providers").
// TMDB emits them at the root, after every other movie field; a plain search
// for `"chave":{` cannot hit a nested key of the same name because none of the
// movie's other fields is called that.
static const char *object(const char *body_text, const char *key2, const char **end_pos) {
  char needle[64];
  const char *p;
  snprintf(needle, sizeof needle, "\"%s\":{", key2);
  p = strstr(body_text, needle);
  if (!p) return NULL;
  p += strlen(needle) - 1;
  *end_pos = js_end(p);
  return *end_pos ? p : NULL;
}

// Keeps in `dst` the earliest digital day of `country` (NULL = of any) and what it had.
static void digitalOf(const char *ini, const char *end_pos, const char *country, char *dst, size_t size) {
  const char *e;
  for (e = js_array(ini, end_pos, "results"); e && e < end_pos; e = js_next(js_end(e))) {
    const char *ef = js_end(e), *d;
    char cod[8] = "";
    if (!ef) break;
    js_text_root_em(e, ef, "iso_3166_1", cod, sizeof cod);
    if (country && strcmp(cod, country)) continue;
    for (d = js_array(e, ef, "release_dates"); d && d < ef; d = js_next(js_end(d))) {
      const char *df = js_end(d);
      char when[40] = "";
      if (!df) break;
      if ((int)js_num(d, df, "type", 0.0) != 4) continue;
      js_text(d, df, "release_date", when, sizeof when);
      if (strlen(when) < 10) continue;
      when[10] = 0;
      if (!dst[0] || strcmp(when, dst) < 0) snprintf(dst, size, "%s", when);
    }
    if (country) return;
  }
}

int arrival_read_tmdb(const char *body_text, const char *region,
                     char *digital, size_t tDig, int *flat,
                     char *prov, size_t tProv) {
  const char *o, *of = NULL;
  char country[3] = "US";
  digital[0] = 0; prov[0] = 0; *flat = 0;
  if (!body_text || *body_text != '{' || !strstr(body_text, "\"release_dates\"")) return 0;
  if (region && strlen(region) == 2) snprintf(country, sizeof country, "%s", region);
  if ((o = object(body_text, "release_dates", &of)) != NULL) {
    digitalOf(o, of, country, digital, tDig);
    digitalOf(o, of, "US", digital, tDig);
    if (!digital[0]) digitalOf(o, of, NULL, digital, tDig);
  }
  if ((o = object(body_text, "watch/providers", &of)) != NULL) {
    char needle[16];
    const char *r, *rf;
    snprintf(needle, sizeof needle, "\"%s\":{", country);
    r = strstr(o, needle);
    if (r && r < of) {
      static const char *const KINDS[] = { "flatrate", "free", "ads" };
      int k;
      r += strlen(needle) - 1;
      rf = js_end(r);
      for (k = 0; rf && k < 3 && !*flat; k++) {
        const char *p = js_array(r, rf, KINDS[k]);
        if (p && p < rf && *p == '{') {
          *flat = 1;
          js_text_root_em(p, js_end(p), "provider_name", prov, tProv);
        }
      }
    }
  }
  return 1;
}

// ---- check ----------------------------------------------------------------------
typedef struct { char imdb[24]; char title_text[160]; long tmdb; } ChTarget;

static long tmdbOf(const char *imdb, const char *key2) {
  char url[300];
  char *c;
  long id = 0;
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
           imdb, key2);
  c = download(url);
  if (c) {
    const char *v = js_array(c, NULL, "movie_results");
    if (v && *v == '{') id = (long)js_num(v, js_end(v), "id", 0.0);
    free(c);
  }
  return id;
}

static void checkOne(const ChTarget *a, const char *region, const char *key2) {
  char url[400], digital[12], prov[64], today[12];
  char *c;
  long id = a->tmdb;
  int flat, ok;
  if (id <= 0) id = tmdbOf(a->imdb, key2);
  if (id <= 0) return;
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/movie/%ld?api_key=%s&append_to_response=release_dates,watch/providers",
           id, key2);
  c = download(url);
  if (!c) return;
  ok = arrival_read_tmdb(c, region, digital, sizeof digital, &flat, prov, sizeof prov);
  free(c);
  if (!ok) return;
  // The SAME "today" as arrival_events (schedule_today: the TV's clock, or the
  // tests' fixed day). With the raw clock here, the arrival day and the day it
  // was compared against came from different sources, and the test started
  // failing once the real date passed its fixed "today".
  todayIso(today, sizeof today);
  { const char *h = schedule_today();
    if (h && strlen(h) == 10) snprintf(today, sizeof today, "%s", h); }
  pthread_mutex_lock(&lock);
  { ChReg *r = findLocked(a->imdb);
    int i, fresh = !r;
    // Full: one that is no longer saved gives its place.
    if (fresh && nRegs < CH_MAX) r = &regs[nRegs++];
    else for (i = 0; i < nRegs && !r; i++) if (!regs[i].followed) r = &regs[i];
    if (r && fresh) {
      memset(r, 0, sizeof *r);
      snprintf(r->imdb, sizeof r->imdb, "%s", a->imdb);
      r->flat = -1;
    }
    if (r) {
      r->tmdb = id;
      if (a->title_text[0]) snprintf(r->title_text, sizeof r->title_text, "%s", a->title_text);
      r->checked = (long long)time(NULL);
      snprintf(r->digital, sizeof r->digital, "%s", digital);
      if (flat && r->flat == 0) snprintf(r->arrived, sizeof r->arrived, "%s", today);
      if (!flat) r->arrived[0] = 0;
      r->flat = flat;
      snprintf(r->prov, sizeof r->prov, "%s", prov);
      dirty = 1;
      printf("[arrival] %s tmdb=%ld digital=%s flat=%d prov=%s\n",
             a->imdb, id, digital[0] ? digital : "-", flat, prov[0] ? prov : "-");
    } }
  pthread_mutex_unlock(&lock);
}

typedef struct { ChTarget *targets; int n; char region[3]; char key2[160]; } ChWork;

static void run(ChWork *t) {
  int i;
  for (i = 0; i < t->n; i++) checkOne(&t->targets[i], t->region, t->key2);
}

static void *thread(void *p) {
  ChWork *t = p;
  run(t);
  free(t->targets);
  free(t);
  pthread_mutex_lock(&lock);
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  return NULL;
}

static int ehMovie(const CatItem *ci) {
  return ci && !strcmp(ci->kind, "movie") && ci->nSeasons <= 0;
}

// One saved movie: tracked from now on, and queued when its answer is missing or old.
// Returns the queue's new length.
static int follow(ChTarget *targets, int q, const char *imdb, const char *title_text,
                  long tmdb, long long now) {
  ChReg *r;
  int old, j;
  if (strncmp(imdb, "tt", 2)) return q;
  pthread_mutex_lock(&lock);
  r = findLocked(imdb);
  if (r) {
    r->followed = 1;
    if (r->tmdb > 0) tmdb = r->tmdb;
    if (title_text[0] && strcmp(r->title_text, title_text)) {
      snprintf(r->title_text, sizeof r->title_text, "%s", title_text); dirty = 1;
    }
  }
  old = !r || now - r->checked >= CH_VALIDITY_S;
  pthread_mutex_unlock(&lock);
  if (!old || q >= CH_BY_ROUND) return q;
  for (j = 0; j < q; j++) if (!strcmp(targets[j].imdb, imdb)) return q;
  snprintf(targets[q].imdb, sizeof targets[q].imdb, "%s", imdb);
  snprintf(targets[q].title_text, sizeof targets[q].title_text, "%s", title_text);
  targets[q].tmdb = tmdb;
  return q + 1;
}

void arrival_update(void) {
  const char *key2 = desc_key_tmdb();
  ChTarget *targets;
  int i, n, q = 0;
  long long now = (long long)time(NULL);
  if (!key2 || !key2[0]) key2 = desc_key_tmdb_fallback();
  pthread_mutex_lock(&lock);
  load();
  if (threadLive || !key2 || !key2[0]) { pthread_mutex_unlock(&lock); return; }
  for (i = 0; i < nRegs; i++) regs[i].followed = 0;
  pthread_mutex_unlock(&lock);

  targets = calloc(CH_BY_ROUND, sizeof *targets);
  if (!targets) return;
  n = cat_n();
  for (i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->inList || !ehMovie(ci) || ci->progress >= 90) continue;
    q = follow(targets, q, ci->imdb, ci->title_text, ci->tmdb, now);
  }
  // Saved on this TV and not in the catalog right now: saved all the same.
  for (i = 0; i < saved_n(); i++) {
    const SavedItem *s = saved_item(i);
    if (!s || strcmp(s->kind, "movie") || cat_index_by_imdb(s->id) >= 0) continue;
    q = follow(targets, q, s->id, s->title_text, 0, now);
  }
  if (!q) { free(targets); return; }
  { ChWork *t = calloc(1, sizeof *t);
    pthread_t th;
    if (!t) { free(targets); return; }
    t->targets = targets; t->n = q;
    showcase_region_read(t->region);
    snprintf(t->key2, sizeof t->key2, "%s", key2);
    pthread_mutex_lock(&lock);
    threadLive = 1;
    pthread_mutex_unlock(&lock);
    printf("[arrival] checking %d movie(s), region %s\n", q, t->region);
    if (pthread_create(&th, NULL, thread, t) == 0) pthread_detach(th);
    else {
      free(targets); free(t);
      pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    } }
}

void arrival_check_now(const char *const *imdbs, const char *const *titles,
                          int n, const char *region, const char *key2) {
  ChWork t;
  int i;
  memset(&t, 0, sizeof t);
  pthread_mutex_lock(&lock);
  load();
  pthread_mutex_unlock(&lock);
  t.targets = calloc((size_t)(n > 0 ? n : 1), sizeof *t.targets);
  if (!t.targets) return;
  for (i = 0; i < n; i++) {
    snprintf(t.targets[i].imdb, sizeof t.targets[i].imdb, "%s", imdbs[i]);
    snprintf(t.targets[i].title_text, sizeof t.targets[i].title_text, "%s", titles[i]);
  }
  t.n = n;
  snprintf(t.region, sizeof t.region, "%s", region);
  snprintf(t.key2, sizeof t.key2, "%s", key2);
  run(&t);
  free(t.targets);
  pthread_mutex_lock(&lock);
  for (i = 0; i < nRegs; i++) {
    int j;
    for (j = 0; j < n; j++) if (!strcmp(regs[i].imdb, imdbs[j])) regs[i].followed = 1;
  }
  pthread_mutex_unlock(&lock);
}

void arrival_forget(void) {
  pthread_mutex_lock(&lock);
  nRegs = 0; loaded = 1; dirty = 0;
  pthread_mutex_unlock(&lock);
  data_erase(CH_FILE);
}

// Days from `iso` to `hoje` (positive = in the past). Large number when invalid.
static int daysSince(const char *iso, const char *today) {
  struct tm a, b;
  time_t ta, tb;
  memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
  if (strlen(iso) < 10 || sscanf(iso, "%d-%d-%d", &a.tm_year, &a.tm_mon, &a.tm_mday) != 3) return 100000;
  if (sscanf(today, "%d-%d-%d", &b.tm_year, &b.tm_mon, &b.tm_mday) != 3) return 100000;
  a.tm_year -= 1900; a.tm_mon -= 1; a.tm_hour = 12;
  b.tm_year -= 1900; b.tm_mon -= 1; b.tm_hour = 12;
  ta = mktime(&a); tb = mktime(&b);
  if (ta == (time_t)-1 || tb == (time_t)-1) return 100000;
  return (int)((tb - ta + 43200) / 86400);
}

int arrival_events(ChEvent *out2, int max) {
  char today[12];
  int i, q = 0;
  todayIso(today, sizeof today);
  { const char *h = schedule_today();   // the tests' fixed "today", when set
    if (h && strlen(h) == 10) snprintf(today, sizeof today, "%s", h); }
  pthread_mutex_lock(&lock);
  for (i = 0; i < nRegs && q < max; i++) {
    const ChReg *r = &regs[i];
    int d;
    if (!r->followed) continue;
    d = r->digital[0] ? daysSince(r->digital, today) : 100000;
    if (d >= 0 && d <= CH_WINDOW_DAYS) {
      ChEvent *e = &out2[q++];
      memset(e, 0, sizeof *e);
      snprintf(e->imdb, sizeof e->imdb, "%s", r->imdb);
      snprintf(e->title_text, sizeof e->title_text, "%s", r->title_text);
      snprintf(e->data, sizeof e->data, "%s", r->digital);
      if (r->flat == 1) snprintf(e->prov, sizeof e->prov, "%s", r->prov);
      e->digital = 1;
      continue;
    }
    d = r->arrived[0] ? daysSince(r->arrived, today) : 100000;
    if (r->flat == 1 && d >= 0 && d <= CH_WINDOW_DAYS) {
      ChEvent *e = &out2[q++];
      memset(e, 0, sizeof *e);
      snprintf(e->imdb, sizeof e->imdb, "%s", r->imdb);
      snprintf(e->title_text, sizeof e->title_text, "%s", r->title_text);
      snprintf(e->data, sizeof e->data, "%s", r->arrived);
      snprintf(e->prov, sizeof e->prov, "%s", r->prov);
      e->digital = 0;
    }
  }
  pthread_mutex_unlock(&lock);
  return q;
}
