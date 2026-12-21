#include "source_cache.h"
#include "addons.h"
#include "player.h"
#include "plugins.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// The clock is a macro so the test can advance time without sleeping. In the app
// it is SDL_GetTicks, the same clock as stream_age_ms.
#ifndef FC_NOW
#define FC_NOW() SDL_GetTicks()
#endif

// The type the prefetch requests. It is what playChannel (app.c) requests for a guide
// channel — and the cache key is id+type, so the two must coincide for the
// hit to happen. addons_query tries "channel" on its own when "tv" does not
// answer, like the real search.
#define FC_KIND "tv"

static int ehVod(const char *kind) {
  return kind && (!strcmp(kind, "movie") || !strcmp(kind, "series"));
}

typedef struct {
  char    id[64];
  char    kind[16];
  Stream *list;          // malloc de n * sizeof(Stream); NULL = vaga
  int     n;
  Uint32  when;         // FC_NOW() from when the list arrived
} Entry;

// EVERYTHING BELOW IS SHARED between the UI thread (engatilhar/pegar/avancar), the
// main search thread (guardar) and the prefetch thread. A single lock, in the
// pattern of addTrava/subLock in addons.c: the sections are short and none does
// network with the lock held.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Entry cache[SOURCE_CACHE_MAX];

// The guide's requests: at most two (one neighbor on each side). Replaced
// whole on every engatilhar — the focus changed, the previous neighbors
// no longer matter.
static char   pend[2][64];
// The base of the addon that published each neighbor, so the prefetch asks ONLY
// it (same rule as targetBase in addons.c; without it each prefetch went to all
// the source addons). Empty = all.
static char   pendBase[2][600];
static char   emProgressBase[600];
static Uint32 requestEm;

// The prefetch in progress. `emProgress` is the id on the network; `cancelar` is read by the
// network thread between one addon and the next; `criado` says whether there is a pthread_t to join
// (the threadSubCreated pattern), because a finished thread that nobody joins leaks.
static pthread_t thread;
static int    live, created;
static char   emProgress[64];
static char   emProgressKind[16] = FC_KIND;
// The Home spotlight's resume target (source_cache_trigger_vod): one slot,
// served after the guide's neighbours.
static char   pendVod[64], pendVodKind[16];
static int    cancel;

static int expired(const Entry *e, Uint32 now) {
  return (Uint32)(now - e->when) >
         (ehVod(e->kind) ? SOURCE_CACHE_VALIDITY_VOD_MS : SOURCE_CACHE_VALIDITY_MS);
}

// With the lock held.
static void release(Entry *e) {
  free(e->list);
  memset(e, 0, sizeof *e);
}

// With the lock held. Index of the valid entry for this id+type, or -1. Expired
// ones found along the way are released right away — memory that no longer serves
// is not left occupied waiting for someone to request exactly that channel.
static int find(const char *id, const char *kind, Uint32 now) {
  int i, r = -1;
  for (i = 0; i < SOURCE_CACHE_MAX; i++) {
    if (!cache[i].list) continue;
    if (expired(&cache[i], now)) { release(&cache[i]); continue; }
    if (!strcmp(cache[i].id, id) && !strcmp(cache[i].kind, kind)) r = i;
  }
  return r;
}

static int ehChannel(const char *kind) {
  return kind && (!strcmp(kind, "tv") || !strcmp(kind, "channel"));
}

// With the lock held. Copies the list into the right entry: the one with the same id (the
// new list replaces the old one), otherwise a free slot, otherwise the OLDEST — which is
// the closest to expiring and the one the next zap least likely wants.
static void storeNoLock(const char *id, const char *kind, const Stream *list, int n,
                            Uint32 now) {
  int i, target = -1;
  Stream *copy;
  target = find(id, kind, now);
  if (target < 0)
    for (i = 0; i < SOURCE_CACHE_MAX; i++) if (!cache[i].list) { target = i; break; }
  if (target < 0) {
    target = 0;
    for (i = 1; i < SOURCE_CACHE_MAX; i++)
      if ((Sint32)(cache[i].when - cache[target].when) < 0) target = i;
  }
  copy = malloc(sizeof(Stream) * (size_t)n);
  if (!copy) { printf("[source_cache] no memory for %d sources of %s\n", n, id); return; }
  memcpy(copy, list, sizeof(Stream) * (size_t)n);
  release(&cache[target]);
  snprintf(cache[target].id, sizeof cache[target].id, "%s", id);
  snprintf(cache[target].kind, sizeof cache[target].kind, "%s", kind);
  cache[target].list = copy;
  cache[target].n = n;
  cache[target].when = now;
}

