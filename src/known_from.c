#define _GNU_SOURCE 1          // strcasestr
#include "known_from.h"
#include "discovery.h"
#include "js.h"
#include "lang.h"
#include "net.h"
#include "person.h"
#include "settings.h"
#include "watched_ep.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#ifdef __linux__
#include <sys/resource.h>
#endif

#define TMDB "https://api.themoviedb.org/3"
#define PEOPLE   64
#define WORKERS   3
#define CREDITS 600
#define PICKS     6      // titles kept for each person: the one on screen may be among them
#define CHECKS    4      // shows watched in part that TMDB is asked about, for each person
#define PLACES   64
#define DRAWN_MS    1500  // not drawn for this long: nobody waits for the answer
#define SETTLE_MS   1500  // the history comes in bursts
#define AGAIN_MS   60000  // after a failed request

// What is needed of a credit to weigh it again when the history changes.
typedef struct {
  long tmdb;
  int votes, episodes, order, nPlace;                 // nPlace -1: TMDB has not been asked
  char tv, voice, small;
  char id[26], title[120], role[80];
  KnownPlace *place;
} Part;
typedef struct { long tmdb; char tv, voice; char title[120], role[80]; } Pick;
enum { FREE, WANTED, BUSY, READY, FAILED };
typedef struct {
  long id;
  int state, read;                   // `read`: `part` holds their credits
  unsigned order, rev;
  long long drawn, when;
  Part *part; int nPart;             // of the worker alone while BUSY
  Pick pick[PICKS]; int nPick;
} Person;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Person people[PEOPLE];
static unsigned orders;
static int nWorkers;
static WatchedShow *shows; static int nShows;
static unsigned showsRev; static long long showsAt;

static long long nowMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static unsigned revision(void) { return cat_history_revision() + watched_ep_revision(); }

// --- what has been watched ---------------------------------------------------

void known_refresh(void) {
  unsigned rev = watched_ep_revision();
  WatchedShow *v, *old;
  int n = 0;
  pthread_mutex_lock(&lock);
  if (rev == showsRev) { pthread_mutex_unlock(&lock); return; }
  pthread_mutex_unlock(&lock);
  v = watched_ep_shows(&n);
  pthread_mutex_lock(&lock);
  old = shows; shows = v; nShows = n; showsRev = rev; showsAt = nowMs();
  pthread_mutex_unlock(&lock);
  free(old);
}

// 2 = the whole title, 1 = some episodes. With the lock held.
static int seen(int tv, long tmdb, int *episodes) {
  char key[32];
  int a = 0, b = nShows;
  if (episodes) *episodes = 0;
  if (tmdb <= 0) return 0;
  snprintf(key, sizeof key, "tmdb:%ld", tmdb);
  if (cat_history_state_id(key, tv ? "series" : "movie") == 1) return 2;
  if (!tv) return 0;
  while (a < b) { int m = (a + b) / 2; if (shows[m].tmdb < tmdb) a = m + 1; else b = m; }
  if (a >= nShows || shows[a].tmdb != tmdb) return 0;
  if (episodes) *episodes = shows[a].episodes;
  return 1;
}

// --- one person --------------------------------------------------------------

static void dropParts(Person *p) {
  for (int i = 0; i < p->nPart; i++) free(p->part[i].place);
  free(p->part);
  p->part = NULL; p->nPart = 0; p->read = 0;
}

static Part *readParts(const char *json, int *n) {
  PersonCredit *c = malloc(CREDITS * sizeof *c);
  Part *v = NULL;
  int k = c ? person_credits_read(json, c, CREDITS) : 0;
  *n = 0;
  if (k && (v = calloc((size_t)k, sizeof *v)))
    for (int i = 0; i < k; i++) {
      Part *p = &v[*n];
      if (c[i].tmdb <= 0 || strcasestr(c[i].p, "archive")) continue;
      p->tmdb = c[i].tmdb; p->votes = c[i].votes; p->episodes = c[i].episodes; p->order = c[i].order;
      p->tv = !strcmp(c[i].kind, "tv");
      p->voice = strcasestr(c[i].p, "voice)") != NULL;
      p->small = strcasestr(c[i].p, "uncredited") != NULL;
      p->nPlace = -1;
      snprintf(p->id, sizeof p->id, "%s", c[i].id);
      snprintf(p->title, sizeof p->title, "%s", c[i].t);
      snprintf(p->role, sizeof p->role, "%s", c[i].p);
      (*n)++;
    }
  free(c);
  return v;
}

