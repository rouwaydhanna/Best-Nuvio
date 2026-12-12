// Simkl as a source for resume and a destination for the "+". See simkl.h: the
// routes are there (all checked in the official documentation), what was left out and the
// thread model.
#include "simkl.h"
#include "simkl_auth.h"
#include "cloud.h"
#include "net.h"
#include "js.h"
#include "lang.h"
#include "trakt.h"
#include "art_metahub.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define SMK_API "https://api.simkl.com"
// Resume: the same cap as the row (CONT_MAX in discovery.c) with slack for the
// "up next" to compete for a place with the paused ones.
#define SMK_PLAY_MAX 64
// Known Plan to Watch, for the "-" guard. 400 ids x 24 B = ~10 KB; a real
// person's "want to watch" list fits with room to spare.
#define SMK_PTW_MAX 400

int simkl_active(void) { return simkl_auth_token()[0] != 0; }

const char *simkl_notice_no_link(int wantsSimkl) {
  return (wantsSimkl && !simkl_active()) ? SIMKL_LINK : NULL;
}

// ------------------------------------------------------------ JSON por nivel

// Value of key `chave` at DEPTH 1 of the first object in [ini,fim).
// js_text stops at the first "imdb" of the whole span; in a series playback item the
// "episode" block may come before the "show", and in an all-items item the
// "show" is a sibling of fields like "last_watched". Reading by level is what guarantees
// that the title and the imdb are THE WORK'S. *vi/*vf delimit the raw value.
static int valueRoot(const char *ini, const char *end_pos, const char *key2,
                     const char **vi, const char **vf) {
  const char *p = ini;
  size_t n = strlen(key2);
  int prof = 0;
  if (!p) return 0;
  if (!end_pos) end_pos = p + strlen(p);
  while (p < end_pos && *p != '{') p++;
  for (; p < end_pos && *p; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < end_pos && *q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (prof == 1 && (size_t)(q - a) == n && !strncmp(a, key2, n)) {
        const char *v = q + 1;
        while (v < end_pos && (unsigned char)*v <= ' ') v++;
        if (v < end_pos && *v == ':') {
          for (v++; v < end_pos && (unsigned char)*v <= ' '; v++) ;
          *vi = v;
          if (*v == '{' || *v == '[') *vf = js_end(v);
          else if (*v == '"') {
            const char *r = v + 1;
            while (r < end_pos && *r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
            *vf = r < end_pos ? r + 1 : end_pos;
          } else {
            const char *r = v;
            while (r < end_pos && *r != ',' && *r != '}' && *r != ']') r++;
            *vf = r;
          }
          return *vf > *vi;
        }
      }
      if (q >= end_pos || !*q) break;
      p = q;
      continue;
    }
    if (*p == '{' || *p == '[') prof++;
    else if ((*p == '}' || *p == ']') && --prof == 0) break;
  }
  return 0;
}

// The `chave` object at the root ("show", "movie", "episode"). 0 when missing or
// null — all-items sends "next_to_watch": null and playback may have no
// "episode".
static int objectRoot(const char *ini, const char *end_pos, const char *key2,
                      const char **oi, const char **of) {
  return valueRoot(ini, end_pos, key2, oi, of) && **oi == '{';
}

// Title, year and ids.imdb of a work object (show/movie/anime). 0 without imdb.
static int readWork(const char *oi, const char *of, CatItem *d, char *imdb,
                   size_t nImdb) {
  const char *ii, *ifim;
  imdb[0] = 0;
  js_text_root_em(oi, of, "title", d->title_text, sizeof d->title_text);
  if (objectRoot(oi, of, "ids", &ii, &ifim))
    js_text(ii, ifim, "imdb", imdb, nImdb);
  // An id that is not "tt..." is of no use to anyone here: metahub, Cinemeta and the
  // addons index by IMDb. Refusing at read time avoids a card without art.
  if (imdb[0] != 't' || imdb[1] != 't') { imdb[0] = 0; return 0; }
  { int year = (int)js_num(oi, of, "year", 0.0);
    if (year > 1800) snprintf(d->meta, sizeof d->meta, "%d", year); }
  return 1;
}

// ------------------------------------------------------------ leitores puros

