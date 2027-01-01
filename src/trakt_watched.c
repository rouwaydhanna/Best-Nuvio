#include "trakt_watched.h"
#include "trakt.h"
#include "trakt_ratings.h"
#include "dropped.h"
#include "watched_ep.h"
#include "net.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern void cat_history_set_id(const char *imdb, const char *kind, int watched);
extern int  desc_refresh_watchlist(void);

// How often /sync/last_activities is asked (a few hundred bytes). The big
// lists are only downloaded when it says they changed.
#define TV_INTERVAL 300
// ... and when somebody opens a page that shows it (trakt_watched_look).
#define TV_INTERVAL_LOOK 15

// ------------------------------------------------------------------ parsers

// Counts of the last shows read (all shows, unique episodes), for Settings.
static int ultSeries, ultEpisodes;

static int cmpTitle(const void *a, const void *b) {
  return strcmp(((const TvTitle *)a)->id, ((const TvTitle *)b)->id);
}
static int cmpEp(const void *a, const void *b) {
  const TvEpisode *x = a, *y = b;
  int c = strcmp(x->id, y->id);
  if (c) return c;
  if (x->temp != y->temp) return x->temp - y->temp;
  return x->ep - y->ep;
}
// Sorted and without repeats, so the diff below is a binary search.
static int sortTitles(TvTitle *v, int n) {
  int k = 0;
  if (n <= 0) return 0;
  qsort(v, (size_t)n, sizeof *v, cmpTitle);
  for (int i = 1; i < n; i++) if (strcmp(v[i].id, v[k].id)) v[++k] = v[i];
  return k + 1;
}
static int sortEps(TvEpisode *v, int n) {
  int k = 0;
  if (n <= 0) return 0;
  qsort(v, (size_t)n, sizeof *v, cmpEp);
  for (int i = 1; i < n; i++) if (cmpEp(&v[i], &v[k])) v[++k] = v[i];
  return k + 1;
}

// Ids of the object named `nome` ("movie"/"show") inside [p, f): the IMDb id
// into dst (empty when Trakt has none) and the TMDB one into *tmdb. 1 when
// there is at least one of them.
static int idsOf(const char *p, const char *f, const char *name_str, char *dst, size_t size,
                 long *tmdb, const char **objIni, const char **objEnd) {
  char key2[16];
  snprintf(key2, sizeof key2, "\"%s\"", name_str);
  const char *o = strstr(p, key2);
  dst[0] = 0; *tmdb = 0;
  if (!o || o >= f) return 0;
  o = strchr(o, '{');
  if (!o || o >= f) return 0;
  const char *of = js_end(o);
  if (!of) return 0;
  const char *ids = strstr(o, "\"ids\"");
  if (!ids || ids >= of) return 0;
  const char *io = strchr(ids, '{');
  if (!io || io >= of) return 0;
  const char *iff = js_end(io);
  js_text(io, iff, "imdb", dst, size);
  if (strncmp(dst, "tt", 2)) dst[0] = 0;
  *tmdb = (long)js_num(io, iff, "tmdb", 0);
  if (*tmdb < 0) *tmdb = 0;
  if (objIni) *objIni = o;
  if (objEnd) *objEnd = of;
  return dst[0] || *tmdb > 0;
}
// The title's key: the IMDb id, else "tmdb:<n>".
static void keyOf(char *dst, size_t size, const char *imdb, long tmdb) {
  if (imdb[0]) snprintf(dst, size, "%s", imdb);
  else snprintf(dst, size, "tmdb:%ld", tmdb);
}

TvTitle *trakt_watched_read_movies(const char *json, int *n) {
  int cap = 0, k = 0;
  *n = 0;
  if (!json) return NULL;
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) cap++;
  TvTitle *v = calloc(cap ? (size_t)cap : 1, sizeof *v);
  if (!v) return NULL;
  for (const char *p = js_root_array(json); p && k < cap; p = js_next(js_end(p))) {
    const char *f = js_end(p);
    if (!f) break;
    char imdb[24];
    long tmdb;
    if (!idsOf(p, f, "movie", imdb, sizeof imdb, &tmdb, NULL, NULL)) continue;
    keyOf(v[k].id, sizeof v[k].id, imdb, tmdb);
    v[k++].tmdb = tmdb;
  }
  *n = sortTitles(v, k);
  return v;
}

