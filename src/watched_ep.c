#include "watched_ep.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// CAP. A person who follows 100 series with 50 episodes each has 5000
// entries; at 24 bytes that is 120 KB, which fits comfortably even in the FIXED 256 MiB
// heap of the Tizen target (tools/tizen.sh). The cap exists so that an
// absurd response does not become unbounded consumption, and not because 8000 is a special
// number. Once exceeded, the map STOPS GROWING and says so in the log — what has
// already gone in remains valid, because half a map is better than none.
//
// 2026-12-09: 8000 -> 60000. The map is now filled from Trakt's WHOLE watched
// history (trakt_watched.c, /sync/watched/shows), not only from the shows that
// were in Continue watching; someone with years of history (Modern Family,
// South Park, long anime) passes 8000 easily. 120000 x 24 B is ~2.8 MB
// (each Trakt episode goes in twice since 1.5.101: under the IMDb id and the
// TMDB one, because TMDB-based rows key their cards by "tmdb:<id>").
#define VE_MAX 120000
// Cap on a gesture batch (see watched_ep_batch): Simkl's SMK_BATCH_MAX.
#define VE_BATCH 256

typedef struct { char id[16]; short temp, ep; unsigned char watched; } Brand;
static Brand *map;
static int n, cap, warnedCeiling;
static unsigned revision;   // goes up when what is watched changes
static void changed(void) { __atomic_add_fetch(&revision, 1u, __ATOMIC_RELEASE); }
unsigned watched_ep_revision(void) { return __atomic_load_n(&revision, __ATOMIC_ACQUIRE); }

// HASH INDEX over (id, season, episode). find() was a linear sweep, fine at a
// few hundred entries and quadratic once the whole Trakt history is loaded
// (tens of thousands of inserts, each sweeping the map). Open addressing,
// power-of-two size, at most half full; entries are never removed one by one
// (watched_ep_forget drops everything), so no tombstones are needed.
static int *idx_;      // -1 empty, else position in mapa
static unsigned nIndex; // slots

// ONE LOCK FOR THE MAP. The Continue watching worker reads it (watch_service.c
// cw_enrich) while the UI thread writes; with the realloc and the rehash a read
// in the middle could walk freed memory. Recursive because the batch functions
// call the single-entry ones.
static pthread_mutex_t lock;
static pthread_once_t lockOne = PTHREAD_ONCE_INIT;
static void lockStart(void) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&lock, &a);
  pthread_mutexattr_destroy(&a);
}
static void lock_it(void) { pthread_once(&lockOne, lockStart); pthread_mutex_lock(&lock); }
static void release(void) { pthread_mutex_unlock(&lock); }

static unsigned hashOf(const char *id, int t, int e) {
  unsigned h = 2166136261u;
  for (; *id; id++) { h ^= (unsigned char)*id; h *= 16777619u; }
  h ^= (unsigned)t * 2654435761u;
  h ^= (unsigned)e * 40503u;
  h *= 16777619u;
  return h;
}
static void index_(int pos) {
  unsigned m = nIndex - 1, h = hashOf(map[pos].id, map[pos].temp, map[pos].ep) & m;
  while (idx_[h] >= 0) h = (h + 1) & m;
  idx_[h] = pos;
}
// Keeps the index at least twice the entries. 0 when out of memory (the
// caller then refuses the insert rather than lose an entry from the index).
static int indexGrow(int wants) {
  unsigned new_one = nIndex ? nIndex : 512;
  while (new_one < (unsigned)wants * 2u) new_one *= 2u;
  if (new_one == nIndex && idx_) return 1;
  int *ix = (int *)malloc(sizeof *ix * new_one);
  if (!ix) return 0;
  for (unsigned i = 0; i < new_one; i++) ix[i] = -1;
  free(idx_); idx_ = ix; nIndex = new_one;
  for (int i = 0; i < n; i++) index_(i);
  return 1;
}