void source_cache_store(const char *id, const char *kind, const Stream *list, int n) {
  if (!id || !*id || !list || n <= 0 || !ehChannel(kind)) return;
  if (n > SOURCE_CACHE_SOURCES_MAX) {
    // Out, and not cut: see the math in source_cache.h.
    printf("[source_cache] %s: %d sources exceed the cap of %d; not storing\n",
           id, n, SOURCE_CACHE_SOURCES_MAX);
    return;
  }
  pthread_mutex_lock(&lock);
  storeNoLock(id, kind, list, n, FC_NOW());
  pthread_mutex_unlock(&lock);
}

int source_cache_take(const char *id, const char *kind, Stream **list, int *n) {
  int i, r = FC_NOTHING;
  if (list) *list = NULL;
  if (n) *n = 0;
  if (!id || !*id || !kind) return FC_NOTHING;
  pthread_mutex_lock(&lock);
  i = find(id, kind, FC_NOW());
  if (i >= 0) {
    // CONSUMES: the entry leaves the cache and ownership of the list passes to the
    // caller, without copying.
    if (list) { *list = cache[i].list; cache[i].list = NULL; }
    if (n) *n = cache[i].n;
    release(&cache[i]);
    r = FC_HIT;
  } else if (live && !cancel && !strcmp(emProgress, id) && !strcmp(emProgressKind, kind)) {
    r = FC_EM_PROGRESS;
  }
  pthread_mutex_unlock(&lock);
  return r;
}

int source_cache_n(void) {
  int i, k = 0;
  Uint32 now = FC_NOW();
  pthread_mutex_lock(&lock);
  for (i = 0; i < SOURCE_CACHE_MAX; i++)
    if (cache[i].list && !expired(&cache[i], now)) k++;
  pthread_mutex_unlock(&lock);
  return k;
}

// --- the prefetch thread ----------------------------------------------------------

static int cancelled(void *u) {
  int c;
  (void)u;
  pthread_mutex_lock(&lock); c = cancel; pthread_mutex_unlock(&lock);
  return c;
}

static void *prefetch(void *u) {
  Stream *list = NULL;
  char id[64], base[600], kind[16];
  int n;
  (void)u;
  pthread_mutex_lock(&lock);
  snprintf(id, sizeof id, "%s", emProgress);
  snprintf(base, sizeof base, "%s", emProgressBase);
  snprintf(kind, sizeof kind, "%s", emProgressKind);
  pthread_mutex_unlock(&lock);

  n = addons_query(id, kind, base, ehVod(kind) ? SOURCE_CACHE_THREADS_VOD : SOURCE_CACHE_THREADS,
                       cancelled, NULL, &list);
  // A movie/episode also asks the JS plugins, like the real search does
  // (addons.c), so the list served from here is the same one.
  if (n >= 0 && ehVod(kind) && plugins_active() && !cancelled(NULL)) {
    Stream *extras = NULL;
    int ne = plugins_query(id, kind, &extras);
    if (ne > 0 && extras) {
      Stream *together = realloc(list, (size_t)(n + ne) * sizeof *together);
      if (together) { list = together; memcpy(list + n, extras, (size_t)ne * sizeof *extras); n += ne; }
    }
    free(extras);
  }

  pthread_mutex_lock(&lock);
  if (cancel) {
    // Yielded to a real request, or the app is closing. What came back may be
    // half done: out.
    printf("[source_cache] %s: prefetch yielded (%d sources discarded)\n", id, n > 0 ? n : 0);
  } else if (n > 0) {
    storeNoLock(id, kind, list, n, FC_NOW());
    printf("[source_cache] %s: %d sources primed\n", id, n);
  } else {
    // Nothing or error: do not store. The real request goes to the network and sees for itself.
    printf("[source_cache] %s: prefetch without sources\n", id);
  }
  emProgress[0] = 0;
  live = 0;
  pthread_mutex_unlock(&lock);
  free(list);
  fflush(stdout);
  return NULL;
}