// "completed": false inside [ep, fe)?
static int completeFake(const char *ep, const char *fe) {
  const char *c = strstr(ep, "\"completed\"");
  if (!c || c >= fe) return 0;
  c += 11;
  while (c < fe && (*c == ' ' || *c == ':' || *c == '\t')) c++;
  return c < fe && !strncmp(c, "false", 5);
}

TvTitle *trakt_watched_read_series(const char *json, int *n, TvEpisode **eps, int *nEps) {
  int cap = 0, k = 0, capE = 0, ke = 0, nShows = 0, epsUnique = 0;
  *n = 0; *eps = NULL; *nEps = 0;
  if (!json) return NULL;
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) cap++;
  // Episodes: a generous first guess, grown on demand.
  capE = cap * 64 + 64;
  TvTitle *v = calloc(cap ? (size_t)cap : 1, sizeof *v);
  TvEpisode *e = malloc((size_t)capE * sizeof *e);
  if (!v || !e) { free(v); free(e); return NULL; }
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) {
    const char *f = js_end(p), *so = NULL, *sf = NULL;
    char imdb[24], id[16], idTmdb[16] = "", reset[40] = "";
    long tmdb;
    if (!f) break;
    if (!idsOf(p, f, "show", imdb, sizeof imdb, &tmdb, &so, &sf)) continue;
    keyOf(id, sizeof id, imdb, tmdb);
    if (imdb[0] && tmdb > 0) snprintf(idTmdb, sizeof idTmdb, "tmdb:%ld", tmdb);
    nShows++;
    int aired = (int)js_num(so, sf, "aired_episodes", 0);
    // reset_at: the person started a rewatch on Trakt. Trakt's progress only
    // counts plays after it, so do we. It sits at the item's top level, before
    // "show"; a null value leaves `reset` empty.
    { const char *r = strstr(p, "\"reset_at\"");
      if (r && r < so) js_text(p, so, "reset_at", reset, sizeof reset); }
    long long resetMs = reset[0] ? js_ms_iso(reset) : 0;
    int watchedAired = 0, watchedAll = 0, airedTemps = 0;
    const char *temps = js_array(sf, f, "seasons");
    for (; temps && temps < f && *temps == '{'; temps = js_next(js_end(temps))) {
      const char *ft = js_end(temps);
      if (!ft) break;
      int nt = (int)js_num(temps, ft, "number", -1);
      if (nt > 0) airedTemps += (int)js_num(temps, ft, "aired", 0);
      const char *ep = js_array(temps, ft, "episodes");
      for (; nt >= 0 && ep && ep < ft && *ep == '{'; ep = js_next(js_end(ep))) {
        const char *fe = js_end(ep);
        if (!fe) break;
        int ne = (int)js_num(ep, fe, "number", -1);
        // extended=progress lists EVERY aired episode, each with "completed":
        // true/false. Only the watched ones count; an object without the key
        // (the old seasons format) lists watched episodes only.
        if (ne >= 1 && completeFake(ep, fe)) { if (fe >= ft) break; continue; }
        if (ne >= 1) {
          if (resetMs) {
            char q[40] = "";
            js_text(ep, fe, "last_watched_at", q, sizeof q);
            if (q[0] && js_ms_iso(q) <= resetMs) { if (fe >= ft) break; continue; }
          }
          if (ke + 2 > capE) {
            int nc = capE * 2;
            TvEpisode *x = realloc(e, (size_t)nc * sizeof *x);
            if (!x) break;
            e = x; capE = nc;
          }
          snprintf(e[ke].id, sizeof e[ke].id, "%s", id);
          e[ke].temp = (short)nt; e[ke].ep = (short)ne;
          ke++;
          if (idTmdb[0]) {
            snprintf(e[ke].id, sizeof e[ke].id, "%s", idTmdb);
            e[ke].temp = (short)nt; e[ke].ep = (short)ne;
            ke++;
          }
          if (nt > 0) watchedAired++;
          watchedAll++;
          epsUnique++;
        }
        if (fe >= ft) break;
      }
      if (ft >= f) break;
    }
    // CAUGHT UP = every aired episode watched, whether the show has ended or
    // is still airing (Roro, 2026-12-09: Breaking Bad had no check on 1.5.99).
    // Trakt's aired_episodes leaves specials out, so season 0 is left out of
    // the count; the second test covers a show whose total does count them.
    // No aired_episodes on the show: the seasons' own "aired" (progress).
    if (aired <= 0) aired = airedTemps;
    if (aired > 0 && (watchedAired >= aired || watchedAll >= aired) && k < cap) {
      snprintf(v[k].id, sizeof v[0].id, "%s", id);
      v[k++].tmdb = tmdb;
    }
  }
  ultSeries = nShows;
  ultEpisodes = epsUnique;
  *n = sortTitles(v, k);
  *eps = e;
  *nEps = sortEps(e, ke);
  return v;
}