// Only the title id. "tt123:2:8" and "tt123" must match: the first is the format
// that CatItem.imdb carries in a "Continuar assistindo" item, and whoever calls
// from here does not always know which of the two they have in hand.
static void base(const char *origin, char *dst, size_t size) {
  size_t k = 0;
  int twoPoints = 0;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!origin) return;
  // "tt123:2:8" -> "tt123". A TMDB id carries its own ':' ("tmdb:1396:2:8"
  // -> "tmdb:1396"): cutting at the first one made every TMDB show the same
  // key, "tmdb". Other prefixes keep their first segment the same way.
  int limit = strncmp(origin, "tt", 2) ? 2 : 1;
  while (origin[k] && k + 1 < size) {
    if (origin[k] == ':' && ++twoPoints >= limit) break;
    dst[k] = origin[k]; k++;
  }
  dst[k] = 0;
}

static int find(const char *id, int t, int e) {
  if (!idx_ || !n) return -1;
  unsigned m = nIndex - 1, h = hashOf(id, t, e) & m;
  for (int k; (k = idx_[h]) >= 0; h = (h + 1) & m)
    if (map[k].temp == t && map[k].ep == e && !strcmp(map[k].id, id)) return k;
  return -1;
}

void watched_ep_set(const char *imdb, int season, int episode2, int watched) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0] || season < 0 || episode2 < 1) return;
  lock_it();
  i = find(id, season, episode2);
  if (i >= 0) {
    if (map[i].watched != (watched ? 1 : 0)) { map[i].watched = watched ? 1 : 0; changed(); }
    release();
    return;
  }
  if (n >= VE_MAX) {
    if (!warnedCeiling) {
      warnedCeiling = 1;
      printf("[watched_ep] cap of %d episodes; the map stops growing\n", VE_MAX);
      fflush(stdout);
    }
    release();
    return;
  }
  if (n == cap) {
    int new_one = cap ? cap * 2 : 256;
    Brand *m;
    if (new_one > VE_MAX) new_one = VE_MAX;
    m = (Brand *)realloc(map, (size_t)new_one * sizeof *m);
    if (!m) { release(); return; }
    map = m; cap = new_one;
  }
  if (!indexGrow(n + 1)) { release(); return; }
  memset(&map[n], 0, sizeof map[n]);
  snprintf(map[n].id, sizeof map[n].id, "%s", id);
  map[n].temp = (short)season;
  map[n].ep = (short)episode2;
  map[n].watched = watched ? 1 : 0;
  index_(n);
  n++;
  if (watched) changed();
  release();
}

static int watched_ep_state_u(const char *imdb, int season, int episode2) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  i = find(id, season, episode2);
  return i < 0 ? -1 : (int)map[i].watched;
}

static int watched_ep_count_u(const char *imdb) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (map[i].watched && !strcmp(map[i].id, id)) k++;
  return k;
}

static int watched_ep_known_u(const char *imdb) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (!strcmp(map[i].id, id)) return 1;
  return 0;
}

static int watched_ep_mark_batch_u(const char *imdb, const WatchedPair *pairs, int count, int watched) {
  int i, changed = 0;
  if (!pairs) return 0;
  for (i = 0; i < count; i++) {
    if (watched_ep_state_u(imdb, pairs[i].season, pairs[i].episode2) == (watched ? 1 : 0))
      continue;
    watched_ep_set(imdb, pairs[i].season, pairs[i].episode2, watched);
    changed++;
  }
  return changed;
}

// EPISODE ORDER IS (season, number), in that order — not the number alone.
// Season 0 of specials comes BEFORE 1, which is where Trakt also places it;
// marking "up to here" on episode 3 of season 2 must not drag in
// season 3 just because its number is smaller.
static int beforeOrSame(int t, int e, int tTarget, int eTarget) {
  if (t != tTarget) return t < tTarget;
  return e <= eTarget;
}

