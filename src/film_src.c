// See film_src.h.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "film_src.h"
#include "net.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAY(...) do { printf("[film] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)
#ifndef SRC_STALL_MS
#define SRC_STALL_MS 8000    // a server that sends nothing for this long is asked again
#endif
#define SRC_TRIES 6          // in a row without a single byte, waiting longer each time

struct FilmSrc {
  pthread_mutex_t lock;
  pthread_cond_t  came, room;
  char   *url, *near;        // as given, and where its redirects end
  char  **headers;
  uint8_t *ring;
  size_t  size;
  int64_t tail, head;        // the ring holds these bytes of the file: tail..head
  int64_t to;                // 0 = to the end
  int64_t total;
  unsigned job;              // counts src_from calls that need another connection
  int     failed, closing, users, keep;
};

static void after(struct timespec *t, int ms) {
  clock_gettime(CLOCK_MONOTONIC, t);
  t->tv_sec += ms / 1000; t->tv_nsec += (long)(ms % 1000) * 1000000L;
  if (t->tv_nsec >= 1000000000L) { t->tv_sec++; t->tv_nsec -= 1000000000L; }
}

static void drop(FilmSrc *s) {            // with the lock; the last of the two frees it
  const int left = --s->users;
  pthread_mutex_unlock(&s->lock);
  if (left) return;
  for (char **h = s->headers; h && *h; h++) free(*h);
  free(s->headers); free(s->url); free(s->near); free(s->ring);
  pthread_mutex_destroy(&s->lock);
  pthread_cond_destroy(&s->came); pthread_cond_destroy(&s->room);
  free(s);
}

typedef struct { FilmSrc *s; unsigned job; int64_t at; } Trip;    // one connection

static int take(void *u, const char *data, size_t n) {
  Trip *t = u;
  FilmSrc *s = t->s;
  int go = 1;
  pthread_mutex_lock(&s->lock);
  while (n && (go = !s->closing && s->job == t->job)) {
    if (s->tail > t->at) {                // let go before it came: skipped
      const int64_t skip = s->tail - t->at < (int64_t)n ? s->tail - t->at : (int64_t)n;
      t->at += skip; data += skip; n -= (size_t)skip;
      if (s->head < t->at) s->head = t->at;
      continue;
    }
    const size_t room = s->size - (size_t)(s->head - s->tail);
    if (!room) { pthread_cond_wait(&s->room, &s->lock); continue; }
    const size_t at = (size_t)(s->head % (int64_t)s->size);
    size_t k = n < room ? n : room;
    if (k > s->size - at) k = s->size - at;
    memcpy(s->ring + at, data, k);        // the reader never touches what is past `head`
    s->head += (int64_t)k; t->at += (int64_t)k; data += k; n -= k;
    pthread_cond_broadcast(&s->came);
  }
  pthread_mutex_unlock(&s->lock);
  return go;
}
static int stop(void *u) {
  Trip *t = u;
  pthread_mutex_lock(&t->s->lock);
  const int r = t->s->closing || t->s->job != t->job;
  pthread_mutex_unlock(&t->s->lock);
  return r;
}

static int64_t lastByte(const FilmSrc *s) {   // where this job ends, -1 = not known yet
  if (s->to > 0 && (s->total < 0 || s->to < s->total)) return s->to;
  return s->total;
}

static void *work(void *arg) {
  FilmSrc *s = arg;
  char final[4096];
  int tries = 0;
  unsigned job = 0;
  pthread_mutex_lock(&s->lock);
  while (!s->closing) {
    if (s->job != job) { job = s->job; tries = 0; }
    const int64_t last = lastByte(s);
    if (s->head < s->tail) s->head = s->tail;                  // let go before it came
    if (!job || s->failed || (last >= 0 && s->head >= last)) { pthread_cond_wait(&s->room, &s->lock); continue; }
    Trip t = { s, job, s->head };
    const int64_t to = s->to;
    char *url = strdup(s->near && tries < 2 ? s->near : s->url);
    pthread_mutex_unlock(&s->lock);
    NetStream r;
    net_stream(url, (const char *const *)s->headers, t.at, to, SRC_STALL_MS, take, stop, &t, &r, final, sizeof final);
    free(url);
    pthread_mutex_lock(&s->lock);
    if (r.total > 0) s->total = r.total;
    if (r.status == 206 || r.status == 200) {
      if (final[0]) { free(s->near); s->near = strdup(final); }
    } else if (s->near) { free(s->near); s->near = NULL; }      // it may have run out: ask anew
    pthread_cond_broadcast(&s->came);
    if (s->closing || s->job != job) continue;
    if (r.bytes > 0) tries = 0;
    else if (r.status == 416 && s->total < 0) s->total = s->head;
    const int64_t end = lastByte(s);
    if (end >= 0 && s->head >= end) continue;
    if (r.status == 200 && r.total < 0 && !r.error) { s->total = s->head; continue; }   // no size, and it ended
    tries++;
    const int refused = r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429;
    if (tries >= SRC_TRIES || (refused && tries >= 3) || (r.status == 200 && t.at > 0 && !r.bytes)) {
      s->failed = r.status >= 400 || r.status == 200 ? r.status : -1;
      SAY("the source gave up at byte %lld: HTTP %d, curl %d", (long long)s->head, r.status, r.error);
      pthread_cond_broadcast(&s->came);
      continue;
    }
    struct timespec until;
    after(&until, r.bytes > 0 ? 50 : 250 << (tries - 1));
    while (!s->closing && s->job == job && pthread_cond_timedwait(&s->room, &s->lock, &until) == 0) {}
  }
  drop(s);
  return NULL;
}

