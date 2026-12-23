// Behavioral test of the source-job contract in app.c.
//
// app.c is included to exercise the real scheduler implementation. The linker
// removes the screens that do not enter this test; the stubs below isolate only
// player, streams and the Stalker network. The resolver barrier makes it possible
// to reproduce a stale response without depending on network or timing.
#define SDL_MAIN_HANDLED
#include "../src/app.c"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
  pthread_mutex_t lock;
  pthread_cond_t event;
  int calls;
  int active;
  int maxActive;
  int started;
  int release_;
  char ids[8][80];
} Barrier;

static Barrier resolveBarrier = {
  PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0, 0, 0, 0, {{0}}
};
static int idPlayerIsOpen;
static int playerLeaving;
static char idChannel[80];
static int layouts;
static char lastUrl[4096];
static int errorsPlayer;
static int sourceCurrent;
static Stream list[2];
static int listN;
static int addonCalls;

static void barrier_reset(void) {
  pthread_mutex_lock(&resolveBarrier.lock);
  resolveBarrier.calls = 0;
  resolveBarrier.active = 0;
  resolveBarrier.maxActive = 0;
  resolveBarrier.started = 0;
  resolveBarrier.release_ = 0;
  memset(resolveBarrier.ids, 0, sizeof resolveBarrier.ids);
  pthread_mutex_unlock(&resolveBarrier.lock);
}

static void wait_start(int n) {
  struct timespec limit;
  clock_gettime(CLOCK_REALTIME, &limit);
  limit.tv_sec += 2;
  pthread_mutex_lock(&resolveBarrier.lock);
  while (resolveBarrier.started < n) {
    int r = pthread_cond_timedwait(&resolveBarrier.event,
                                   &resolveBarrier.lock, &limit);
    assert(r == 0 || r == ETIMEDOUT);
    assert(r != ETIMEDOUT && "worker didn't start within the limit");
  }
  pthread_mutex_unlock(&resolveBarrier.lock);
}

static void free_resolve(void) {
  pthread_mutex_lock(&resolveBarrier.lock);
  resolveBarrier.release_ = 1;
  pthread_cond_broadcast(&resolveBarrier.event);
  pthread_mutex_unlock(&resolveBarrier.lock);
}

static void wait_job_ready(void) {
  for (int i = 0; i < 2000; i++) {
    if (atomic_load_explicit(&sourceJob.state, memory_order_acquire) == FJOB_DONE)
      return;
    usleep(1000);
  }
  assert(!"worker didn't finish within the limit");
}

static void clear_scenario(void) {
  free_resolve();
  if (threadSourceLive) {
    wait_job_ready();
    assert(pthread_join(threadSource, NULL) == 0);
    threadSourceLive = 0;
  }
  atomic_store_explicit(&sourceJob.state, FJOB_IDLE, memory_order_release);
  sourceJob.kind = FJOB_NONE;
  sourceJob.renewing = 0;
  sourceJob.result = -1;
  sourceJob.gen = 0;
  sourceRequestGen = 0;
  atomic_store_explicit(&stalkerGen, 0, memory_order_release);
  waitingSource = 2;
  sourceChosen = -2;
  stalkerRenewing = 0;
  channelSourceIdx = -1;
  idPlayerIsOpen = 1;
  playerLeaving = 0;
  snprintf(idChannel, sizeof idChannel, "%s", "stalker:reset");
  layouts = 0;
  errorsPlayer = 0;
  sourceCurrent = -1;
  lastUrl[0] = 0;
  listN = 0;
  addonCalls = 0;
  clearSourcePending();
  barrier_reset();
}

static unsigned new_request(const char *id) {
  unsigned g = newGenSource();
  sourceRequestGen = g;
  waitingSource = 2;
  snprintf(idChannel, sizeof idChannel, "%s", id ? id : "");
  return g;
}

static void start_stalker(const char *id, int renewing) {
  unsigned g = new_request(id);
  int r = requestSourceJob(FJOB_STALKER, g, id, renewing);
  assert(r == 0);
  wait_start(1);
}

static void finish_job(void) {
  wait_job_ready();
  processSourceJob();
}

// ---- Stubs of the path reached by processSourceJob/chooseSource* ----

int stalker_resolve(const char *id, char *url, unsigned n) {
  pthread_mutex_lock(&resolveBarrier.lock);
  int idx_ = resolveBarrier.calls++;
  assert(idx_ < (int)(sizeof resolveBarrier.ids / sizeof resolveBarrier.ids[0]));
  snprintf(resolveBarrier.ids[idx_], sizeof resolveBarrier.ids[idx_], "%s", id);
  resolveBarrier.active++;
  if (resolveBarrier.active > resolveBarrier.maxActive)
    resolveBarrier.maxActive = resolveBarrier.active;
  resolveBarrier.started++;
  pthread_cond_broadcast(&resolveBarrier.event);
  while (!resolveBarrier.release_)
    pthread_cond_wait(&resolveBarrier.event, &resolveBarrier.lock);
  resolveBarrier.active--;
  pthread_mutex_unlock(&resolveBarrier.lock);
  snprintf(url, n, "https://fresh/%s", id);
  return 1;
}

int stream_first_good(int attempts) {
  (void)attempts;
  __atomic_add_fetch(&addonCalls, 1, __ATOMIC_RELAXED);
  return 7;
}

static int checkStopped;
void stream_check_stop(int yes) { checkStopped = yes; }

