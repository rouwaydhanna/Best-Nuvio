// The per-channel source cache and the guide neighbors' prefetch.
//
// WHY THIS TEST EXISTS. source_cache.c's rules are the kind that fails silently:
// an expired entry that is served plays a dead link "that looks fresh"; a
// prefetch that doesn't yield delays the channel the person just asked for; a
// half list stored as whole makes a channel lose sources with no error in the
// log. No screen shows this. So each rule is exercised here, with the clock in
// hand and the network faked.
//
// The network is a DOUBLE of addons_query that blocks until the test lets
// go — that's how "in progress", "yielded" and "discarded" are observed without
// sleeping and waiting for chance. addons_busy and player_loading are
// doubles too: they are the prefetch's INPUTS, and the test controls them.
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <pthread.h>
#include <SDL2/SDL_stdinc.h>

static Uint32 clock_ = 100000;
static Uint32 clockTest(void) { return clock_; }
#define FC_NOW() clockTest()
#include "../src/source_cache.c"

// --- dubles ------------------------------------------------------------------------

static int searchBusy;
static int playerLoading;
int addons_busy(void)       { return searchBusy; }
int player_loading(void)    { return playerLoading; }
int addons_n(void)             { return 3; }
static int pluginsOn;
int plugins_active(void)       { return pluginsOn; }
int plugins_query(const char *imdb, const char *kind, Stream **out2) {
  Stream *l = calloc(1, sizeof(Stream));
  (void)kind;
  snprintf(l->url, sizeof l->url, "https://plugin/%s", imdb);
  *out2 = l;
  return 1;
}

// The "network": three addons, each waiting for the test to let go (`solto[k]`)
// or for cancellation. Records what it saw for the test to check.
static pthread_mutex_t netLock = PTHREAD_MUTEX_INITIALIZER;
static int released[3];
static int queries;            // quantas vezes foi chamada
static char lastId[64];        // id da ultima chamada
static int inside;               // 1 while a call is blocked
static int addonsAsked;    // how far the last call got
static int ignoresCancel;         // returns a list even when cancelled (simulates the race)
static int sourcesByQuery = 2;

static void releaseAll(void) {
  pthread_mutex_lock(&netLock);
  released[0] = released[1] = released[2] = 1;
  pthread_mutex_unlock(&netLock);
}
static void attachAll(void) {
  pthread_mutex_lock(&netLock);
  released[0] = released[1] = released[2] = 0;
  pthread_mutex_unlock(&netLock);
}
static void releaseAddon(int k) {
  pthread_mutex_lock(&netLock); released[k] = 1; pthread_mutex_unlock(&netLock);
}

int addons_query(const char *id, const char *kind, const char *base, int threads,
                     int (*cancelled)(void *), void *ctx, Stream **out2) {
  int k, n = 0, i;
  (void)base;
  Stream *l;
  (void)threads;
  // the guide's prefetch asks for the same type as playChannel; the spotlight's
  // for the title's (source_cache_trigger_vod)
  assert(!strcmp(kind, "tv") || !strcmp(kind, "series") || !strcmp(kind, "movie"));
  *out2 = NULL;
  pthread_mutex_lock(&netLock);
  queries++;
  snprintf(lastId, sizeof lastId, "%s", id);
  inside = 1;
  addonsAsked = 0;
  pthread_mutex_unlock(&netLock);
  for (k = 0; k < 3; k++) {
    for (;;) {
      int s, c = cancelled ? cancelled(ctx) : 0;
      pthread_mutex_lock(&netLock); s = released[k]; pthread_mutex_unlock(&netLock);
      if (s || c) break;
      usleep(500);
    }
    if (!ignoresCancel && cancelled && cancelled(ctx)) {
      pthread_mutex_lock(&netLock); inside = 0; pthread_mutex_unlock(&netLock);
      return -1;
    }
    pthread_mutex_lock(&netLock); addonsAsked = k + 1; pthread_mutex_unlock(&netLock);
  }
  n = sourcesByQuery;
  l = calloc((size_t)(n > 0 ? n : 1), sizeof(Stream));
  for (i = 0; i < n; i++) snprintf(l[i].url, sizeof l[i].url, "https://x/%s/%d.m3u8", id, i);
  pthread_mutex_lock(&netLock); inside = 0; pthread_mutex_unlock(&netLock);
  if (n <= 0) { free(l); return 0; }
  *out2 = l;
  return n;
}

// --- apoio -----------------------------------------------------------------------