int simkl_read_playback(const char *json, CatItem *dst, long long *ids, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_root_array(json); p && *p == '{' && n < max; p = js_next(js_end(p))) {
    const char *f = js_end(p), *oi, *of, *ei = NULL, *ef = NULL, *vi, *vf;
    CatItem *d = &dst[n];
    char imdb[24], when[40] = "";
    int series2 = 0, anime = 0;
    memset(d, 0, sizeof *d);
    if (objectRoot(p, f, "movie", &oi, &of)) series2 = 0;
    else if (objectRoot(p, f, "show", &oi, &of)) series2 = 1;
    else if (objectRoot(p, f, "anime", &oi, &of)) series2 = anime = 1;
    else continue;
    if (!readWork(oi, of, d, imdb, sizeof imdb)) continue;
    if (series2) {
      int t = 0, e = 0;
      if (!objectRoot(p, f, "episode", &ei, &ef)) continue;
      // ANIME ONLY WITH TVDB NUMBERING. The doc: "Anime episodes return both
      // AniDB episode numbers (season, number) and TVDB numbers (tvdb_season,
      // tvdb_number)". The rest of the app speaks TVDB; AniDB would put the card on the
      // wrong episode — worse than not showing it.
      t = (int)js_num(ei, ef, "tvdb_season", 0.0);
      e = (int)js_num(ei, ef, "tvdb_number", 0.0);
      if (!anime && (t <= 0 || e <= 0)) {
        t = (int)js_num(ei, ef, "season", 0.0);
        e = (int)js_num(ei, ef, "episode", 0.0);
        if (e <= 0) e = (int)js_num(ei, ef, "number", 0.0);
      }
      if (t <= 0 || e <= 0) continue;
      d->season = t;
      d->episode2 = e;
      js_text_root_em(ei, ef, "title", d->nameEpisode, sizeof d->nameEpisode);
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
      snprintf(d->kind, sizeof d->kind, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
      snprintf(d->kind, sizeof d->kind, "movie");
    }
    // `progress` is a percentage as a float (0-100, "45.5"). The limits of 1% to
    // 90% are applied in montarContinuar, the same for the three sources.
    if (valueRoot(p, f, "progress", &vi, &vf)) d->progress = (int)atof(vi);
    if (js_text_root_em(p, f, "paused_at", when, sizeof when))
      d->resumedMs = js_ms_iso(when);
    if (ids) {
      // The ROOT's "id" is the playback record's — what DELETE
      // /sync/playback/{id} asks for. "64bit integer" in the doc: atof stores integers
      // exactly up to 2^53, and Simkl's id is far from that.
      ids[n] = valueRoot(p, f, "id", &vi, &vf) ? (long long)atof(vi) : 0;
    }
    n++;
  }
  return n;
}

int simkl_read_watching(const char *json, CatItem *dst, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  // With nothing in "watching" Simkl responds `null` or `{}` — js_array returns
  // NULL and the loop doesn't even start.
  for (p = js_array(json, NULL, "shows"); p && *p == '{' && n < max;
       p = js_next(js_end(p))) {
    const char *f = js_end(p), *oi, *of;
    CatItem *d = &dst[n];
    char imdb[24], next[16] = "", when[40] = "";
    int t = 0, e = 0;
    memset(d, 0, sizeof *d);
    // "S01E05". When caught up with what has aired it comes null, and then there is nothing to follow.
    if (!js_text_root_em(p, f, "next_to_watch", next, sizeof next)) continue;
    if (sscanf(next, "S%dE%d", &t, &e) != 2 || t <= 0 || e <= 0) continue;
    if (!objectRoot(p, f, "show", &oi, &of)) continue;
    if (!readWork(oi, of, d, imdb, sizeof imdb)) continue;
    d->season = t;
    d->episode2 = e;
    d->progress = 0;
    snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
    snprintf(d->kind, sizeof d->kind, "series");
    // The "up next" instant is that of the LAST EPISODE WATCHED, as on Trakt
    // (ult[].whenMs): it is what says when the person touched this series.
    if (js_text_root_em(p, f, "last_watched_at", when, sizeof when))
      d->resumedMs = js_ms_iso(when);
    n++;
  }
  return n;
}