int stream_channel_first_live(int attempts) { (void)attempts; return -1; }
int stream_channel_class_chosen(void) { return 0; }
int stream_channel_next(int a) { return a + 1; }
int stream_channel_deadline_long(int i) { (void)i; return 1; }
int stream_auto(void) { return -1; }

void stream_set_list(const Stream *new2, int n) {
  layouts++;
  listN = n > 2 ? 2 : n;
  if (listN > 0 && new2) list[0] = new2[0];
}

const Stream *stream_item(int idx_) {
  return idx_ >= 0 && idx_ < listN ? &list[idx_] : NULL;
}

void stream_set_current(int idx_) { sourceCurrent = idx_; }

const char *player_id_channel(void) { return idChannel; }
int player_is_open(void) { return idPlayerIsOpen; }
int player_mini_active(void) { return 0; }
int player_wants_quit(void) { return playerLeaving; }
void player_set_source(const char *url) {
  snprintf(lastUrl, sizeof lastUrl, "%s", url ? url : "");
}
void player_error_source(void) { errorsPlayer++; }
void player_close_mini(void) { idPlayerIsOpen = 0; }
void milestone(const char *text) { (void)text; }

static void test_generates_invalid_e_single_flight(void) {
  clear_scenario();
  start_stalker("stalker:A", 0);

  // The first response stays stuck. B comes in as pending, then A replaces B: the
  // stale result cannot assemble anything and only one new worker should be born.
  unsigned gB = new_request("xtream:B");
  assert(requestSourceJob(FJOB_ADDON, gB, NULL, 0) == 1);
  unsigned gA2 = new_request("stalker:A");
  assert(requestSourceJob(FJOB_STALKER, gA2, "stalker:A", 0) == 1);
  assert(resolveBarrier.maxActive == 1);

  free_resolve();
  finish_job();
  wait_start(2);
  assert(layouts == 0);
  assert(resolveBarrier.started == 2);
  assert(resolveBarrier.maxActive == 1);
  // The second request is the newer A; B must never appear in the resolver.
  assert(!strcmp(resolveBarrier.ids[0], "stalker:A"));
  assert(!strcmp(resolveBarrier.ids[1], "stalker:A"));
  finish_job();
  assert(layouts == 1);
  assert(!strcmp(lastUrl, "")); // the initial path publishes the list, not the player
}

static void test_swap_xtream_not_wait_e_addon_serializes(void) {
  clear_scenario();
  start_stalker("stalker:old", 0);

  struct timespec before, after;
  clock_gettime(CLOCK_MONOTONIC, &before);
  processSourceJob();
  clock_gettime(CLOCK_MONOTONIC, &after);
  long ms = (after.tv_sec - before.tv_sec) * 1000L +
            (after.tv_nsec - before.tv_nsec) / 1000000L;
  assert(ms < 100 && "polling do job bloqueou esperando rede");

  unsigned g = new_request("xtream:new");
  sourceChosen = 0; // resultado imediato do ramo Xtream
  (void)g;
  assert(layouts == 0);
  free_resolve();
  finish_job();
  assert(layouts == 0);

  // The freed slot can then accept the addon search of the new screen.
  clear_scenario();
  start_stalker("stalker:old", 0);
  unsigned gAddon = new_request("");
  assert(requestSourceJob(FJOB_ADDON, gAddon, NULL, 0) == 1);
  free_resolve();
  finish_job();
  finish_job();
  assert(addonCalls == 1);
  assert(sourceChosen == 7);
  assert(resolveBarrier.maxActive == 1);
}

static void test_renewal_after_quit_e_discarded(void) {
  clear_scenario();
  start_stalker("stalker:renew", 1);
  stalkerRenewing = 1;
  idPlayerIsOpen = 0;
  playerLeaving = 1;
  cancelSourceIfLeft();
  assert(stalkerRenewing == 0);
  free_resolve();
  finish_job();
  assert(layouts == 0);
  assert(errorsPlayer == 0);
  assert(!strcmp(lastUrl, ""));
}

// Back while a movie's sources are checked, then Play again: the first check is told
// to stop, its answer opens nothing, and the second one starts by itself.
static void test_leaving_a_movie_frees_play(void) {
  clear_scenario();
  start_stalker("stalker:busy", 0);          // the only worker is taken
  unsigned g1 = new_request("");
  assert(requestSourceJob(FJOB_ADDON, g1, NULL, 0) == 1);
  idPlayerIsOpen = 0;
  cancelSourceIfLeft();
  assert(waitingSource == 0 && checkStopped == 1 && sourcePendingKind == FJOB_NONE);
  free_resolve();
  finish_job();
  assert(sourceChosen == -2 && addonCalls == 0);

  idPlayerIsOpen = 1;
  unsigned g2 = new_request("");
  sourceChosen = -2;
  cancelSourceIfLeft();                      // the player is open: nothing to cancel
  assert(waitingSource == 2);
  assert(requestSourceJob(FJOB_ADDON, g2, NULL, 0) == 0);
  assert(checkStopped == 0);
  finish_job();
  assert(addonCalls == 1 && sourceChosen == 7);
}

int main(void) {
  test_generates_invalid_e_single_flight();
  test_swap_xtream_not_wait_e_addon_serializes();
  test_renewal_after_quit_e_discarded();
  test_leaving_a_movie_frees_play();
  puts("stalker-scheduler: tudo ok");
  return 0;
}