FilmSrc *src_open(const char *url, const char *const *headers, size_t ring) {
  FilmSrc *s = calloc(1, sizeof *s);
  pthread_condattr_t steady;
  pthread_t th;
  int n = 0;
  if (!s) return NULL;
  while (headers && headers[n]) n++;
  s->url = strdup(url);
  s->headers = calloc((size_t)n + 1, sizeof *s->headers);
  for (int i = 0; s->headers && i < n; i++) s->headers[i] = strdup(headers[i]);
  // The memory is only used as the ring fills; a TV short of it gets a smaller one.
  for (s->size = ring; s->size >= 65536 && !(s->ring = malloc(s->size)); ) s->size /= 2;
  s->total = -1; s->users = 2;
  pthread_mutex_init(&s->lock, NULL);
  pthread_condattr_init(&steady);
  pthread_condattr_setclock(&steady, CLOCK_MONOTONIC);
  pthread_cond_init(&s->came, &steady); pthread_cond_init(&s->room, &steady);
  pthread_condattr_destroy(&steady);
  if (!s->url || !s->headers || !s->ring || pthread_create(&th, NULL, work, s)) {
    pthread_mutex_lock(&s->lock); s->users = 1; drop(s);
    return NULL;
  }
  pthread_detach(th);
  return s;
}
void src_close(FilmSrc *s) {
  if (!s) return;
  pthread_mutex_lock(&s->lock);
  s->closing = 1;
  pthread_cond_broadcast(&s->room);
  drop(s);
}

void src_from(FilmSrc *s, int64_t at, int64_t to) {
  pthread_mutex_lock(&s->lock);
  const int here = at >= s->tail && at <= s->head && s->job && !s->failed;
  if (here) s->tail = at; else s->tail = s->head = at;
  // The connection that is open goes on when it leads to the same end.
  if (!here || s->to != to) { s->job++; s->failed = 0; }
  s->to = to;
  pthread_cond_broadcast(&s->room);
  pthread_mutex_unlock(&s->lock);
}

int src_copy(FilmSrc *s, int64_t at, void *dst, size_t n) {
  int r = 0;
  pthread_mutex_lock(&s->lock);
  if (at < s->tail || n > s->size) r = -1;
  else if (at + (int64_t)n <= s->head) r = 1;
  else {
    const int64_t last = lastByte(s);
    if (s->failed || (last >= 0 && at + (int64_t)n > last)) r = -1;
  }
  pthread_mutex_unlock(&s->lock);
  if (r != 1) return r;
  // Without the lock: only this thread moves `tail`, and nothing writes between it and `head`.
  const size_t from = (size_t)(at % (int64_t)s->size), first = n < s->size - from ? n : s->size - from;
  memcpy(dst, s->ring + from, first);
  memcpy((uint8_t *)dst + first, s->ring, n - first);
  return 1;
}
void src_let_go(FilmSrc *s, int64_t at) {
  pthread_mutex_lock(&s->lock);
  if (at > s->tail && !(s->keep && at <= s->head && at - s->tail < (int64_t)s->size / 2)) {
    s->tail = at;
    pthread_cond_signal(&s->room);
  }
  pthread_mutex_unlock(&s->lock);
}

void src_keep(FilmSrc *s, int on) {
  pthread_mutex_lock(&s->lock);
  s->keep = on;
  pthread_mutex_unlock(&s->lock);
}

int64_t src_ahead(FilmSrc *s, int64_t at) {
  pthread_mutex_lock(&s->lock);
  const int64_t r = at >= s->tail && at < s->head ? s->head - at : 0;
  pthread_mutex_unlock(&s->lock);
  return r;
}
int64_t src_total(FilmSrc *s) {
  pthread_mutex_lock(&s->lock);
  const int64_t r = s->total;
  pthread_mutex_unlock(&s->lock);
  return r;
}
int src_failed(FilmSrc *s) {
  pthread_mutex_lock(&s->lock);
  const int r = s->failed;
  pthread_mutex_unlock(&s->lock);
  return r;
}
int src_wait(FilmSrc *s, int ms) {
  struct timespec until;
  pthread_mutex_lock(&s->lock);
  const int64_t head = s->head;
  after(&until, ms);
  if (!s->failed) pthread_cond_timedwait(&s->came, &s->lock, &until);
  const int r = s->head != head;
  pthread_mutex_unlock(&s->lock);
  return r;
}