static int threadLive(void) {
  int v;
  pthread_mutex_lock(&lock); v = live; pthread_mutex_unlock(&lock);
  return v;
}
static int netInside(void) {
  int d;
  pthread_mutex_lock(&netLock); d = inside; pthread_mutex_unlock(&netLock);
  return d;
}
static int nQueries(void) {
  int c;
  pthread_mutex_lock(&netLock); c = queries; pthread_mutex_unlock(&netLock);
  return c;
}
// Wait with a cap: a test that hangs is worse than one that fails.
static void waitUntil(int (*cond)(void), int want, const char *what) {
  int i;
  for (i = 0; i < 4000 && cond() != want; i++) usleep(1000);
  if (cond() != want) { fprintf(stderr, "TRAVOU esperando %s\n", what); assert(0); }
}
static void waitThread(void)   { waitUntil(threadLive, 0, "o fio de prefetch terminar"); }
static void waitInside(void){ waitUntil(netInside, 1, "a rede ser chamada"); }

static Stream *listOf(int n, const char *brand) {
  Stream *l = calloc((size_t)n, sizeof(Stream));
  int i;
  for (i = 0; i < n; i++) snprintf(l[i].label2, sizeof l[i].label2, "%s-%d", brand, i);
  return l;
}

// A trigger that has already passed the focus rest and has been advanced.
static void triggerEAdvance(const char *before, const char *after) {
  source_cache_trigger(before, NULL, after, NULL);
  clock_ += SOURCE_CACHE_WAIT_MS;
  source_cache_advance();
}

