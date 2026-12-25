// See fake_sources.h.
#include "fake_sources.h"
#include "data.h"
#include "source_filter.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FAKE_FILE   "fake-sources.txt"      // number \t when
#define FAKE_MAX    400
#define FAKE_KEEP_S (90L * 24 * 3600)

static struct { unsigned long long id; long when; } fakes[FAKE_MAX];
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

static void load(void) {
  char *t, *line, *ctx = NULL;
  long now = (long)time(NULL);
  if (loaded) return;
  loaded = 1;
  if (!(t = data_read(FAKE_FILE))) return;
  for (line = strtok_r(t, "\n", &ctx); line && nFakes < FAKE_MAX; line = strtok_r(NULL, "\n", &ctx)) {
    unsigned long long id;
    long when;
    if (sscanf(line, "%llx %ld", &id, &when) != 2 || now - when > FAKE_KEEP_S) continue;
    fakes[nFakes].id = id; fakes[nFakes++].when = when;
  }
  free(t);
}
static int has(unsigned long long id) {
  int i;
  for (i = 0; i < nFakes; i++) if (fakes[i].id == id) return 1;
  return 0;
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
  static char t[FAKE_MAX * 32];
  unsigned long long id;
  size_t k = 0;
  int i;
  if (!title || !*title || !s) return;
  id = idOf(title, s);
  pthread_mutex_lock(&lock);
  load();
  if (!has(id)) {
    i = nFakes < FAKE_MAX ? nFakes++ : next;
    if (nFakes == FAKE_MAX) next = (i + 1) % FAKE_MAX;
    fakes[i].id = id; fakes[i].when = (long)time(NULL);
    t[0] = 0;
    for (i = 0; i < nFakes; i++)
      k += (size_t)snprintf(t + k, sizeof t - k, "%016llx\t%ld\n", fakes[i].id, fakes[i].when);
    data_write(FAKE_FILE, t);
  }
  pthread_mutex_unlock(&lock);
}