int simkl_read_plantowatch(const char *json, int series2, CatItem *dst, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_array(json, NULL, series2 ? "shows" : "movies"); p && *p == '{' && n < max;
       p = js_next(js_end(p))) {
    const char *f = js_end(p), *oi, *of;
    CatItem *d = &dst[n];
    char imdb[24];
    memset(d, 0, sizeof *d);
    if (!objectRoot(p, f, series2 ? "show" : "movie", &oi, &of)) continue;
    if (!readWork(oi, of, d, imdb, sizeof imdb)) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->kind, sizeof d->kind, "%s", series2 ? "series" : "movie");
    d->inList = 1;
    // The same finish as trakt_list: deterministic art by IMDb, without
    // a GET per item, and the usual genre for the poster's caption.
    art_metahub_fill(d);
    snprintf(d->genre_name, sizeof d->genre_name, "%s",
             i18n(series2 ? "TV Show" : "Filme"));
    snprintf(d->age_rating, sizeof d->age_rating, "14");
    n++;
  }
  return n;
}

static int imdbValid(const char *s) {
  int i;
  if (!s || s[0] != 't' || s[1] != 't' || !s[2]) return 0;
  for (i = 2; s[i] && s[i] != ':'; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return i < 20;
}

int simkl_body_list(char *dst, size_t size, const char *imdb,
                      const char *kind, int add) {
  char id[24];
  const char *dp;
  size_t k;
  int w;
  if (!dst || !size || !imdbValid(imdb)) return 0;
  dp = strchr(imdb, ':');
  k = dp ? (size_t)(dp - imdb) : strlen(imdb);
  if (k >= sizeof id) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  // Movie and series in separate vectors, as on Trakt: an IMDb id resolved
  // in the wrong scope matches another title, or none. Anime goes in "shows" — the
  // doc for add-to-list and history/remove accepts both there.
  w = snprintf(dst, size,
               add ? "{\"%s\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"%s\"}}]}"
                         : "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
               (kind && !strcmp(kind, "series")) ? "shows" : "movies", id);
  return w > 0 && (size_t)w < size;
}

const char *simkl_route_list(int add) {
  return add ? "/sync/add-to-list" : "/sync/history/remove";
}

// ------------------------------------------------------------ history (watched)
//
// Bodies of /sync/history and /sync/history/remove. See simkl.h for the routes and the
// source; here only the assembly, pure, so the test can check text against text.

// Appends with snprintf and says whether it fit. `*u` advances; if it overflowed, the whole body is
// refused (0) instead of coming out cut off — half a JSON the server reads as
// 400, or worse, as another title.
static int attach(char *dst, size_t size, size_t *u, const char *fmt, int a, int b) {
  int w;
  if (*u >= size) return 0;
  w = snprintf(dst + *u, size - *u, fmt, a, b);
  if (w < 0 || (size_t)w >= size - *u) return 0;
  *u += (size_t)w;
  return 1;
}

static int baseImdb(const char *imdb, char *id, size_t size) {
  size_t k;
  if (!imdbValid(imdb)) return 0;
  k = strcspn(imdb, ":");
  if (k >= size) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  return 1;
}

int simkl_body_history_eps(char *dst, size_t size, const char *imdb,
                              const WatchedPair *pairs, int count) {
  char id[24], made[SMK_BATCH_MAX];
  size_t u = 0;
  int i, j, prim = 1;
  if (!dst || !size || !pairs || count < 1 || !baseImdb(imdb, id, sizeof id)) return 0;
  if (count > SMK_BATCH_MAX) count = SMK_BATCH_MAX;
  memset(made, 0, sizeof made);
  { int w = snprintf(dst, size, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= size) return 0;
    u = (size_t)w; }
  // GROUPS BY SEASON without assuming order, like trakt_episodes_mark: the
  // "up to here" batch crosses seasons and each one has to appear ONCE.
  // Without watched_at: the doc says the server uses the request's time.
  for (i = 0; i < count; i++) {
    int primEp = 1;
    if (made[i]) continue;
    if (!attach(dst, size, &u, prim ? "{\"number\":%d,\"episodes\":[" : ",{\"number\":%d,\"episodes\":[",
                pairs[i].season, 0)) return 0;
    prim = 0;
    for (j = i; j < count; j++) {
      if (made[j] || pairs[j].season != pairs[i].season) continue;
      made[j] = 1;
      if (!attach(dst, size, &u, primEp ? "{\"number\":%d}" : ",{\"number\":%d}",
                  pairs[j].episode2, 0)) return 0;
      primEp = 0;
    }
    if (!attach(dst, size, &u, "]}", 0, 0)) return 0;
  }
  return attach(dst, size, &u, "]}]}", 0, 0);
}

int simkl_body_history_title(char *dst, size_t size, const char *imdb,
                                 const char *kind, const int *seasons,
                                 int nt, int watched) {
  char id[24];
  size_t u = 0;
  int i, series2 = kind && !strcmp(kind, "series");
  if (!dst || !size || !baseImdb(imdb, id, sizeof id)) return 0;
  if (!series2 || watched) {
    // Movie (both directions) and marked series: the object with ids only. For
    // a series, the mark-as-watched guide: "Drop both seasons and episodes" marks
    // every episode.
    int w = snprintf(dst, size, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
                     series2 ? "shows" : "movies", id);
    return w > 0 && (size_t)w < size;
  }
  // UNMARKING A SERIES WITHOUT SEASONS DELETES THE SERIES FROM SIMKL'S LIBRARY (warning
  // on the remove-from-history page). With the list of seasons, each entry without
  // `episodes` is expanded by the server and the series stays in the library. Without a
  // known season there is no safe body: 0, and nothing is sent.
  if (!seasons || nt < 1) return 0;
  { int w = snprintf(dst, size, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= size) return 0;
    u = (size_t)w; }
  for (i = 0; i < nt; i++)
    if (!attach(dst, size, &u, i ? ",{\"number\":%d}" : "{\"number\":%d}", seasons[i], 0))
      return 0;
  return attach(dst, size, &u, "]}]}", 0, 0);
}

const char *simkl_route_history(int watched) {
  return watched ? "/sync/history" : "/sync/history/remove";
}

// ------------------------------------------------------------ transporte

// A request to the api. `consulta` goes AFTER the three mandatory parameters.
// `metodo`: 'G' GET, 'P' POST, 'D' DELETE. The token goes only in the header, and
// nothing here prints the URL — the client_id is not a secret, but the app's habit is
// to log only the path (see net_url_public).
static char *ask_for(char method, const char *path_str, const char *query,
                   const char *body_text, int *st) {
  char url[640], cid[200], name_str[120], aut[400];
  const char *cab[4];
  char *r;
  *st = 0;
  if (!simkl_active() || !cloud_simkl_client()[0]) return NULL;
  cloud_url_escape(cloud_simkl_client(), cid, sizeof cid);
  cloud_url_escape(cloud_simkl_app()[0] ? cloud_simkl_app() : "nuvio", name_str, sizeof name_str);
  snprintf(url, sizeof url, "%s%s?client_id=%s&app-name=%s&app-version=1.0.1%s%s",
           SMK_API, path_str, cid, name_str, query ? "&" : "", query ? query : "");
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", simkl_auth_token());
  cab[0] = aut;
  cab[1] = "Accept: application/json";
  cab[2] = "User-Agent: BetterNuvio/1.0";
  cab[3] = NULL;
  if (method == 'P')      r = net_post_st(url, 20, cab, body_text ? body_text : "", st);
  else if (method == 'D') r = net_erase(url, 20, cab, st);
  else                    r = net_download_st(url, 25, cab, st);
  memset(aut, 0, sizeof aut);
  return r;
}

static char *take(const char *path_str, const char *query, int *st) {
  char *r = ask_for('G', path_str, query, NULL, st);
  if (r && (*st < 200 || *st >= 300)) {
    printf("[simkl] %s -> HTTP %d\n", path_str, *st);
    fflush(stdout);
    free(r);
    return NULL;
  }
  return r;
}

// Cheap signature of a body (FNV-1a). 0 = no body.
static unsigned long sign(const char *s) {
  unsigned long h = 1469598103UL;
  if (!s || !*s) return 0;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619UL;
  return h ? h : 1;
}

// ------------------------------------------------------------ estado

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// Playback records from the last read (composite key -> id), for the
// DELETE, and the "tt:S:E" ids that are "up next". Side tables for the same
// reason as trakt.c: sizeof(CatItem) is the header of the on-disk cache.
static struct { char key2[28]; long long id; } play[SMK_PLAY_MAX];
static int nPlay;
static char nextIds[SMK_PLAY_MAX][28];
static int nNext;
// Known Plan to Watch: what the last read brought and what the "+" here
// put in after it. It is only the "-" guard (see simkl.h).
static char ptw[SMK_PTW_MAX][24];
static int nPtw;

// CACHE BY /sync/activities. The doc is explicit: "For continuous sync, do NOT
// call /sync/all-items on a timer", and threatens to suspend the client_id. The rule
// here is the simplest one that complies: the activities body is kept by
// signature; equal to the last read's = nothing changed in any list, and the
// stored bodies are valid. Activities cost one small GET per cycle, which is
// what the doc calls "the cheapest call in the API". It doesn't use date_from: the
// lists read here (watching, plantowatch) are small, and incremental would
// require storing and merging state across startups.
static unsigned long assCw, assPtw;
static char *bodyPlay, *bodyAssist, *bodyPtwMovies, *bodyPtwSeries;

static void swap(char **dst, char *new_one) { free(*dst); *dst = new_one; }

void simkl_forget(void) {
  pthread_mutex_lock(&lock);
  nPlay = nNext = nPtw = 0;
  assCw = assPtw = 0;
  swap(&bodyPlay, NULL); swap(&bodyAssist, NULL);
  swap(&bodyPtwMovies, NULL); swap(&bodyPtwSeries, NULL);
  pthread_mutex_unlock(&lock);
}

static unsigned long activities(void) {
  int st = 0;
  char *r = take("/sync/activities", NULL, &st);
  unsigned long h = sign(r);
  free(r);
  return h;
}

int simkl_e_a_follow(const char *id) {
  int i, yes = 0;
  if (!id) return 0;
  pthread_mutex_lock(&lock);
  for (i = 0; i < nNext && !yes; i++) yes = !strcmp(nextIds[i], id);
  pthread_mutex_unlock(&lock);
  return yes;
}

static int sameSeries(const char *a, const char *b) {
  size_t la = strcspn(a, ":"), lb = strcspn(b, ":");
  return la == lb && !strncmp(a, b, la);
}

int simkl_resume(CatItem *out2, int max) {
  CatItem *next;
  long long ids[SMK_PLAY_MAX];
  unsigned long h;
  char *cPlay = NULL, *cAssist = NULL;
  int n, nP, i, k;
  if (!out2 || max <= 0) return 0;
  if (!simkl_active()) {
    pthread_mutex_lock(&lock); nPlay = nNext = 0; pthread_mutex_unlock(&lock);
    return 0;
  }
  if (max > SMK_PLAY_MAX) max = SMK_PLAY_MAX;

  h = activities();
  pthread_mutex_lock(&lock);
  if (h && h == assCw && bodyPlay && bodyAssist) {
    cPlay = strdup(bodyPlay);
    cAssist = strdup(bodyAssist);
  }
  pthread_mutex_unlock(&lock);
  if (!cPlay || !cAssist) {
    int st = 0;
    free(cPlay); free(cAssist);
    cPlay = take("/sync/playback", NULL, &st);
    cAssist = take("/sync/all-items/shows/watching", NULL, &st);
    pthread_mutex_lock(&lock);
    // Only stores the whole pair: half a response counting as "nothing changed" until the
    // next activity would be a depleted row for hours.
    if (h && cPlay && cAssist) {
      swap(&bodyPlay, strdup(cPlay));
      swap(&bodyAssist, strdup(cAssist));
      assCw = h;
    } else assCw = 0;
    pthread_mutex_unlock(&lock);
    printf("[simkl] resume: downloaded (%s)\n", h ? "new activity" : "no activities");
  } else {
    printf("[simkl] resume: same activities, bodies kept\n");
  }

  n = simkl_read_playback(cPlay, out2, ids, max);
  pthread_mutex_lock(&lock);
  nPlay = 0;
  for (i = 0; i < n; i++)
    if (ids[i] > 0 && nPlay < SMK_PLAY_MAX) {
      snprintf(play[nPlay].key2, sizeof play[nPlay].key2, "%s", out2[i].imdb);
      play[nPlay].id = ids[i];
      nPlay++;
    }
  nNext = 0;
  pthread_mutex_unlock(&lock);

  // "UP NEXT" competes for a place as on Trakt: a series already paused doesn't come in again;
  // with the list full, it takes the place of the oldest item if it is newer.
  // On the heap and only during assembly: 64 CatItem are ~1 MB, and this runs once
  // per discovery cycle.
  next = (CatItem *)malloc(sizeof(CatItem) * SMK_PLAY_MAX);
  nP = next ? simkl_read_watching(cAssist, next, SMK_PLAY_MAX) : 0;
  for (k = 0; k < nP; k++) {
    int already = 0, target;
    for (i = 0; i < n && !already; i++) already = sameSeries(out2[i].imdb, next[k].imdb);
    if (already) continue;
    if (n < max) target = n++;
    else {
      int vel = 0;
      for (i = 1; i < n; i++) if (out2[i].resumedMs < out2[vel].resumedMs) vel = i;
      if (out2[vel].resumedMs >= next[k].resumedMs) continue;
      target = vel;
    }
    out2[target] = next[k];
    pthread_mutex_lock(&lock);
    if (nNext < SMK_PLAY_MAX)
      snprintf(nextIds[nNext++], sizeof nextIds[0], "%s", next[k].imdb);
    pthread_mutex_unlock(&lock);
  }
  free(next);
  free(cPlay);
  free(cAssist);

  // Most recent first: it is the order in which the row cuts.
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = out2[a];
      for (b = a - 1; b >= 0 && out2[b].resumedMs < t.resumedMs; b--) out2[b + 1] = out2[b];
      out2[b + 1] = t;
    } }
  printf("[simkl] resume: %d paused + %d up-next candidate(s) -> %d\n",
         nPlay, nP, n);
  fflush(stdout);
  // The resume metadata is resolved by the profile's addon in
  // montarContinuar. Don't request Cinemeta nor show its provisional translation.
  return n;
}