int known_places_read(const char *json, KnownPlace *out, int max) {
  int n = 0;
  for (int whole = 0; whole < 2 && !n; whole++)
    for (const char *e = js_array(json, NULL, whole ? "seasons" : "episodes"), *end; e && n < max; e = js_next(end)) {
      int s, ep;
      if (!(end = js_end(e))) break;
      s = (int)js_num(e, end, "season_number", -1); ep = whole ? 0 : (int)js_num(e, end, "episode_number", -1);
      if (s >= 0 && ep >= 0 && s < 10000 && ep < 10000 && (whole || ep > 0)) out[n++] = (KnownPlace){ (short)s, (short)ep };
    }
  return n;
}
static void readPlaces(const char *json, Part *p) {
  KnownPlace at[PLACES];
  int n = known_places_read(json, at, PLACES);
  free(p->place);
  p->place = n ? malloc((size_t)n * sizeof *at) : NULL;
  p->nPlace = p->place ? n : 0;
  if (p->place) memcpy(p->place, at, (size_t)n * sizeof *at);
}

// A show watched in part: was one of the watched episodes theirs?
static int metThere(Part *p, int *asks) {
  char key[32];
  if (p->nPlace < 0) {
    char url[240], *body;
    const char *k = desc_key_tmdb_fallback();
    if (!k || !k[0] || !p->id[0] || strspn(p->id, "0123456789abcdefABCDEF") != strlen(p->id) || *asks <= 0) return 0;
    --*asks;
    snprintf(url, sizeof url, "%s/credit/%s?api_key=%s", TMDB, p->id, k);
    if (!(body = net_download(url, 12))) return 0;
    readPlaces(body, p);
    free(body);
  }
  snprintf(key, sizeof key, "tmdb:%ld", p->tmdb);
  for (int i = 0; i < p->nPlace; i++) {
    int from = p->place[i].episode2 ? p->place[i].episode2 : 1, to = p->place[i].episode2 ? from : 60;
    for (int e = from; e <= to; e++) if (watched_ep_state(key, p->place[i].season, e) == 1) return 1;
  }
  return 0;
}

// How well one remembers somebody from this, 0..5.
static int weight(const Part *p, int watched) {
  if (p->small) return 0;
  if (p->tv) {
    int n = p->episodes > 0 ? p->episodes : 1;
    if (watched > 0 && watched < n) n = watched;
    return n >= 40 ? 5 : n >= 15 ? 4 : n >= 5 ? 3 : n >= 2 ? 2 : 1;
  }
  return p->order < 0 ? 2 : p->order < 4 ? 4 : p->order < 10 ? 3 : p->order < 20 ? 2 : 1;
}
typedef struct { int at, how, points, votes; } Rank;
static int byRank(const void *a, const void *b) {
  const Rank *x = a, *y = b;
  if (x->points != y->points) return y->points - x->points;
  if (x->votes != y->votes) return y->votes > x->votes ? 1 : -1;
  return x->at - y->at;
}
static int choose(Part *v, int n, Pick out[PICKS]) {
  Rank *r = malloc((size_t)(n ? n : 1) * sizeof *r);
  int m = 0, k = 0, asks = CHECKS;
  if (!r) return 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < n; i++) {
    int episodes, how = seen(v[i].tv, v[i].tmdb, &episodes);
    // A voice is not a face: those come last, whatever they are.
    if (how) r[m++] = (Rank){ i, how, weight(&v[i], episodes) + (v[i].voice ? 0 : 10), v[i].votes };
  }
  pthread_mutex_unlock(&lock);
  qsort(r, (size_t)m, sizeof *r, byRank);
  for (int i = 0; i < m && k < PICKS; i++) {
    Part *p = &v[r[i].at];
    int twice = 0;
    for (int j = 0; j < k && !twice; j++) twice = out[j].tmdb == p->tmdb && out[j].tv == p->tv;
    if (twice || (r[i].how == 1 && !metThere(p, &asks))) continue;
    out[k].tmdb = p->tmdb; out[k].tv = p->tv; out[k].voice = p->voice;
    snprintf(out[k].title, sizeof out[k].title, "%s", p->title);
    snprintf(out[k].role, sizeof out[k].role, "%s", p->role);
    k++;
  }
  free(r);
  return k;
}

// --- the workers -------------------------------------------------------------