static int cmpLast(const void *a, const void *b) {
  return strcmp(((const TvLast *)a)->id, ((const TvLast *)b)->id);
}
TvLast *trakt_watched_read_last(const char *json, int *n) {
  int cap = 0, k = 0;
  TvLast *v;
  *n = 0;
  if (!json) return NULL;
  for (const char *p = js_root_array(json); p; p = js_next(js_end(p))) cap++;
  if (!(v = calloc((size_t)cap * 2 + 1, sizeof *v))) return NULL;
  for (const char *p = js_root_array(json); p && k + 2 <= cap * 2; p = js_next(js_end(p))) {
    const char *f = js_end(p), *so = NULL, *w;
    char imdb[24], when[40] = "";
    long tmdb;
    long long ms;
    if (!f) break;
    if (!idsOf(p, f, "show", imdb, sizeof imdb, &tmdb, &so, NULL)) continue;
    // The show's own date sits before "show"; the ones after it are the episodes'.
    w = strstr(p, "\"last_watched_at\"");
    if (!w || w >= so || !js_text(p, so, "last_watched_at", when, sizeof when)) continue;
    if ((ms = js_ms_iso(when)) <= 0) continue;
    if (imdb[0]) { snprintf(v[k].id, sizeof v[k].id, "%s", imdb); v[k++].ms = ms; }
    if (tmdb > 0) { snprintf(v[k].id, sizeof v[k].id, "tmdb:%ld", tmdb); v[k++].ms = ms; }
  }
  if (k > 1) qsort(v, (size_t)k, sizeof *v, cmpLast);
  *n = k;
  return v;
}

// ------------------------------------------------------------------ state

// What the worker read and the UI thread has not applied yet. Each list is
// handed over only when it was downloaded (a NULL list = unchanged).
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int threadLive, request = 1;
static time_t lastTurn;
static char credUsed[220];              // the Authorization line of the last read
static char brandMovies[40], brandEps[40], brandList[40], brandRated[84], brandDropped[40];  // last_activities of the last good read
static int listSeen;    // brandList says something: discovery was reading the list by then
static TvState state;                  // what Settings shows (trakt_watched_state)
static struct {
  int moviesNew, seriesNew;
  TvTitle *movies; int nMovies;
  TvTitle *series; int nSeries;
  TvEpisode *eps; int nEps;
  TvLast *last; int nLast;
} ready;

// Applied (UI thread only): what is marked now because Trakt said so.
static TvTitle *aMovies, *aSeries;
static TvEpisode *aEps;
static int inMovies, inSeries, inEps;
static TvLast *aLast;                   // when each show was watched last
static int inLast;
static int epsKnown;
int trakt_watched_known(void) { return epsKnown; }