int simkl_plantowatch(CatItem *out2, int max) {
  unsigned long h;
  char *cF = NULL, *cS = NULL;
  int n = 0, i;
  if (!out2 || max <= 0 || !simkl_active()) return 0;
  h = activities();
  pthread_mutex_lock(&lock);
  if (h && h == assPtw && bodyPtwMovies && bodyPtwSeries) {
    cF = strdup(bodyPtwMovies);
    cS = strdup(bodyPtwSeries);
  }
  pthread_mutex_unlock(&lock);
  if (!cF || !cS) {
    int st = 0;
    free(cF); free(cS);
    cF = take("/sync/all-items/movies/plantowatch", NULL, &st);
    cS = take("/sync/all-items/shows/plantowatch", NULL, &st);
    pthread_mutex_lock(&lock);
    if (h && cF && cS) {
      swap(&bodyPtwMovies, strdup(cF));
      swap(&bodyPtwSeries, strdup(cS));
      assPtw = h;
    } else assPtw = 0;
    pthread_mutex_unlock(&lock);
  }
  n = simkl_read_plantowatch(cF, 0, out2, max);
  n += simkl_read_plantowatch(cS, 1, out2 + n, max - n);
  // ONLY REPLACES THE TABLE WITH BOTH RESPONSES IN HAND. Without network, the old
  // table remains valid: emptying it would make the "-" refuse a title that is
  // really there.
  if (cF && cS) {
    pthread_mutex_lock(&lock);
    nPtw = 0;
    for (i = 0; i < n && nPtw < SMK_PTW_MAX; i++)
      snprintf(ptw[nPtw++], sizeof ptw[0], "%s", out2[i].imdb);
    pthread_mutex_unlock(&lock);
  }
  free(cF); free(cS);
  printf("[simkl] plantowatch: %d\n", n);
  fflush(stdout);
  return n;
}