// The one asked for first, of those still on screen. With the lock held.
static Person *nextPerson(long long t) {
  Person *best = NULL;
  for (int i = 0; i < PEOPLE; i++) {
    Person *p = &people[i];
    if (p->state != WANTED) continue;
    if (t - p->drawn > DRAWN_MS) { p->state = p->read ? READY : FREE; if (!p->read) p->id = 0; continue; }
    if (!best || p->order < best->order) best = p;
  }
  return best;
}
static void *work(void *arg) {
  (void)arg;
#ifdef __linux__
  setpriority(PRIO_PROCESS, 0, 10);          // of this thread alone on Linux: the screen first
#endif
  for (;;) {
    Pick pick[PICKS];
    Person *p;
    unsigned rev;
    int n = 0, ok;
    known_refresh();
    pthread_mutex_lock(&lock);
    if (!(p = nextPerson(nowMs()))) { nWorkers--; pthread_mutex_unlock(&lock); return NULL; }
    p->state = BUSY; rev = revision();
    pthread_mutex_unlock(&lock);
    if (!p->read) {
      const char *k = desc_key_tmdb_fallback();
      char url[400], *body = NULL;
      if (k && k[0]) {
        snprintf(url, sizeof url, "%s/person/%ld/combined_credits?api_key=%s&language=%s", TMDB, p->id, k, desc_tmdb_lang());
        body = net_download(url, 20);
      }
      if (body && js_array(body, NULL, "cast")) p->part = readParts(body, &p->nPart);
      p->read = body != NULL;
      free(body);
    }
    ok = p->read;
    if (ok) n = choose(p->part, p->nPart, pick);
    printf("[known] person %ld: %d credits, %d watched%s%s\n", p->id, p->nPart, n, n ? ", first " : ok ? "" : " (no answer)", n ? pick[0].title : "");
    fflush(stdout);
    pthread_mutex_lock(&lock);
    if (ok) { memcpy(p->pick, pick, (size_t)n * sizeof *pick); p->nPick = n; p->rev = rev; }
    p->state = ok ? READY : FAILED; p->when = nowMs();
    pthread_mutex_unlock(&lock);
  }
}
static void startWorker(void) {
  pthread_t t;
  if (!pthread_create(&t, NULL, work, NULL)) { pthread_detach(t); return; }
  pthread_mutex_lock(&lock); nWorkers--; pthread_mutex_unlock(&lock);
}

// --- asking ------------------------------------------------------------------

// With the lock held. NULL when every place is being worked on.
static Person *placeOf(long id) {
  Person *old = NULL;
  for (int i = 0; i < PEOPLE; i++) if (people[i].id == id) return &people[i];
  for (int i = 0; i < PEOPLE; i++)
    if (people[i].state != BUSY && (!old || people[i].drawn < old->drawn)) old = &people[i];
  if (!old) return NULL;
  dropParts(old);
  memset(old, 0, sizeof *old);
  old->id = id; old->state = WANTED; old->order = ++orders;
  return old;
}
static int sameTitle(const Pick *p, const CatItem *now) {
  if (!now || p->tv != (strcmp(now->kind, "series") == 0)) return 0;
  return (now->tmdb > 0 && now->tmdb == p->tmdb) || !strcasecmp(now->title_text, p->title);
}
static int sameRole(const char *a, const char *b) {
  return a && strlen(a) > 2 && strlen(b) > 2 && (strcasestr(a, b) || strcasestr(b, a));
}

int known_from(long person, const CatItem *now, const char *role, KnownFrom *out) {
  const Pick *best = NULL;
  unsigned rev = revision();
  long long t = nowMs();
  int start = 0;
  Person *p;
  out->title[0] = 0; out->voice = 0;
  // `rev` 0: nothing watched is known, so there is nothing to ask for.
  if (person <= 0 || !rev || !settings_known_from()) return 0;
  pthread_mutex_lock(&lock);
  if ((p = placeOf(person))) {
    p->drawn = t;
    if ((p->state == FAILED && t - p->when > AGAIN_MS) || (p->state == READY && p->rev != rev && t - p->when > SETTLE_MS)) {
      p->state = WANTED; p->order = ++orders;
    }
    if (p->state == WANTED && nWorkers < WORKERS) { nWorkers++; start = 1; }
    for (int i = 0; i < p->nPick; i++) {
      if (sameTitle(&p->pick[i], now)) continue;
      if (!sameRole(role, p->pick[i].role)) { best = &p->pick[i]; break; }
      if (!best) best = &p->pick[i];
    }
    if (best) { snprintf(out->title, sizeof out->title, "%s", best->title); out->voice = best->voice; }
  }
  pthread_mutex_unlock(&lock);
  if (start) startWorker();
  return out->title[0] != 0;
}
const char *known_from_text(long person, const CatItem *now, const char *role) {
  static char line[200];
  KnownFrom k;
  if (!known_from(person, now, role, &k)) return "";
  snprintf(line, sizeof line, k.voice ? i18n("Heard in %s") : i18n("Seen in %s"), k.title);
  return line;
}

int known_seen(const char *kind, long tmdb, int *episodes) {
  int how, start = 0;
  pthread_mutex_lock(&lock);
  if (watched_ep_revision() != showsRev && !nWorkers && nowMs() - showsAt > SETTLE_MS) { nWorkers++; start = 1; }
  how = seen(kind && !strcmp(kind, "tv"), tmdb, episodes);
  pthread_mutex_unlock(&lock);
  if (start) startWorker();
  return how;
}
const char *known_seen_text(const char *kind, long tmdb) {
  static char line[64];
  int n, how = known_seen(kind, tmdb, &n);
  if (!how) return "";
  if (how == 2) return i18n("Watched");
  snprintf(line, sizeof line, n == 1 ? i18n("%d episode watched") : i18n("%d episodes watched"), n);
  return line;
}
