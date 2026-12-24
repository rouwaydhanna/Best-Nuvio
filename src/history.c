#include "history.h"
#include "about.h"
#include "trakt.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Re-read at most this often: the Schedule is opened and closed often and the
// list only changes when something is watched.
#define HIST_INTERVAL 120

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static HistItem list[HIST_MAX];
static int nList, version, state, threadLive, hasList;
// Pages read so far (1 = only the first) and whether Trakt has no more.
static int pages, end_pos;
static time_t lastTurn;
static char credUsed[220];

// "2026-12-11T19:40:00.000Z" -> local day and time on the TV's clock.
static void whenLocal(long long ms, char *data, size_t td, char *hour, size_t th) {
  time_t t = (time_t)(ms / 1000);
  struct tm lt;
  data[0] = hour[0] = 0;
  if (ms <= 0 || !localtime_r(&t, &lt)) return;
  strftime(data, td, "%Y-%m-%d", &lt);
  strftime(hour, th, "%H:%M", &lt);
}

// Object `nome` ("movie"/"show"/"episode") inside [p, f): its span.
static int object(const char *p, const char *f, const char *name_str,
                  const char **oi, const char **of) {
  char key2[16];
  const char *o = p;
  size_t kl;
  snprintf(key2, sizeof key2, "\"%s\"", name_str);
  kl = strlen(key2);
  // The same word can come first as a VALUE ("type":"episode"): skip any
  // occurrence that is not followed by ':' and an object.
  while ((o = strstr(o, key2)) != NULL && o < f) {
    const char *q = o + kl;
    while (q < f && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
    if (q < f && *q == ':') {
      q++;
      while (q < f && (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')) q++;
      if (q < f && *q == '{') {
        *oi = q;
        *of = js_end(q);
        return *of != NULL && *of <= f;
      }
    }
    o += kl;
  }
  return 0;
}

// Ids of the object [o, of): "tt..." or "tmdb:<n>". Only the object's own
// "ids" (the first one inside it) — the episode's ids sit in its own object.
static void idOf(const char *o, const char *of, char *dst, size_t size) {
  const char *ids = strstr(o, "\"ids\""), *io, *iff;
  char imdb[24] = "";
  long tmdb;
  dst[0] = 0;
  if (!ids || ids >= of) return;
  io = strchr(ids, '{');
  if (!io || io >= of) return;
  iff = js_end(io);
  js_text(io, iff, "imdb", imdb, sizeof imdb);
  tmdb = (long)js_num(io, iff, "tmdb", 0);
  if (!strncmp(imdb, "tt", 2)) snprintf(dst, size, "%s", imdb);
  else if (tmdb > 0) snprintf(dst, size, "tmdb:%ld", tmdb);
}

// The first `chave` value at THIS object's own level, not inside nested
// objects/arrays (the show's "title" must not be read from the episode).
static const char *level(const char *o, const char *of, const char *key2) {
  char k[40];
  int prof = 0, emStr = 0;
  size_t kl;
  const char *p;
  snprintf(k, sizeof k, "\"%s\"", key2);
  kl = strlen(k);
  for (p = o + 1; p < of; p++) {
    if (emStr) {
      if (*p == '\\' && p + 1 < of) p++;
      else if (*p == '"') emStr = 0;
      continue;
    }
    if (*p == '{' || *p == '[') { prof++; continue; }
    if (*p == '}' || *p == ']') { prof--; continue; }
    if (*p == '"') {
      if (prof == 0 && (size_t)(of - p) > kl && !strncmp(p, k, kl)) return p;
      emStr = 1;
    }
  }
  return NULL;
}
static void textLevel(const char *o, const char *of, const char *key2,
                       char *dst, size_t size) {
  const char *p = level(o, of, key2);
  dst[0] = 0;
  if (p) js_text(p, of, key2, dst, size);
}
static double numLevel(const char *o, const char *of, const char *key2, double default_) {
  const char *p = level(o, of, key2);
  return p ? js_num(p, of, key2, default_) : default_;
}

int history_same(const HistItem *a, const HistItem *b) {
  long long d = a->whenMs - b->whenMs;
  if (d < 0) d = -d;
  return a->movie == b->movie && !strcmp(a->imdb, b->imdb) &&
         a->season == b->season && a->episode2 == b->episode2 &&
         d < 6LL * 3600 * 1000;
}

int history_read(const char *body_text, HistItem *v, int max, int *raw) {
  const char *p;
  int n = 0;
  if (raw) *raw = 0;
  if (!body_text || !v || max <= 0) return 0;
  p = strchr(body_text, '[');
  if (!p) return 0;
  p++;
  while (*p && n < max) {
    const char *f, *oi, *of, *ei, *ef;
    HistItem h;
    char when[40] = "";
    int k, repeated2 = 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_end(p);
    if (!f) break;
    memset(&h, 0, sizeof h);
    if (raw) (*raw)++;
    textLevel(p, f, "watched_at", when, sizeof when);
    h.whenMs = when[0] ? js_ms_iso(when) : 0;
    if (object(p, f, "episode", &ei, &ef) && object(p, f, "show", &oi, &of)) {
      idOf(oi, of, h.imdb, sizeof h.imdb);
      textLevel(oi, of, "title", h.title_text, sizeof h.title_text);
      h.year = (int)numLevel(oi, of, "year", 0);
      h.duration = (int)numLevel(ei, ef, "runtime", 0);
      if (!h.duration) h.duration = (int)numLevel(oi, of, "runtime", 0);
      h.season = (int)numLevel(ei, ef, "season", 0);
      h.episode2  = (int)numLevel(ei, ef, "number", 0);
      textLevel(ei, ef, "title", h.nameEp, sizeof h.nameEp);
      textLevel(ei, ef, "overview", h.synopsis, sizeof h.synopsis);
    } else if (object(p, f, "movie", &oi, &of)) {
      h.movie = 1;
      idOf(oi, of, h.imdb, sizeof h.imdb);
      textLevel(oi, of, "title", h.title_text, sizeof h.title_text);
      h.year = (int)numLevel(oi, of, "year", 0);
      h.duration = (int)numLevel(oi, of, "runtime", 0);
    }
    p = js_next(f);
    if (!p) p = "";
    if (!h.imdb[0] || !h.title_text[0]) continue;
    if (h.year < 0) h.year = 0;
    if (h.duration < 0) h.duration = 0;
    // A DOUBLE SCROBBLE (the same movie / episode twice within 6 hours) shows
    // once; a real rewatch days later is a watch of its own and stays.
    for (k = 0; k < n; k++)
      if (history_same(&v[k], &h)) { repeated2 = 1; break; }
    if (repeated2) continue;
    whenLocal(h.whenMs, h.data, sizeof h.data, h.hour, sizeof h.hour);
    v[n++] = h;
  }
  return n;
}

// What the page says about each title itself goes to about.c, for Yours and the Library.
static void tellAbout(const char *body_text) {
  for (const char *p = js_root_array(body_text), *f; p; p = js_next(f)) {
    const char *oi, *of;
    char id[24];
    int shows;
    if (!(f = js_end(p))) break;
    shows = object(p, f, "show", &oi, &of);
    if (!shows && !object(p, f, "movie", &oi, &of)) continue;
    idOf(oi, of, id, sizeof id);
    about_trakt(id, shows, oi, of);
  }
  about_save();
}

typedef struct { const char *cab[4]; char aut[220], key2[140]; int page; } HistCab;

// Appends `novo` to the list, skipping double scrobbles of what is already
// there. Called under the lock.
static void append(const HistItem *new_one, int nn) {
  int i, k;
  for (i = 0; i < nn && nList < HIST_MAX; i++) {
    int rep = 0;
    for (k = nList - 1; k >= 0 && k >= nList - 60; k--)
      if (history_same(&list[k], &new_one[i])) { rep = 1; break; }
    if (!rep) list[nList++] = new_one[i];
  }
}

static void *thread(void *arg) {
  HistCab *c = arg;
  HistItem *new_one = calloc(HIST_PAGE, sizeof *new_one);
  char url[200];
  char *body_text;
  int n = 0, raw = 0;
  snprintf(url, sizeof url,
           "https://api.trakt.tv/sync/history?extended=full&page=%d&limit=%d",
           c->page, HIST_PAGE);
  body_text = new_one ? net_download_with(url, 20, c->cab) : NULL;
  if (body_text) { n = history_read(body_text, new_one, HIST_PAGE, &raw); tellAbout(body_text); }
  pthread_mutex_lock(&lock);
  if (body_text && !strcmp(credUsed, c->aut)) {
    if (c->page == 1) {
      // A REFRESH OF PAGE 1 keeps the older pages already loaded: the new
      // page goes in front, then what was loaded and is older than its end.
      HistItem *old = malloc(sizeof *old * (size_t)(nList ? nList : 1));
      int nv = nList, i;
      long long cut = n > 0 ? new_one[n - 1].whenMs : 0;
      if (old && nv) memcpy(old, list, sizeof *old * (size_t)nv);
      nList = 0;
      append(new_one, n);
      if (old && pages > 1)
        for (i = 0; i < nv; i++)
          if (old[i].whenMs < cut) append(&old[i], 1);
      free(old);
      if (pages < 1) { pages = 1; end_pos = raw < HIST_PAGE; }
    } else {
      append(new_one, n);
      pages = c->page;
      end_pos = raw < HIST_PAGE;
    }
    if (nList >= HIST_MAX) end_pos = 1;
    hasList = 1;
    state = HIST_READY;
  } else if (!body_text) {
    state = hasList ? HIST_READY : HIST_ERROR;
  }
  version++;
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  if (!body_text) fprintf(stderr, "[history] Trakt history page %d failed\n", c->page);
  free(body_text);
  free(new_one);
  free(c);
  return NULL;
}

// Starts the worker for `pagina`. Under the lock.
static void launch(const HistCab *cab, int page) {
  HistCab *c = malloc(sizeof *c);
  pthread_t t;
  if (!c) return;
  *c = *cab;
  c->cab[0] = c->aut; c->cab[2] = c->key2;   // point into the copy
  c->page = page;
  if (pthread_create(&t, NULL, thread, c) == 0) {
    pthread_detach(t);
    threadLive = 1;
  } else free(c);
}

void history_request(void) {
  HistCab cab;
  int on = trakt_headers(cab.cab, cab.aut, sizeof cab.aut, cab.key2, sizeof cab.key2);
  time_t now = time(NULL);
  pthread_mutex_lock(&lock);
  if (!on) cab.aut[0] = 0;
  if (strcmp(credUsed, cab.aut)) {
    // Another account (or none): the old list is not this owner's.
    snprintf(credUsed, sizeof credUsed, "%s", cab.aut);
    nList = 0; hasList = 0; lastTurn = 0; pages = 0; end_pos = 0;
    state = on ? HIST_LOADING : HIST_NO_ACCOUNT;
    version++;
  }
  if (on && !threadLive && (lastTurn == 0 || now - lastTurn >= HIST_INTERVAL)) {
    lastTurn = now;
    if (!hasList) state = HIST_LOADING;
    launch(&cab, 1);
  }
  pthread_mutex_unlock(&lock);
}

int history_more(void) {
  HistCab cab;
  int ok = 0;
  if (!trakt_headers(cab.cab, cab.aut, sizeof cab.aut, cab.key2, sizeof cab.key2)) return 0;
  pthread_mutex_lock(&lock);
  if (!threadLive && hasList && !end_pos && pages >= 1 && !strcmp(credUsed, cab.aut)) {
    launch(&cab, pages + 1);
    ok = threadLive;
    version++;
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

int history_has_more(void) {
  int v;
  pthread_mutex_lock(&lock); v = hasList && !end_pos; pthread_mutex_unlock(&lock);
  return v;
}
int history_fetching(void) {
  int v;
  pthread_mutex_lock(&lock); v = threadLive; pthread_mutex_unlock(&lock);
  return v;
}

int history_version(void) {
  int v;
  pthread_mutex_lock(&lock); v = version; pthread_mutex_unlock(&lock);
  return v;
}
int history_state(void) {
  int v;
  pthread_mutex_lock(&lock); v = state; pthread_mutex_unlock(&lock);
  return v;
}
int history_copy(HistItem *v, int max) {
  int n;
  pthread_mutex_lock(&lock);
  n = nList < max ? nList : max;
  if (n > 0) memcpy(v, list, sizeof *v * (size_t)n);
  pthread_mutex_unlock(&lock);
  return n;
}

void history_set_test(const char *body_text) {
  int raw;
  pthread_mutex_lock(&lock);
  nList = history_read(body_text, list, HIST_MAX, &raw);
  hasList = 1;
  pages = 1;
  end_pos = 0;   // so captures show the "Load more" row
  state = HIST_READY;
  version++;
  pthread_mutex_unlock(&lock);
}