int main(void) {
  Stream *l; int n;

  // 1. HIT, AND A HIT CONSUMES. What goes in comes out the same, only once.
  { Stream *g = listOf(3, "a");
    source_cache_store("canal:a", "tv", g, 3);
    free(g);
    assert(source_cache_n() == 1);
    assert(source_cache_take("canal:a", "tv", &l, &n) == FC_HIT);
    assert(n == 3 && !strcmp(l[2].label2, "a-2"));
    free(l);
    assert(source_cache_take("canal:a", "tv", &l, &n) == FC_NOTHING);
    assert(source_cache_n() == 0); }
  puts("ok  acerto devolve a lista e consome a entrada");

  // 2. THE KEY IS id+type. "channel" and "tv" are both channels but are distinct keys
  //    (playChannel asks for "tv"; the cache does not guess).
  { Stream *g = listOf(1, "b");
    source_cache_store("canal:b", "channel", g, 1);
    assert(source_cache_take("canal:b", "tv", &l, &n) == FC_NOTHING);
    assert(source_cache_take("canal:b", "channel", &l, &n) == FC_HIT);
    free(l); free(g); }
  puts("ok  a chave e id+tipo");

  // 3. WHAT DOES NOT GO IN: movie, empty list, list above the cap.
  { Stream *g = listOf(SOURCE_CACHE_SOURCES_MAX + 1, "c");
    source_cache_store("tt1", "movie", g, 2);
    source_cache_store("canal:c", "tv", g, 0);
    source_cache_store("canal:c", "tv", g, SOURCE_CACHE_SOURCES_MAX + 1);
    assert(source_cache_n() == 0);
    source_cache_store("canal:c", "tv", g, SOURCE_CACHE_SOURCES_MAX);
    assert(source_cache_n() == 1);
    assert(source_cache_take("canal:c", "tv", &l, &n) == FC_HIT && n == SOURCE_CACHE_SOURCES_MAX);
    free(l); free(g); }
  puts("ok  filme, vazio e acima do teto ficam fora; no teto entra");

  // 4. EXPIRY. At the limit it still holds; one ms later it does not — and the memory is released.
  { Stream *g = listOf(2, "d");
    source_cache_store("canal:d", "tv", g, 2);
    clock_ += SOURCE_CACHE_VALIDITY_MS;
    assert(source_cache_n() == 1);
    clock_ += 1;
    assert(source_cache_n() == 0);
    assert(source_cache_take("canal:d", "tv", &l, &n) == FC_NOTHING);
    { int i, busy = 0;
      pthread_mutex_lock(&lock);
      for (i = 0; i < SOURCE_CACHE_MAX; i++) if (cache[i].list) busy++;
      pthread_mutex_unlock(&lock);
      assert(busy == 0); }
    free(g); }
  puts("ok  expirada nao e servida e libera a memoria");

  // 5. ENTRY CAP: the fifth evicts the OLDEST, and only it.
  { Stream *g = listOf(1, "e");
    char id[16]; int k;
    for (k = 0; k < SOURCE_CACHE_MAX + 1; k++) {
      snprintf(id, sizeof id, "canal:e%d", k);
      source_cache_store(id, "tv", g, 1);
      clock_ += 10;
    }
    assert(source_cache_n() == SOURCE_CACHE_MAX);
    assert(source_cache_take("canal:e0", "tv", &l, &n) == FC_NOTHING);
    for (k = 1; k < SOURCE_CACHE_MAX + 1; k++) {
      snprintf(id, sizeof id, "canal:e%d", k);
      assert(source_cache_take(id, "tv", &l, &n) == FC_HIT);
      free(l);
    }
    // Storing the same id AGAIN replaces it, does not duplicate.
    source_cache_store("canal:e9", "tv", g, 1);
    source_cache_store("canal:e9", "tv", g, 1);
    assert(source_cache_n() == 1);
    assert(source_cache_take("canal:e9", "tv", &l, &n) == FC_HIT); free(l);
    free(g); }
  puts("ok  teto de entradas expulsa a mais antiga; mesmo id substitui");

  // 6. THE PREFETCH WAITS FOR THE FOCUS TO REST, and fetches the one BELOW first.
  releaseAll();
  source_cache_trigger("canal:cima", NULL, "canal:baixo", NULL);
  usleep(20000);
  assert(nQueries() == 0);                       // 0 ms: segurando a seta
  clock_ += SOURCE_CACHE_WAIT_MS - 1;
  source_cache_advance();
  usleep(20000);
  assert(nQueries() == 0);
  clock_ += 1;
  source_cache_advance();
  waitThread();
  assert(nQueries() == 1 && !strcmp(lastId, "canal:baixo"));
  source_cache_advance();                            // the second neighbor's turn
  waitThread();
  assert(nQueries() == 2 && !strcmp(lastId, "canal:cima"));
  assert(source_cache_n() == 2);
  source_cache_advance();                            // nada pendente: nada acontece
  usleep(20000);
  assert(nQueries() == 2);
  puts("ok  prefetch arranca so com o foco parado, de baixo antes de cima, um por vez");

  // 7. A NEIGHBOR ALREADY IN THE CACHE IS NOT REQUESTED AGAIN. The end of the list (NULL) neither.
  triggerEAdvance(NULL, "canal:baixo");
  usleep(20000);
  assert(nQueries() == 2 && !threadLive());
  assert(source_cache_take("canal:baixo", "tv", &l, &n) == FC_HIT); free(l);
  assert(source_cache_take("canal:cima", "tv", &l, &n) == FC_HIT); free(l);
  puts("ok  vizinho ja guardado e ponta da lista nao geram requisicao");

  // 8. DOES NOT START while the main search is busy or the player is loading.
  searchBusy = 1;
  source_cache_trigger("canal:f", NULL, NULL, NULL);
  clock_ += SOURCE_CACHE_WAIT_MS;
  source_cache_trigger("canal:f", NULL, NULL, NULL);          // again, now with the rest elapsed
  clock_ += SOURCE_CACHE_WAIT_MS;
  usleep(20000);
  assert(nQueries() == 2);
  searchBusy = 0;
  playerLoading = 1;
  source_cache_advance();
  usleep(20000);
  assert(nQueries() == 2);
  playerLoading = 0;
  source_cache_advance();                            // now it does: it was the pending one from before
  waitThread();
  assert(nQueries() == 3 && !strcmp(lastId, "canal:f"));
  assert(source_cache_take("canal:f", "tv", &l, &n) == FC_HIT); free(l);
  puts("ok  busca real ocupada ou player carregando seguram o prefetch, que sai depois");

  // 9. IN PROGRESS IS ADOPTABLE; the real request for the SAME channel waits instead of repeating.
  attachAll();
  triggerEAdvance(NULL, "canal:g");
  waitInside();
  assert(source_cache_take("canal:g", "tv", &l, &n) == FC_EM_PROGRESS);
  assert(source_cache_take("canal:z", "tv", &l, &n) == FC_NOTHING);
  assert(source_cache_take("canal:g", "channel", &l, &n) == FC_NOTHING);   // tipo diferente
  releaseAll();
  waitThread();
  assert(source_cache_take("canal:g", "tv", &l, &n) == FC_HIT && n == 2); free(l);
  puts("ok  prefetch em curso e visivel como EM_CURSO e vira acerto quando chega");

  // 10. REAL REQUEST FOR ANOTHER CHANNEL: the prefetch YIELDS — it stops asking the
  //     remaining addons, stops being adoptable and stores nothing.
  attachAll();
  triggerEAdvance(NULL, "canal:h");
  waitInside();
  releaseAddon(0);                                  // um addon respondeu
  usleep(20000);
  source_cache_yield();                              // which is what fireSearch does
  assert(source_cache_take("canal:h", "tv", &l, &n) == FC_NOTHING);   // nao adota cancelado
  waitThread();
  assert(addonsAsked == 1);                  // os outros dois nem foram perguntados
  assert(source_cache_n() == 0);
  puts("ok  pedido real faz o prefetch ceder: sem addons a mais, sem lista pela metade");

  // 11. THE RACE: cancelled AFTER the query's last check, which still
  //     returns a list. The cache has its own guard and discards it anyway.
  ignoresCancel = 1;
  attachAll();
  triggerEAdvance(NULL, "canal:i");
  waitInside();
  source_cache_yield();
  releaseAll();
  waitThread();
  assert(source_cache_n() == 0);
  ignoresCancel = 0;
  puts("ok  lista que chega depois de ceder e descartada");

  // 12. THE FOCUS CHANGED: a prefetch in progress that is still a neighbor continues; one that is no
  //     longer a neighbor yields. And while one is in flight, no other starts.
  attachAll();
  triggerEAdvance("canal:j", "canal:k");        // arranca k
  waitInside();
  assert(!strcmp(lastId, "canal:k"));
  { int before = nQueries();
    source_cache_trigger("canal:k", NULL, "canal:m", NULL);   // k is still a neighbor: continues
    clock_ += SOURCE_CACHE_WAIT_MS; source_cache_advance();
    usleep(20000);
    assert(nQueries() == before && threadLive());
    assert(source_cache_take("canal:k", "tv", &l, &n) == FC_EM_PROGRESS);
    source_cache_trigger("canal:p", NULL, "canal:q", NULL);   // k saiu da vizinhanca: cede
    clock_ += SOURCE_CACHE_WAIT_MS; source_cache_advance();
    usleep(20000);
    assert(nQueries() == before);                 // nada novo enquanto k nao sai
    assert(source_cache_take("canal:k", "tv", &l, &n) == FC_NOTHING);
    releaseAll();
    waitThread();
    assert(source_cache_n() == 0);                   // k cedeu: nada guardado
    source_cache_advance();                          // agora q, depois p
    waitThread();
    assert(nQueries() == before + 1 && !strcmp(lastId, "canal:q")); }
  puts("ok  foco novo mantem o prefetch que ainda e vizinho e cede o que nao e");

  // 13. WITHOUT ADDONS, nothing is triggered. (the stub's addons_n is fixed; the empty case
  //     is covered by the guard in addons_query, which returns 0 with no addon.)
  //     SHUTDOWN with a prefetch in flight: yields, joins and empties.
  attachAll();
  source_cache_advance();                            // p, pendente do passo 12
  waitInside();
  source_cache_end();
  assert(!threadLive() && source_cache_n() == 0);
  assert(source_cache_take("canal:p", "tv", &l, &n) == FC_NOTHING);
  puts("ok  encerrar com prefetch no ar cede, junta o fio e esvazia");

  // 14. THE SPOTLIGHT'S RESUME (VOD): waits for the rest, asks addons AND
  //     plugins, serves the list once, keeps it past the channel validity and
  //     drops it past its own; a fresh list is not fetched again.
  releaseAll();
  pluginsOn = 1;
  { int before = nQueries();
    source_cache_trigger_vod("tt0000009:2:3", "series");
    source_cache_advance();                          // before the rest: nothing
    usleep(20000);
    assert(nQueries() == before);
    clock_ += SOURCE_CACHE_WAIT_MS; source_cache_advance();
    waitThread();
    assert(nQueries() == before + 1 && !strcmp(lastId, "tt0000009:2:3"));
    clock_ += SOURCE_CACHE_VALIDITY_MS + 1000;     // past a channel's life, inside VOD's
    source_cache_trigger_vod("tt0000009:2:3", "series");
    clock_ += SOURCE_CACHE_WAIT_MS; source_cache_advance();
    usleep(20000);
    assert(nQueries() == before + 1);             // still fresh: not asked again
    assert(source_cache_take("tt0000009:2:3", "series", &l, &n) == FC_HIT);
    assert(n == sourcesByQuery + 1 && !strncmp(l[n - 1].url, "https://plugin/", 15));
    free(l);
    assert(source_cache_take("tt0000009:2:3", "series", &l, &n) == FC_NOTHING);   // consumed
    source_cache_trigger_vod("tt0000008", "movie");
    clock_ += SOURCE_CACHE_WAIT_MS; source_cache_advance();
    waitThread();
    clock_ += SOURCE_CACHE_VALIDITY_VOD_MS + 1000;
    assert(source_cache_take("tt0000008", "movie", &l, &n) == FC_NOTHING); }   // expired
  pluginsOn = 0;
  source_cache_end();
  puts("ok  retomada do destaque: espera, pede addons e plugins, serve uma vez, expira");

  puts("fontecache: tudo ok");
  return 0;
}