// WITHOUT the lock. Starts the next pending request that is not yet in the cache,
// if there is no thread running and the focus has already rested. Whoever calls has already guaranteed that the
// main search is idle and that the player is not loading.
static void try(void) {
  char id[64] = "", base[600] = "", kind[16] = FC_KIND;
  int k, join;
  Uint32 now = FC_NOW();
  pthread_mutex_lock(&lock);
  if (live || (Uint32)(now - requestEm) < SOURCE_CACHE_WAIT_MS) {
    pthread_mutex_unlock(&lock);
    return;
  }
  for (k = 0; k < 2 && !id[0]; k++) {
    if (!pend[k][0]) continue;
    if (find(pend[k], FC_KIND, now) >= 0) { pend[k][0] = 0; continue; }   // already has it
    snprintf(id, sizeof id, "%s", pend[k]);
    snprintf(base, sizeof base, "%s", pendBase[k]);
    pend[k][0] = 0;
  }
  if (!id[0] && pendVod[0]) {
    // A VOD list younger than the refresh age stays; older ones are fetched
    // again so what Resume plays is never near the debrid link's expiry.
    int i = find(pendVod, pendVodKind, now);
    if (i < 0 || (Uint32)(now - cache[i].when) > SOURCE_CACHE_REFRESH_VOD_MS) {
      snprintf(id, sizeof id, "%s", pendVod);
      snprintf(kind, sizeof kind, "%s", pendVodKind);
    }
    pendVod[0] = 0;
  }
  if (!id[0]) { pthread_mutex_unlock(&lock); return; }
  join = created;
  pthread_mutex_unlock(&lock);

  // The previous thread has already finished (vivo == 0), but still needs to be joined.
  if (join) pthread_join(thread, NULL);

  pthread_mutex_lock(&lock);
  created = 0;
  cancel = 0;
  live = 1;
  snprintf(emProgress, sizeof emProgress, "%s", id);
  snprintf(emProgressBase, sizeof emProgressBase, "%s", base);
  snprintf(emProgressKind, sizeof emProgressKind, "%s", kind);
  if (pthread_create(&thread, NULL, prefetch, NULL) != 0) { live = 0; emProgress[0] = 0; }
  else created = 1;
  pthread_mutex_unlock(&lock);
}

void source_cache_trigger(const char *idBefore, const char *baseBefore,
                           const char *idAfter, const char *baseAfter) {
  int keeps = 0;
  if (!addons_n()) return;
  pthread_mutex_lock(&lock);
  // The one BELOW first: it is where the same arrow that brought the focus here
  // keeps going, and it is the remote's CH+.
  snprintf(pend[0], sizeof pend[0], "%s", idAfter ? idAfter : "");
  snprintf(pend[1], sizeof pend[1], "%s", idBefore  ? idBefore  : "");
  snprintf(pendBase[0], sizeof pendBase[0], "%s", baseAfter ? baseAfter : "");
  snprintf(pendBase[1], sizeof pendBase[1], "%s", baseBefore  ? baseBefore  : "");
  requestEm = FC_NOW();
  // The prefetch that is on the network continues if it is still a neighbor of the new focus;
  // otherwise it stops asking the remaining addons — it was a neighbor of a focus that
  // no longer exists, and every extra request is cost for nothing.
  if (live && !cancel) {
    keeps = (pend[0][0] && !strcmp(emProgress, pend[0])) ||
             (pend[1][0] && !strcmp(emProgress, pend[1]));
    if (!keeps) cancel = 1;
  }
  pthread_mutex_unlock(&lock);
  // A pending request with the main search busy waits for
  // source_cache_advance, which addons_state calls when it lets go.
  if (addons_busy() || player_loading()) return;
  try();
}

void source_cache_trigger_vod(const char *id, const char *kind) {
  if (!addons_n() || !id || !*id || !ehVod(kind)) return;
  pthread_mutex_lock(&lock);
  if (live && !cancel && !strcmp(emProgress, id)) { pthread_mutex_unlock(&lock); return; }
  snprintf(pendVod, sizeof pendVod, "%s", id);
  snprintf(pendVodKind, sizeof pendVodKind, "%s", kind);
  requestEm = FC_NOW();
  pthread_mutex_unlock(&lock);
}

void source_cache_advance(void) {
  if (player_loading()) return;
  try();
}

void source_cache_yield(void) {
  pthread_mutex_lock(&lock);
  if (live) cancel = 1;
  pthread_mutex_unlock(&lock);
}

void source_cache_end(void) {
  int join, i;
  pthread_mutex_lock(&lock);
  cancel = 1;
  join = created;
  pend[0][0] = pend[1][0] = 0;
  pendVod[0] = 0;
  pthread_mutex_unlock(&lock);
  if (join) pthread_join(thread, NULL);
  pthread_mutex_lock(&lock);
  created = live = 0;
  emProgress[0] = 0;
  for (i = 0; i < SOURCE_CACHE_MAX; i++) release(&cache[i]);
  pthread_mutex_unlock(&lock);
}
