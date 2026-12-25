// See fake_sources.h.
#include "fake_sources.h"
#include "data.h"
#include "source_filter.h"
#include "source_notice.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// "number \t when" is a fake, "wait kind when number" one that had trouble (since 2.13).
#define FAKE_FILE   "fake-sources.txt"
#define FAKE_MAX    400
#define FAKE_KEEP_S (90L * 24 * 3600)

static struct { unsigned long long id; long when; int kind; } fakes[FAKE_MAX];   // kind 0 = a fake
static int nFakes, next, loaded;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long mix(unsigned long long h, const char *t, size_t n) {
  size_t i;
  for (i = 0; i < n && t[i]; i++) { h ^= (unsigned char)tolower((unsigned char)t[i]); h *= 1099511628211ull; }
  return (h ^ '|') * 1099511628211ull;
}
static unsigned long long idOf(const char *title, const Stream *s) {
  char hash[41], size[24] = "";
  unsigned long long h = mix(14695981039346656037ull, title, 128);
  source_hash(s, hash);
  // Without a torrent the release's name and size say which file it is.
  if (hash[0]) h = mix(h, hash, 40);
  else {
    const char *name = s->title_text[0] ? s->title_text : s->description;
    snprintf(size, sizeof size, "%ld", s->sizeMB);
    h = mix(mix(h, name, strcspn(name, "\n")), size, sizeof size);
  }
  return mix(h, s->file, sizeof s->file);
}

// How long it is worth knowing, and how long it stays in the file: a second failure within a
// day counts for more than the first.
#define AGAIN 16                 // added to the kind
static long keepFor(int kind) {
  return kind == NOTICE_NONE ? FAKE_KEEP_S : (kind & ~AGAIN) == NOTICE_GONE ? 30L * 24 * 3600
       : kind & AGAIN ? 6L * 3600 : kind == NOTICE_FAILED ? 600L : 3600L;
}
static long storeFor(int kind) { long k = keepFor(kind); return kind && k < 24L * 3600 ? 24L * 3600 : k; }

static void load(void) {
  char *t, *line, *ctx = NULL;
  long now = (long)time(NULL);
  if (loaded) return;
  loaded = 1;
  if (!(t = data_read(FAKE_FILE))) return;
  for (line = strtok_r(t, "\n", &ctx); line && nFakes < FAKE_MAX; line = strtok_r(NULL, "\n", &ctx)) {
    unsigned long long id;
    long when;
    int kind = 0;
    if (sscanf(line, "wait %d %ld %llx", &kind, &when, &id) == 3) { if (kind <= NOTICE_NONE) continue; }
    else if (sscanf(line, "%llx %ld", &id, &when) != 2) continue;
    if (now - when > storeFor(kind)) continue;
    fakes[nFakes].id = id; fakes[nFakes].kind = kind; fakes[nFakes++].when = when;
  }
  free(t);
}
static int find(unsigned long long id) {
  int i;
  for (i = 0; i < nFakes; i++) if (fakes[i].id == id) return i;
  return -1;
}
static int has(unsigned long long id) { int i = find(id); return i >= 0 && !fakes[i].kind; }
static void save(void) {
  static char t[FAKE_MAX * 48];
  size_t k = 0;
  int i;
  t[0] = 0;
  for (i = 0; i < nFakes; i++)
    k += (size_t)(fakes[i].kind ? snprintf(t + k, sizeof t - k, "wait %d %ld %016llx\n", fakes[i].kind, fakes[i].when, fakes[i].id)
                                : snprintf(t + k, sizeof t - k, "%016llx\t%ld\n", fakes[i].id, fakes[i].when));
  data_write(FAKE_FILE, t);
}
static void put(unsigned long long id, int kind) {
  int i = find(id);
  if (i < 0) {
    i = nFakes < FAKE_MAX ? nFakes++ : next;
    if (nFakes == FAKE_MAX) next = (i + 1) % FAKE_MAX;
  }
  fakes[i].id = id; fakes[i].kind = kind; fakes[i].when = (long)time(NULL);
  save();
}

int fake_sources_has(const char *title, const Stream *s) {
  int r;
  if (!title || !*title || !s) return 0;
  pthread_mutex_lock(&lock);
  load();
  r = nFakes > 0 && has(idOf(title, s));
  pthread_mutex_unlock(&lock);
  return r;
}
int fake_sources_known(const Stream *s, void *title) { return fake_sources_has(title, s); }

void fake_sources_add(const char *title, const Stream *s) {
  unsigned long long id;
  if (!title || !*title || !s) return;
  id = idOf(title, s);
  pthread_mutex_lock(&lock);
  load();
  if (!has(id)) put(id, 0);
  pthread_mutex_unlock(&lock);
}

int fake_sources_trouble(const char *title, const Stream *s) {
  int i, r = NOTICE_NONE;
  if (!title || !*title || !s) return r;
  pthread_mutex_lock(&lock);
  load();
  if (nFakes > 0 && (i = find(idOf(title, s))) >= 0 && fakes[i].kind &&
      (long)time(NULL) - fakes[i].when <= keepFor(fakes[i].kind)) r = fakes[i].kind & ~AGAIN;
  pthread_mutex_unlock(&lock);
  return r;
}
void fake_sources_set_trouble(const char *title, const Stream *s, int kind) {
  unsigned long long id;
  int i;
  if (!title || !*title || !s) return;
  id = idOf(title, s);
  pthread_mutex_lock(&lock);
  load();
  i = find(id);
  if (i >= 0 && !fakes[i].kind) {}                 // a fake stays one
  else if (kind > NOTICE_NONE) {
    // One look at a list can come across it twice: that is still the same time.
    int before = i >= 0 && (fakes[i].kind & ~AGAIN) == kind;
    put(id, before && kind != NOTICE_LOADING && (fakes[i].kind & AGAIN || (long)time(NULL) - fakes[i].when > 60) ? kind | AGAIN : kind);
  }
  else if (i >= 0) { fakes[i] = fakes[--nFakes]; next = 0; save(); }
  pthread_mutex_unlock(&lock);
}