static int watched_ep_until_here_u(const char *imdb, int season, int episode2,
                     WatchedPair *out2, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  // `saida` NULL IS COUNT MODE, and `max` is ignored in it. The screen needs the
  // NUMBER before deciding whether it makes sense to offer the action ("Ate aqui (7 episodios)"), and
  // without this it would have to allocate a vector just to find out the size — or,
  // worse, pass max=0 and always receive 0, which was the first mistake here.
  for (i = 0; i < n; i++) {
    if (strcmp(map[i].id, id)) continue;
    if (!beforeOrSame(map[i].temp, map[i].ep, season, episode2)) continue;
    if (out2) {
      if (k >= max) break;
      out2[k].season = map[i].temp;
      out2[k].episode2 = map[i].ep;
    }
    k++;
  }
  return k;
}

static int watched_ep_season_u(const char *imdb, int season, WatchedPair *out2, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) {                 // null output = count, see above
    if (map[i].temp != season || strcmp(map[i].id, id)) continue;
    if (out2) {
      if (k >= max) break;
      out2[k].season = map[i].temp;
      out2[k].episode2 = map[i].ep;
    }
    k++;
  }
  return k;
}

static int watched_ep_batch_u(const char *imdb, int untilHere, int season, int episode2,
                 const WatchedPair *cat, int nCat, int agT, int agE,
                 WatchedPair *out2, int max) {
  static WatchedPair buf[VE_BATCH];
  int k, i, j;
  k = untilHere ? watched_ep_until_here_u(imdb, season, episode2, buf, VE_BATCH)
              : watched_ep_season_u(imdb, season, buf, VE_BATCH);
  for (i = 0; cat && i < nCat && k < VE_BATCH; i++) {
    int t = cat[i].season, e = cat[i].episode2, inside;
    if (e < 1) continue;
    // Has not aired: from (agT, agE) on, the next episode in the schedule.
    if (agT > 0 && agE > 0 && (t != agT ? t > agT : e >= agE)) continue;
    inside = untilHere ? t > 0 && beforeOrSame(t, e, season, episode2)
                     : t == season;
    if (!inside) continue;
    for (j = 0; j < k; j++) if (buf[j].season == t && buf[j].episode2 == e) break;
    if (j < k) continue;
    buf[k].season = (short)t;
    buf[k].episode2 = (short)e;
    k++;
  }
  if (out2) {
    if (k > max) k = max;
    memcpy(out2, buf, sizeof(WatchedPair) * (size_t)(k > 0 ? k : 0));
  }
  return k;
}

void watched_ep_unmark_show(const char *imdb) {
  char id[16];
  base(imdb, id, sizeof id);
  if (!id[0]) return;
  lock_it();
  for (int i = 0; i < n; i++) if (!strcmp(map[i].id, id)) map[i].watched = 0;
  changed();
  release();
}

int watched_ep_n(void) { return n; }

void watched_ep_forget(void) {
  lock_it();
  free(map); map = NULL; n = 0; cap = 0; warnedCeiling = 0;
  free(idx_); idx_ = NULL; nIndex = 0;
  changed();
  release();
}

static int byNumber(const void *a, const void *b) {
  long x = ((const WatchedShow *)a)->tmdb, y = ((const WatchedShow *)b)->tmdb;
  return x < y ? -1 : x > y;
}
WatchedShow *watched_ep_shows(int *count) {
  WatchedShow *v = NULL;
  int k = 0, room = 0, m = 0;
  lock_it();
  for (int i = 0; i < n; i++) {
    long id;
    if (!map[i].watched || strncmp(map[i].id, "tmdb:", 5) || (id = atol(map[i].id + 5)) <= 0) continue;
    if (k && v[k - 1].tmdb == id) { v[k - 1].episodes++; continue; }   // they mostly stand together
    if (k == room) {
      WatchedShow *more = realloc(v, (size_t)(room = room ? room * 2 : 64) * sizeof *v);
      if (!more) break;
      v = more;
    }
    v[k++] = (WatchedShow){ id, 1 };
  }
  release();
  if (k) qsort(v, (size_t)k, sizeof *v, byNumber);
  for (int i = 0; i < k; i++) {
    if (m && v[m - 1].tmdb == v[i].tmdb) v[m - 1].episodes += v[i].episodes;
    else v[m++] = v[i];
  }
  *count = m;
  return v;
}