int simkl_in_plantowatch(const char *imdb) {
  int i, yes = 0;
  size_t L;
  if (!imdb || !imdb[0]) return 0;
  L = strcspn(imdb, ":");
  pthread_mutex_lock(&lock);
  for (i = 0; i < nPtw && !yes; i++)
    yes = strlen(ptw[i]) == L && !strncmp(ptw[i], imdb, L);
  pthread_mutex_unlock(&lock);
  return yes;
}

// ------------------------------------------------------------ escritas

static volatile int listState;
static int listThreadLive;
static char targetId[24], targetKind[8];
static int targetAdd;

static void ptwMark(const char *id, int inside) {
  int i;
  pthread_mutex_lock(&lock);
  for (i = 0; i < nPtw; i++) if (!strcmp(ptw[i], id)) break;
  if (inside && i == nPtw && nPtw < SMK_PTW_MAX)
    snprintf(ptw[nPtw++], sizeof ptw[0], "%s", id);
  if (!inside && i < nPtw) { memmove(ptw[i], ptw[i + 1], sizeof ptw[0] * (size_t)(nPtw - i - 1)); nPtw--; }
  // The list changed by our hand: the next cycle has to re-read, even if the
  // activities arrive at the same body due to some server delay.
  assPtw = 0;
  pthread_mutex_unlock(&lock);
}