long long trakt_watched_last_ms(const char *id) {
  TvLast want, *v;
  if (!id || !*id || !inLast) return 0;
  // "tt0903747:1:2" is an episode of tt0903747.
  if (!strncmp(id, "tt", 2)) snprintf(want.id, sizeof want.id, "%.*s", (int)strcspn(id, ":"), id);
  else snprintf(want.id, sizeof want.id, "%s", id);
  v = bsearch(&want, aLast, (size_t)inLast, sizeof *aLast, cmpLast);
  return v ? v->ms : 0;
}

typedef struct { const char *cab[4]; char aut[220], key2[140]; } TvCab;

// `campo` of the object `grupo` in /sync/last_activities.
static void activity(const char *body_text, const char *group2, const char *field,
                      char *dst, size_t size) {
  char key2[24];
  dst[0] = 0;
  snprintf(key2, sizeof key2, "\"%s\"", group2);
  const char *g = strstr(body_text, key2);
  if (!g) return;
  g = strchr(g, '{');
  if (!g) return;
  js_text(g, js_end(g), field, dst, size);
}

static void *thread(void *arg) {
  TvCab *c = arg;
  char mf[40] = "", me[40] = "", ml[40] = "", rm[40] = "", rs[40] = "", md[40] = "", mr[84];
  int st = 0;
  pthread_mutex_lock(&lock);
  state.state = TV_RUNNING;
  pthread_mutex_unlock(&lock);
  char *ativ = net_download_st("https://api.trakt.tv/sync/last_activities", 15, c->cab, &st);
  int ativOk = ativ && st >= 200 && st < 300;
  if (ativOk) {
    activity(ativ, "movies", "watched_at", mf, sizeof mf);
    activity(ativ, "episodes", "watched_at", me, sizeof me);
    activity(ativ, "watchlist", "updated_at", ml, sizeof ml);
    activity(ativ, "movies", "rated_at", rm, sizeof rm);
    activity(ativ, "shows", "rated_at", rs, sizeof rs);
    activity(ativ, "shows", "dropped_at", md, sizeof md);
  }
  free(ativ);
  snprintf(mr, sizeof mr, "%s %s", rm, rs);
  if (!ativOk) {
    // Trakt refused or did not answer: nothing else is asked this round.
    pthread_mutex_lock(&lock);
    state.state = TV_ERROR;
    state.errorHttp = st;
    threadLive = 0;
    pthread_mutex_unlock(&lock);
    printf("[trakt_watched] last_activities failed (HTTP %d)\n", st);
    fflush(stdout);
    free(c);
    return NULL;
  }
  pthread_mutex_lock(&lock);
  int wantsMovies = !mf[0] || strcmp(mf, brandMovies);
  int wantsEps = !me[0] || strcmp(me, brandEps);
  int wantsRated = !rm[0] || !rs[0] || strcmp(mr, brandRated) || !trakt_ratings_known();
  // An episode watched anywhere takes its show back from the dropped ones.
  int wantsDropped = wantsEps || strcmp(md, brandDropped);
  // The first answer only says where the watchlist stands: discovery is reading it.
  int wantsList = listSeen && (!ml[0] || strcmp(ml, brandList) || trakt_watchlist_count() < 0);
  if (!listSeen) { snprintf(brandList, sizeof brandList, "%s", ml); listSeen = 1; }
  pthread_mutex_unlock(&lock);

  TvTitle *movies = NULL, *series = NULL; TvEpisode *eps = NULL; TvLast *last = NULL;
  int nf = 0, ns = 0, ne = 0, nw = 0, okF = 0, okS = 0, okL = 0, okR = 0, failed = 0;
  // First: short, and somebody may be looking at a title's card already.
  if (wantsRated) {
    okR = trakt_ratings_read(c->cab);
    if (!okR) failed = 1;
  }
  int okD = wantsDropped && dropped_read(c->cab);
  if (wantsMovies) {
    // Paginated since July 2026 (trakt.c trakt_download_pages): one plain
    // request only brought the 100 most recent.
    char *b = trakt_download_pages("https://api.trakt.tv/sync/watched/movies", 250, c->cab);
    if (b) { movies = trakt_watched_read_movies(b, &nf); okF = movies != NULL; free(b); }
    if (!okF) failed = 1;
  }
  if (wantsEps) {
    // Seasons and episodes only come with extended=progress now (100 per
    // page); the plain list has just title, ids and aired_episodes.
    char *b = trakt_download_pages("https://api.trakt.tv/sync/watched/shows?extended=progress", 100, c->cab);
    if (!b) b = trakt_download_pages("https://api.trakt.tv/sync/watched/shows?extended=full,progress", 100, c->cab);
    if (b) {
      series = trakt_watched_read_series(b, &ns, &eps, &ne); okS = series != NULL;
      last = trakt_watched_read_last(b, &nw);
      free(b);
    }
    if (!okS) failed = 1;
  }
  if (wantsList) {
    okL = desc_refresh_watchlist();
    if (!okL) failed = 1;
  }
  pthread_mutex_lock(&lock);
  if (okF) {
    free(ready.movies); ready.movies = movies; ready.nMovies = nf; ready.moviesNew = 1;
    snprintf(brandMovies, sizeof brandMovies, "%s", mf);
    state.movies = nf;
  } else free(movies);
  if (okS) {
    free(ready.series); free(ready.eps); free(ready.last);
    ready.series = series; ready.nSeries = ns; ready.eps = eps; ready.nEps = ne; ready.seriesNew = 1;
    ready.last = last; ready.nLast = nw;
    snprintf(brandEps, sizeof brandEps, "%s", me);
    state.series = ultSeries;
    state.completed_ones = ns;
    state.episodes = ultEpisodes;
  } else { free(series); free(eps); free(last); }
  if (okR) snprintf(brandRated, sizeof brandRated, "%s", mr);
  if (okD) snprintf(brandDropped, sizeof brandDropped, "%s", md);
  if (okL) snprintf(brandList, sizeof brandList, "%s", ml);
  state.state = failed ? TV_ERROR : TV_OK;
  state.errorHttp = failed ? -1 : 0;
  if (!failed) state.when = time(NULL);
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  if (okF || okS) {
    printf("[trakt_watched] %s%s: %d movies, %d finished series, %d episodes\n",
           okF ? "movies" : "", okS ? (okF ? "+series" : "series") : "", nf, ns, ne);
    fflush(stdout);
  }
  free(c);
  return NULL;
}