// The public entry points: the same functions under the map's lock.
int watched_ep_state(const char *imdb, int t, int e) {
  lock_it(); int r = watched_ep_state_u(imdb, t, e); release(); return r;
}
int watched_ep_count(const char *imdb) {
  lock_it(); int r = watched_ep_count_u(imdb); release(); return r;
}
int watched_ep_known(const char *imdb) {
  lock_it(); int r = watched_ep_known_u(imdb); release(); return r;
}
int watched_ep_mark_batch(const char *imdb, const WatchedPair *pairs, int count, int watched) {
  lock_it(); int r = watched_ep_mark_batch_u(imdb, pairs, count, watched); release(); return r;
}
int watched_ep_until_here(const char *imdb, int t, int e, WatchedPair *out2, int max) {
  lock_it(); int r = watched_ep_until_here_u(imdb, t, e, out2, max); release(); return r;
}
int watched_ep_season(const char *imdb, int t, WatchedPair *out2, int max) {
  lock_it(); int r = watched_ep_season_u(imdb, t, out2, max); release(); return r;
}
int watched_ep_batch(const char *imdb, int untilHere, int t, int e,
                 const WatchedPair *cat, int nCat, int agT, int agE,
                 WatchedPair *out2, int max) {
  lock_it(); int r = watched_ep_batch_u(imdb, untilHere, t, e, cat, nCat, agT, agE, out2, max); release(); return r;
}

// ------------------------------------------------------------------- Trakt

// /shows/<id>/progress/watched:
//   { aired, completed, seasons: [ { number, aired, completed,
//       episodes: [ { number, completed, last_watched_at } ] } ] }
//
// HERE `completed` IS EXPLICIT, and that is why this reader writes 0 TOO. That is the
// difference from a map built from "what was watched": there the absence of an
// episode proves nothing, here the response enumerates the whole series and says yes or
// no for each row. After this read, watched_ep_state only returns -1 for a
// series that was never queried — and the screen can trust the 0.
int watched_ep_read_progress(const char *imdb, const char *json) {
  const char *temps;
  const char *end_pos;
  int total = 0;
  if (!imdb || !imdb[0] || !json) return -1;
  end_pos = json + strlen(json);
  temps = js_array(json, end_pos, "seasons");
  if (!temps) { printf("[watched_ep] %s: reply without \"seasons\"\n", imdb); fflush(stdout); return -1; }
  for (; temps && *temps == '{'; temps = js_next(js_end(temps))) {
    const char *ft = js_end(temps), *eps;
    int nt = (int)js_num(temps, ft, "number", -1.0);
    if (!ft || nt < 0) break;
    eps = js_array(temps, ft, "episodes");
    for (; eps && *eps == '{'; eps = js_next(js_end(eps))) {
      const char *fe = js_end(eps);
      int ne, made_it;
      if (!fe) break;
      ne = (int)js_num(eps, fe, "number", -1.0);
      // js_bool does not exist in this layer; `completed` is a raw true/false.
      { const char *c = strstr(eps, "\"completed\"");
        made_it = (c && c < fe && strstr(c, "true") && strstr(c, "true") < fe &&
                 (size_t)(strstr(c, "true") - c) < 16) ? 1 : 0; }
      if (ne >= 1) { watched_ep_set(imdb, nt, ne, made_it); total++; }
      if (fe >= ft) break;
    }
    if (ft >= end_pos) break;
  }
  printf("[watched_ep] %s: %d episodes in the map (%d watched)\n",
         imdb, total, watched_ep_count(imdb));
  fflush(stdout);
  return total;
}