static void *threadList(void *u) {
  char body_text[200], id[24], kind[8];
  char *r;
  int add, st = 0, ok;
  (void)u;
  pthread_mutex_lock(&lock);
  snprintf(id, sizeof id, "%s", targetId);
  snprintf(kind, sizeof kind, "%s", targetKind);
  add = targetAdd;
  pthread_mutex_unlock(&lock);
  ok = simkl_body_list(body_text, sizeof body_text, id, kind, add);
  r = ok ? ask_for('P', simkl_route_list(add), NULL, body_text, &st) : NULL;
  // 2xx is the only proof. The add-to-list responds 201 with "not_found" when
  // it didn't find the id — that is also transport success, and the log counts it.
  ok = st >= 200 && st < 300;
  if (ok) ptwMark(id, add);
  { const char *nf = r ? strstr(r, "\"not_found\"") : NULL;
    printf("[simkl] plantowatch %s %s (%s) -> %s (HTTP %d)%s\n",
           add ? "add" : "del", id, kind, ok ? "confirmed" : "failed", st,
           nf && strstr(nf, id) ? " [not found on Simkl]" : ""); }
  fflush(stdout);
  free(r);
  listState = ok ? SMK_OP_CONFIRMED : SMK_OP_CRASH;
  pthread_mutex_lock(&lock); listThreadLive = 0; pthread_mutex_unlock(&lock);
  return NULL;
}

