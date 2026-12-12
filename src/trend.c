#include "trend.h"
#include "data.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#define TD_ROWS 16
#define TD_ITEMS    64

typedef struct {
  char key2[192];
  char since[12];                 // data da lista anterior
  int  n;
  char imdb[TD_ITEMS][24];        // ordem de HOJE
  int  delta[TD_ITEMS];
  char new_one[TD_ITEMS];
  int  hasPrev;
} Queue;

static Queue queues[TD_ROWS];
static int  nQueues;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void today(char *dst, unsigned size) {
  time_t t = time(NULL);
  struct tm *tm = localtime(&t);
  if (tm) strftime(dst, size, "%Y-%m-%d", tm);
  else snprintf(dst, size, "%s", "1970-01-01");
}

// FNV-1a of the key: the file name. The key is up to 192 bytes with ':' and
// '/', which are no good as a name.
static void nameOf(const char *key2, const char *suffix, char *dst, unsigned size) {
  unsigned long h = 2166136261ul;
  const unsigned char *p = (const unsigned char *)key2;
  while (*p) { h ^= *p++; h *= 16777619ul; h &= 0xffffffffUL; }
  snprintf(dst, size, "tendencia/%08lx.%s", h, suffix);
}

// Le "<data>\n<imdb>\n..." em (data, lista). Devolve quantos ids.
static int read_in(const char *name_str, char *data, unsigned sizeData,
               char ids[][24], int max) {
  char *c = data_read(name_str), *p, *q;
  int n = 0;
  data[0] = 0;
  if (!c) return -1;
  p = c;
  q = strchr(p, '\n');
  if (!q) { free(c); return -1; }
  *q = 0;
  snprintf(data, sizeData, "%s", p);
  p = q + 1;
  while (n < max && (q = strchr(p, '\n'))) {
    *q = 0;
    if (p[0]) snprintf(ids[n++], 24, "%s", p);
    p = q + 1;
  }
  free(c);
  return n;
}

static void write_out(const char *name_str, const char *data, char ids[][24], int n) {
  char buf[16 + TD_ITEMS * 24];
  int k, at = 0;
  at += snprintf(buf + at, sizeof buf - at, "%s\n", data);
  for (k = 0; k < n && at < (int)sizeof buf - 26; k++)
    at += snprintf(buf + at, sizeof buf - at, "%s\n", ids[k]);
  data_write_light(name_str, buf);
}

void tend_register(const CatRow *f, const CatItem *items) {
  char nameToday[64], nameAnt[64], day[12];
  char dToday[12], dAnt[12];
  char lToday[TD_ITEMS][24], lAnt[TD_ITEMS][24];
  int nToday, nAnt, k, n;
  Queue queue;
  if (!f || !f->key2[0] || !items || f->n < 1) return;
  { char dir[512];
    if (!data_path(dir, sizeof dir, "tendencia")) return;
    mkdir(dir, 0755); }
  nameOf(f->key2, "hoje", nameToday, sizeof nameToday);
  nameOf(f->key2, "anterior", nameAnt, sizeof nameAnt);
  today(day, sizeof day);

  memset(&queue, 0, sizeof queue);
  snprintf(queue.key2, sizeof queue.key2, "%s", f->key2);
  n = f->n > TD_ITEMS ? TD_ITEMS : f->n;
  for (k = 0; k < n; k++)
    snprintf(queue.imdb[k], sizeof queue.imdb[k], "%s", items[f->ini + k].imdb);
  queue.n = n;

  nToday = read_in(nameToday, dToday, sizeof dToday, lToday, TD_ITEMS);
  nAnt  = read_in(nameAnt,  dAnt,  sizeof dAnt,  lAnt,  TD_ITEMS);
  if (nToday >= 0 && strcmp(dToday, day) != 0) {
    // New day: the "today" list becomes the previous one.
    memcpy(lAnt, lToday, sizeof lAnt); nAnt = nToday;
    snprintf(dAnt, sizeof dAnt, "%s", dToday);
    write_out(nameAnt, dAnt, lAnt, nAnt);
    nToday = -1;
  }
  if (nToday < 0) write_out(nameToday, day, queue.imdb, n);

  if (nAnt > 0) {
    queue.hasPrev = 1;
    snprintf(queue.since, sizeof queue.since, "%s", dAnt);
    for (k = 0; k < n; k++) {
      int j, found = -1;
      for (j = 0; j < nAnt; j++)
        if (!strcmp(lAnt[j], queue.imdb[k])) { found = j; break; }
      if (found < 0) { queue.new_one[k] = 1; queue.delta[k] = 0; }
      else queue.delta[k] = found - k;     // estava em j, agora em k: subiu j-k
    }
  }

  pthread_mutex_lock(&lock);
  for (k = 0; k < nQueues; k++) if (!strcmp(queues[k].key2, f->key2)) break;
  if (k == nQueues) {
    if (nQueues < TD_ROWS) nQueues++;
    else k = 0;                          // no free slot: reuse the first
  }
  queues[k] = queue;
  pthread_mutex_unlock(&lock);
}

static const Queue *find(const char *key2) {
  int k;
  if (!key2) return NULL;
  for (k = 0; k < nQueues; k++) if (!strcmp(queues[k].key2, key2)) return &queues[k];
  return NULL;
}

int tend_delta(const char *key2, const char *imdb, int *delta, int *new_one) {
  const Queue *f;
  int k, ok = 0;
  if (delta) *delta = 0;
  if (new_one) *new_one = 0;
  if (!imdb || !imdb[0]) return 0;
  pthread_mutex_lock(&lock);
  f = find(key2);
  if (f && f->hasPrev) {
    for (k = 0; k < f->n; k++)
      if (!strcmp(f->imdb[k], imdb)) {
        if (delta) *delta = f->delta[k];
        if (new_one)  *new_one  = f->new_one[k];
        ok = 1;
        break;
      }
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

const char *tend_since(const char *key2) {
  static char d[12];
  const Queue *f;
  d[0] = 0;
  pthread_mutex_lock(&lock);
  f = find(key2);
  if (f && f->hasPrev) snprintf(d, sizeof d, "%s", f->since);
  pthread_mutex_unlock(&lock);
  return d;
}