void trakt_watched_state(TvState *out) {
  pthread_mutex_lock(&lock);
  *out = state;
  pthread_mutex_unlock(&lock);
  out->list = trakt_watchlist_count();
  if (out->list < 0) out->list = 0;
}

void trakt_watched_look(void) {
  pthread_mutex_lock(&lock);
  if (time(NULL) - lastTurn >= TV_INTERVAL_LOOK) request = 1;
  pthread_mutex_unlock(&lock);
}

void trakt_watched_sync_now(void) {
  pthread_mutex_lock(&lock);
  // Forget what was read, so every list is downloaded again whatever
  // /sync/last_activities says; the diff on apply still unmarks what is gone.
  brandMovies[0] = brandEps[0] = brandList[0] = brandRated[0] = brandDropped[0] = 0;
  request = 1;
  if (!threadLive) state.state = TV_RUNNING;   // the row says so at once
  pthread_mutex_unlock(&lock);
}

// Marks `novo` and unmarks what was in `velho` and is gone. Both sorted.
static void markTitle(const TvTitle *t, const char *kind, int watched) {
  cat_history_set_id(t->id, kind, watched);
  if (t->tmdb > 0 && strncmp(t->id, "tmdb:", 5)) {
    char alt[24];
    snprintf(alt, sizeof alt, "tmdb:%ld", t->tmdb);
    cat_history_set_id(alt, kind, watched);
  }
}
static void applyTitles(const TvTitle *old, int nv, const TvTitle *new_one, int nn,
                           const char *kind) {
  for (int i = 0; i < nn; i++) markTitle(&new_one[i], kind, 1);
  for (int i = 0; i < nv; i++)
    if (!bsearch(&old[i], new_one, (size_t)nn, sizeof *new_one, cmpTitle))
      markTitle(&old[i], kind, 0);
}