int simkl_list_kind(const char *imdb, const char *kind, int add) {
  pthread_t t;
  size_t k;
  if (!simkl_active() || !imdbValid(imdb)) { listState = SMK_OP_CRASH; return 0; }
  if (!add && !simkl_in_plantowatch(imdb)) {
    // See simkl.h: /sync/history/remove would delete the title's history.
    printf("[simkl] del %s: outside the known Plan to Watch; nothing sent\n", imdb);
    fflush(stdout);
    listState = SMK_OP_CRASH;
    return 0;
  }
  pthread_mutex_lock(&lock);
  if (listThreadLive) { pthread_mutex_unlock(&lock); return 0; }
  k = strcspn(imdb, ":");
  if (k >= sizeof targetId) k = sizeof targetId - 1;
  memcpy(targetId, imdb, k); targetId[k] = 0;
  snprintf(targetKind, sizeof targetKind, "%s",
           (kind && !strcmp(kind, "series")) || strchr(imdb, ':') ? "series" : "movie");
  targetAdd = add;
  listState = SMK_OP_PENDING;
  listThreadLive = 1;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&t, NULL, threadList, NULL) != 0) {
    pthread_mutex_lock(&lock); listThreadLive = 0; pthread_mutex_unlock(&lock);
    listState = SMK_OP_CRASH;
    return 0;
  }
  pthread_detach(t);
  return 1;
}

int simkl_list_state(void) { return listState; }

