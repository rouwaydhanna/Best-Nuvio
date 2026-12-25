#include "cw_order.h"
#include "progress.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>

int cwo_future(const CwoItem *it, long long nowMs) {
  return it && it->aFollow && it->premiereMs != CWO_NO_DATA && it->premiereMs > nowMs;
}

int cwo_same_release(long long watched, long long next) {
  return watched > 0 && watched != CWO_NO_DATA && next >= watched && next - watched <= 3LL * 3600 * 1000;
}

int cwo_sort(const CwoItem *v, int n, int mode, long long nowMs, int *perm) {
  int i, k, w = 0, main_;
  if (!v || !perm || n <= 0) return 0;
  for (i = 0; i < n; i++) perm[i] = i;
  if (mode != CWO_STREAMING && mode != CWO_SPLIT) return n;
  // Stable partition: released ones in arrival order (the instant's), upcoming
  // after. The full list must not be truncated by the sort.
  { int *fut=malloc((size_t)n*sizeof *fut), nf = 0;
    if(!fut)return n;
    for (i = 0; i < n; i++) {
      if (cwo_future(&v[i], nowMs)) fut[nf++] = i;
      else perm[w++] = i;
    }
    main_ = w;
    // Stable insertion by premiere, nearest first.
    for (i = 1; i < nf; i++) {
      int t = fut[i];
      for (k = i - 1; k >= 0 && v[fut[k]].premiereMs > v[t].premiereMs; k--) fut[k + 1] = fut[k];
      fut[k + 1] = t;
    }
    for (i = 0; i < nf; i++) perm[w++] = fut[i]; free(fut); }
  return main_;
}

void cwo_cut(int main_, int nFut, int max, int *nMain, int *nFuture) {
  int fallback, mp, mf;
  if (main_ < 0) main_ = 0;
  if (nFut < 0) nFut = 0;
  if (max < 0) max = 0;
  fallback = max / 3 > 0 ? max / 3 : 1;
  if (fallback > nFut) fallback = nFut;
  if (fallback > max) fallback = max;
  mp = main_ < max - fallback ? main_ : max - fallback;
  mf = nFut < max - mp ? nFut : max - mp;
  if (nMain) *nMain = mp;
  if (nFuture) *nFuture = mf;
}

// --- Premiere dates ----------------------------------------------------------
// The round may contain the account's whole history and both providers. When
// full, the oldest is overwritten in a ring.
#define CWO_EST_MAX (PROG_MAX+128)
static struct { char id[64]; long long ms; } est[CWO_EST_MAX];
static int nEst, nextEst;
static pthread_mutex_t estLock = PTHREAD_MUTEX_INITIALIZER;

void cwo_mark_premiere(const char *id, long long ms) {
  int i;
  if (!id || !id[0]) return;
  pthread_mutex_lock(&estLock);
  for (i = 0; i < nEst; i++)
    if (!strcmp(est[i].id, id)) { est[i].ms = ms; pthread_mutex_unlock(&estLock); return; }
  i = nEst < CWO_EST_MAX ? nEst++ : nextEst;
  nextEst = (i + 1) % CWO_EST_MAX;
  snprintf(est[i].id, sizeof est[i].id, "%s", id);
  est[i].ms = ms;
  pthread_mutex_unlock(&estLock);
}

long long cwo_premiere(const char *id) {
  long long ms = CWO_NO_DATA;
  int i;
  if (!id || !id[0]) return ms;
  pthread_mutex_lock(&estLock);
  for (i = 0; i < nEst; i++)
    if (!strcmp(est[i].id, id)) { ms = est[i].ms; break; }
  pthread_mutex_unlock(&estLock);
  return ms;
}

// --- Fileira de futuros ------------------------------------------------------
#define CWO_FUT_MAX (PROG_MAX+128)
static char fut[CWO_FUT_MAX][64];
static int nFut;
static pthread_mutex_t futLock = PTHREAD_MUTEX_INITIALIZER;

static unsigned futRev;

void cwo_publish_future(const char *const *ids, int n) {
  static char new_one[CWO_FUT_MAX][64];
  int i, nNew = 0;
  for (i = 0; ids && i < n && nNew < CWO_FUT_MAX; i++)
    if (ids[i] && ids[i][0]) snprintf(new_one[nNew++], sizeof new_one[0], "%s", ids[i]);
  pthread_mutex_lock(&futLock);
  if (nNew != nFut || memcmp(new_one, fut, sizeof fut[0] * (size_t)nNew)) {
    memcpy(fut, new_one, sizeof fut[0] * (size_t)nNew);
    nFut = nNew;
    futRev++;
  }
  pthread_mutex_unlock(&futLock);
}

unsigned cwo_revision(void) {
  unsigned r;
  pthread_mutex_lock(&futLock);
  r = futRev;
  pthread_mutex_unlock(&futLock);
  return r;
}

int cwo_e_future(const char *id) {
  int i, yes = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&futLock);
  for (i = 0; i < nFut && !yes; i++) yes = !strcmp(fut[i], id);
  pthread_mutex_unlock(&futLock);
  return yes;
}

// --- Premiere label ----------------------------------------------------------
int cwo_data_short(long long premiereMs, long long nowMs, int english, int upper,
                   char *dst, size_t cap) {
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  struct tm e, a;
  time_t te, ta;
  char month[4];
  size_t i;
  if (!dst || cap < 1) return 0;
  dst[0] = 0;
  if (premiereMs == CWO_NO_DATA) return 0;
  // By the UTC calendar, like Cinemeta's `released` (see schedule.h, point
  // 3): a TV's time zone isn't always right, and with it the premiere would
  // shift a day from device to device.
  te = (time_t)(premiereMs / 1000LL);
  ta = (time_t)(nowMs / 1000LL);
  if (!gmtime_r(&te, &e) || !gmtime_r(&ta, &a)) return 0;
  if (e.tm_mon < 0 || e.tm_mon > 11) return 0;
  snprintf(month, sizeof month, "%s", english ? EN[e.tm_mon] : PT[e.tm_mon]);
  if (upper)
    for (i = 0; month[i]; i++) if (month[i] >= 'a' && month[i] <= 'z') month[i] = (char)(month[i] - 32);
  // The year only when it's not the current one, like news.c's short dates.
  if (e.tm_year != a.tm_year) {
    if (english) snprintf(dst, cap, "%s %d, %d", month, e.tm_mday, e.tm_year + 1900);
    else        snprintf(dst, cap, "%d %s %d", e.tm_mday, month, e.tm_year + 1900);
  } else {
    if (english) snprintf(dst, cap, "%s %d", month, e.tm_mday);
    else        snprintf(dst, cap, "%d %s", e.tm_mday, month);
  }
  return 1;
}