static void forgetApplied(void) {
  // Unmark what this module marked: a different Trakt account (profile switch)
  // or no account must not keep the previous one's marks.
  for (int i = 0; i < inMovies; i++) markTitle(&aMovies[i], "movie", 0);
  for (int i = 0; i < inSeries; i++) markTitle(&aSeries[i], "series", 0);
  for (int i = 0; i < inEps; i++) watched_ep_set(aEps[i].id, aEps[i].temp, aEps[i].ep, 0);
  free(aMovies); free(aSeries); free(aEps); free(aLast);
  aMovies = aSeries = NULL; aEps = NULL; aLast = NULL;
  inMovies = inSeries = inEps = inLast = epsKnown = 0;
}

void trakt_watched_pump(void) {
  TvCab cab;
  int on = trakt_headers(cab.cab, cab.aut, sizeof cab.aut, cab.key2, sizeof cab.key2);
  pthread_mutex_lock(&lock);
  // 1. Apply what the worker brought.
  if (ready.moviesNew) {
    applyTitles(aMovies, inMovies, ready.movies, ready.nMovies, "movie");
    free(aMovies); aMovies = ready.movies; inMovies = ready.nMovies;
    ready.movies = NULL; ready.moviesNew = 0;
  }
  if (ready.seriesNew) {
    applyTitles(aSeries, inSeries, ready.series, ready.nSeries, "series");
    free(aSeries); aSeries = ready.series; inSeries = ready.nSeries;
    for (int i = 0; i < ready.nEps; i++)
      watched_ep_set(ready.eps[i].id, ready.eps[i].temp, ready.eps[i].ep, 1);
    for (int i = 0; i < inEps; i++)
      if (!bsearch(&aEps[i], ready.eps, (size_t)ready.nEps, sizeof *aEps, cmpEp))
        watched_ep_set(aEps[i].id, aEps[i].temp, aEps[i].ep, 0);
    free(aEps); aEps = ready.eps; inEps = ready.nEps;
    free(aLast); aLast = ready.last; inLast = ready.last ? ready.nLast : 0;
    ready.series = NULL; ready.eps = NULL; ready.last = NULL; ready.seriesNew = 0; epsKnown = 1;
  }
  // 2. A different account (or none): forget, and read again from scratch.
  const char *cred = on ? cab.aut : "";
  if (strcmp(cred, credUsed)) {
    if (threadLive) { pthread_mutex_unlock(&lock); return; }   // let the old read land first
    if (credUsed[0]) forgetApplied();
    free(ready.movies); free(ready.series); free(ready.eps); free(ready.last);
    memset(&ready, 0, sizeof ready);
    brandMovies[0] = brandEps[0] = brandList[0] = brandRated[0] = brandDropped[0] = 0;
    listSeen = 0;
    memset(&state, 0, sizeof state);
    snprintf(credUsed, sizeof credUsed, "%s", cred);
    request = 1;
  }
  // 3. Start a read when due.
  time_t now = time(NULL);
  if (on && !threadLive && (request || now - lastTurn >= TV_INTERVAL)) {
    TvCab *c = malloc(sizeof *c);
    if (c) {
      *c = cab;
      c->cab[0] = c->aut; c->cab[2] = c->key2;   // point into the copy
      pthread_t t;
      if (pthread_create(&t, NULL, thread, c) == 0) {
        pthread_detach(t);
        threadLive = 1; request = 0; lastTurn = now;
      } else {
        free(c); lastTurn = now;
      }
    }
  }
  pthread_mutex_unlock(&lock);
}
