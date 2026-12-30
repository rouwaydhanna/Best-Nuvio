// See tv_bus.h.
#include "tv_bus.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__) && !defined(__EMSCRIPTEN__) && !defined(NV_MAC_VIDEO)
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#define SAY(...) do { printf("[bus] " __VA_ARGS__); putchar('\n'); fflush(stdout); } while (0)

typedef struct { int code; char *message; const char *file; int line; const char *func; void *padding; unsigned long magic; } LsError;
typedef union { LsError e; char slack[256]; } LsErr;   // as NvLsError in video.c
typedef int (*LsFilter)(void *, void *, void *);
struct TvBus {
  void    *handle, *ctx;
  char    *reply;
  size_t   size;
  unsigned replyFor, asked;
};

static struct {
  int  (*Register)(const char *, void **, void *);
  int  (*Unregister)(void *, void *);
  int  (*Attach)(void *, void *, void *);
  int  (*CallOneReply)(void *, const char *, const char *, LsFilter, void *, unsigned long *, void *);
  const char *(*Payload)(void *);
  int  (*ErrorInit)(void *);
  void (*ErrorFree)(void *);
  void *(*ctxNew)(void);
  int  (*ctxTurn)(void *, int);
  void (*ctxFree)(void *);
  int  all;
} ls;

static void load(void) {
  void *l = dlopen("libluna-service2.so.3", RTLD_NOW), *g = dlopen("libglib-2.0.so.0", RTLD_NOW);
  if (!l) l = dlopen("libluna-service2.so", RTLD_NOW);
  if (!l || !g) { SAY("%s", dlerror()); return; }
  *(void **)&ls.Register = dlsym(l, "LSRegister");
  *(void **)&ls.Unregister = dlsym(l, "LSUnregister");
  *(void **)&ls.Attach = dlsym(l, "LSGmainContextAttach");
  *(void **)&ls.CallOneReply = dlsym(l, "LSCallOneReply");
  *(void **)&ls.Payload = dlsym(l, "LSMessageGetPayload");
  *(void **)&ls.ErrorInit = dlsym(l, "LSErrorInit");
  *(void **)&ls.ErrorFree = dlsym(l, "LSErrorFree");
  *(void **)&ls.ctxNew = dlsym(g, "g_main_context_new");
  *(void **)&ls.ctxTurn = dlsym(g, "g_main_context_iteration");
  *(void **)&ls.ctxFree = dlsym(g, "g_main_context_unref");
  ls.all = ls.Register && ls.Unregister && ls.Attach && ls.CallOneReply && ls.Payload && ls.ctxNew && ls.ctxTurn && ls.ctxFree;
  if (!ls.all) SAY("a function is missing");
}

static int64_t now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void clean(LsErr *e) {
  memset(e, 0, sizeof *e);
  if (ls.ErrorInit) ls.ErrorInit(e);
}
static void why(const char *what, LsErr *e) {
  SAY("%s: code=%d %.200s", what, e->e.code, e->e.message ? e->e.message : "");
  if (ls.ErrorFree && e->e.message) ls.ErrorFree(e);
}

// Which question it answers travels with it, so that a late one is dropped. One thread
// asks, and the answers come on that same thread (ctxTurn below).
typedef struct { TvBus *b; unsigned n; } Asked;
static int onReply(void *h, void *msg, void *arg) {
  Asked *a = arg;
  (void)h;
  if (a->n == a->b->asked) {
    const char *p = ls.Payload(msg);
    snprintf(a->b->reply, a->b->size, "%s", p ? p : "");
    a->b->replyFor = a->n;
  }
  free(a);
  return 1;
}

TvBus *tv_bus_open(const char *as) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  static unsigned n;
  char name[96];
  LsErr e;
  TvBus *b;
  pthread_once(&once, load);
  if (!ls.all || !(b = calloc(1, sizeof *b))) return NULL;
  snprintf(name, sizeof name, "com.webos.avconnector.%s-%d-%u", as, (int)getpid(), __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED));
  clean(&e);
  if (!ls.Register(name, &b->handle, &e) || !b->handle) { why("the bus refused the name", &e); free(b); return NULL; }
  b->ctx = ls.ctxNew();
  if (!ls.Attach(b->handle, b->ctx, &e)) {
    why("attach", &e);
    ls.Unregister(b->handle, NULL);
    ls.ctxFree(b->ctx);
    free(b);
    return NULL;
  }
  return b;
}

void tv_bus_close(TvBus *b) {
  LsErr e;
  if (!b) return;
  clean(&e);
  // A handle that will not leave still uses its context: that one stays, then.
  if (ls.Unregister(b->handle, &e)) { ls.ctxFree(b->ctx); free(b); }
  else why("unregister", &e);
}

int tv_bus_ask(TvBus *b, const char *method, const char *load_, char *reply, size_t size, int ms) {
  char uri[160];
  LsErr e;
  Asked *a;
  unsigned long token = 0;
  const int64_t until = now_ms() + ms;
  reply[0] = 0;
  if (!b || !(a = malloc(sizeof *a))) return 0;
  snprintf(uri, sizeof uri, "luna://com.webos.%s", method);
  clean(&e);
  b->reply = reply; b->size = size;
  a->b = b; a->n = ++b->asked;
  if (!ls.CallOneReply(b->handle, uri, load_, onReply, a, &token, &e)) { why(method, &e); free(a); return 0; }
  while (b->replyFor != b->asked && now_ms() < until)
    if (!ls.ctxTurn(b->ctx, 0)) usleep(4000);
  if (b->replyFor != b->asked) { SAY("%s: no answer in %d ms", method, ms); b->asked++; return 0; }
  SAY("%s -> %.900s", method, reply);
  return strstr(reply, "\"returnValue\":true") != NULL || strstr(reply, "\"returnValue\": true") != NULL;
}

#else
TvBus *tv_bus_open(const char *as) { (void)as; return NULL; }
void   tv_bus_close(TvBus *b) { (void)b; }
int    tv_bus_ask(TvBus *b, const char *method, const char *load, char *reply, size_t size, int ms) {
  (void)b; (void)method; (void)load; (void)size; (void)ms;
  reply[0] = 0;
  return 0;
}
#endif