// History POST, SYNCHRONOUS (the caller is already on a thread: watched.c). 2xx
// alone proves nothing: the doc says to look at `not_found`, which comes back with the
// objects that the server didn't resolve. An `"ids"` inside it is a title that
// Simkl didn't find by imdb — it counts as a failure, and the log says so.
// `qtd` > 0: batch of episodes; 0: whole title (`serie` says which).
static int postHistory(const char *body_text, int watched, const char *id, int count, int series2) {
  char *r;
  int st = 0, ok;
  const char *nf;
  r = ask_for('P', simkl_route_history(watched), NULL, body_text, &st);
  ok = st >= 200 && st < 300;
  nf = r ? strstr(r, "\"not_found\"") : NULL;
  if (ok && nf && strstr(nf, "\"ids\"")) ok = 0;
  if (count > 0) printf("[simkl] history %s %d eps of %s", watched ? "add" : "del", count, id);
  else printf("[simkl] history %s %s %s", watched ? "add" : "del", series2 ? "series" : "movie", id);
  printf(" -> %s (HTTP %d)%s\n", ok ? "ok" : "failed", st,
         nf && strstr(nf, "\"ids\"") ? " [not found on Simkl]" : "");
  fflush(stdout);
  free(r);
  return ok;
}

int simkl_episodes_mark(const char *imdb, const WatchedPair *pairs, int count, int watched) {
  static char body_text[SMK_BATCH_MAX * 20 + 200];
  static pthread_mutex_t lockBody = PTHREAD_MUTEX_INITIALIZER;
  int ok;
  if (!simkl_active() || !imdb) return 0;
  pthread_mutex_lock(&lockBody);
  if (!simkl_body_history_eps(body_text, sizeof body_text, imdb, pairs, count)) {
    pthread_mutex_unlock(&lockBody);
    return 0;
  }
  ok = postHistory(body_text, watched, imdb, count > SMK_BATCH_MAX ? SMK_BATCH_MAX : count, 1);
  pthread_mutex_unlock(&lockBody);
  return ok;
}

int simkl_title_mark(const char *imdb, const char *kind, const int *seasons,
                        int nt, int watched) {
  char body_text[1200];
  if (!simkl_active() || !imdb) return 0;
  if (!simkl_body_history_title(body_text, sizeof body_text, imdb, kind, seasons, nt, watched)) {
    printf("[simkl] history %s %s: no safe body (series without seasons?); nothing sent\n",
           watched ? "add" : "del", imdb);
    fflush(stdout);
    return 0;
  }
  return postHistory(body_text, watched, imdb, 0, kind && !strcmp(kind, "series"));
}

static void *threadErase(void *u) {
  long long id = *(long long *)u;
  char path_str[64], *r;
  int st = 0, ok;
  free(u);
  snprintf(path_str, sizeof path_str, "/sync/playback/%lld", id);
  r = ask_for('D', path_str, NULL, NULL, &st);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[simkl] playback remove id %lld -> %s (HTTP %d)\n", id, ok ? "ok" : "failed", st);
  fflush(stdout);
  // ONLY FORGETS THE ID IF THE SERVER ACCEPTED, as in trakt_playback_remove: on a
  // 5xx the second attempt still finds the id.
  if (ok) {
    int i;
    pthread_mutex_lock(&lock);
    for (i = 0; i < nPlay; i++) if (play[i].id == id) { play[i].key2[0] = 0; break; }
    assCw = 0;
    pthread_mutex_unlock(&lock);
  }
  return NULL;
}

int simkl_playback_remove(const char *imdb) {
  long long *id;
  pthread_t t;
  int i;
  if (!simkl_active() || !imdb || !imdb[0]) return 0;
  id = (long long *)malloc(sizeof *id);
  if (!id) return 0;
  *id = 0;
  pthread_mutex_lock(&lock);
  for (i = 0; i < nPlay; i++) if (!strcmp(play[i].key2, imdb)) { *id = play[i].id; break; }
  pthread_mutex_unlock(&lock);
  if (!*id) { free(id); return 0; }   // didn't come from Simkl: nothing to delete there
  if (pthread_create(&t, NULL, threadErase, id) != 0) { free(id); return 0; }
  pthread_detach(t);
  return 1;
}
