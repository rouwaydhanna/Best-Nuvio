#include "osdbhash.h"
#ifndef OSDB_SO_CORE
#include "net.h"
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long sum(const unsigned char *p, size_t n) {
  unsigned long long s = 0;
  for (size_t i = 0; i + 8 <= n; i += 8) {
    unsigned long long w = 0;
    for (int k = 7; k >= 0; k--) w = (w << 8) | p[i + (size_t)k];
    s += w;
  }
  return s;
}

void osdb_hash(const unsigned char *ini, size_t nIni, const unsigned char *end_pos, size_t nEnd,
               unsigned long long size2, char out[17]) {
  unsigned long long h = size2 + sum(ini, nIni) + sum(end_pos, nEnd);
  snprintf(out, 17, "%016llx", h);
}

#ifndef OSDB_SO_CORE
typedef struct { char url[4096], cab[1024]; unsigned gen; } Request;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned genCurrent;
static int state;   // 0 idle/running, 1 done, -1 failed
static char result[17];
static unsigned long long resultSize;

static void *run(void *u) {
  Request *q = u;
  const char *lines[17];
  char copy[1024], *saves = NULL, *l, hash[17] = "";
  int nl = 0, ok = 0;
  long nIni = 0, nEnd = 0;
  long long total = -1, total2 = -1;
  unsigned char *ini = NULL, *end_pos = NULL;
  snprintf(copy, sizeof copy, "%s", q->cab);
  for (l = strtok_r(copy, "\n", &saves); l && nl < 16; l = strtok_r(NULL, "\n", &saves)) lines[nl++] = l;
  lines[nl] = NULL;
  ini = (unsigned char *)net_download_track_total(q->url, 12, lines, "bytes=0-65535", &nIni, &total);
  // The tail by suffix range: no 64-bit offset arithmetic in a 32-bit long.
  if (ini && total >= OSDB_BLOCK * 2)
    end_pos = (unsigned char *)net_download_track_total(q->url, 12, lines, "bytes=-65536", &nEnd, &total2);
  if (ini && end_pos && nIni == OSDB_BLOCK && nEnd == OSDB_BLOCK && (total2 < 0 || total2 == total)) {
    osdb_hash(ini, (size_t)nIni, end_pos, (size_t)nEnd, (unsigned long long)total, hash);
    ok = 1;
  }
  printf("[osdbhash] %s (%lld bytes)\n", ok ? hash : "failed", total);
  fflush(stdout);
  free(ini); free(end_pos);
  pthread_mutex_lock(&mu);
  if (q->gen == genCurrent) {
    state = ok ? 1 : -1;
    if (ok) { memcpy(result, hash, sizeof result); resultSize = (unsigned long long)total; }
  }
  pthread_mutex_unlock(&mu);
  free(q);
  return NULL;
}

void osdb_hash_start(const char *url, const char *cab) {
  Request *q = calloc(1, sizeof *q);
  pthread_t t;
  if (!q) return;
  snprintf(q->url, sizeof q->url, "%s", url ? url : "");
  snprintf(q->cab, sizeof q->cab, "%s", cab ? cab : "");
  pthread_mutex_lock(&mu);
  q->gen = ++genCurrent;
  state = 0;
  pthread_mutex_unlock(&mu);
  if (pthread_create(&t, NULL, run, q)) {
    pthread_mutex_lock(&mu); state = -1; pthread_mutex_unlock(&mu);
    free(q);
    return;
  }
  pthread_detach(t);
}

int osdb_hash_ready(char out[17], unsigned long long *size2) {
  int e;
  pthread_mutex_lock(&mu);
  e = state;
  if (e == 1) { if (out) memcpy(out, result, 17); if (size2) *size2 = resultSize; }
  pthread_mutex_unlock(&mu);
  return e;
}
#endif
