// Decoded image subtitles (PGS) indexed by time. Ported from Nuvio Native
// Legacy (iqui27/nuvio-native-legacy, src/imgsub.c, GPL-3.0). See imgsub.h.
#include "imgsub.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FRAMES 512
#define MAX_BYTES (48u << 20)   // a full 1080p PGS frame is ~8 MB; the usual is tens of KB

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static ImgsubFrame *q[MAX_FRAMES];    // sorted by ini
static int nq;
static size_t bytes;
static unsigned nextId;
static double last;                   // last `t` asked for: frames far from it go first

static size_t weightOf(const ImgsubFrame *f) {
  size_t b = sizeof *f;
  int i;
  for (i = 0; i < f->n; i++) b += (size_t)f->obj[i].w * f->obj[i].h * 4;
  return b;
}

static void loose(ImgsubFrame *f) {
  int i;
  if (--f->refs > 0) return;
  for (i = 0; i < PGS_MAX_OBJ; i++) free(f->obj[i].rgba);
  free(f);
}

static void strip(int i) {
  bytes -= weightOf(q[i]);
  loose(q[i]);
  memmove(q + i, q + i + 1, (size_t)(nq - i - 1) * sizeof *q);
  nq--;
}

static double dist(const ImgsubFrame *f) {
  double d = f->ini - last;
  return d < 0 ? -d : d;
}

static unsigned ownerGen;
static double covered;   // the fetched windows cover the file up to here (s)

// `dono` is the subtitle selection that decoded the frame. The newest wins: a
// frame from an older owner (a fetch that finished after the track changed) is
// dropped, and a newer owner evicts the old frames.
void imgsub_by(unsigned owner, double ini, double end_pos, PgsFrame *src) {
  ImgsubFrame *f = src ? calloc(1, sizeof *f) : NULL;
  int i, pos, fits;
  if (!f) return;
  f->ini = ini; f->end_pos = end_pos; f->refs = 1;
  f->screen_w = src->screen_w; f->screen_h = src->screen_h; f->n = src->n;
  memcpy(f->obj, src->obj, sizeof f->obj);   // takes the rgba over; no copy
  memset(src->obj, 0, sizeof src->obj);
  src->n = 0;
  pthread_mutex_lock(&lock);
  if (owner < ownerGen) {
    pthread_mutex_unlock(&lock);
    for (i = 0; i < PGS_MAX_OBJ; i++) free(f->obj[i].rgba);
    free(f);
    return;
  }
  if (owner > ownerGen) { while (nq) strip(nq - 1); ownerGen = owner; covered = 0; }
  f->id = ++nextId;
  for (pos = 0; pos < nq && q[pos]->ini < ini; pos++) {}
  if (pos < nq && q[pos]->ini == ini) strip(pos);   // same frame fetched twice (overlapping windows)
  // Scans up to 512 under the lock: pointers only, the bitmap is already ours.
  while (nq >= MAX_FRAMES || (nq && bytes + weightOf(f) > MAX_BYTES)) {
    int far = 0;
    for (i = 1; i < nq; i++) if (dist(q[i]) > dist(q[far])) far = i;
    if (dist(q[far]) < dist(f)) break;
    strip(far);
  }
  fits = nq < MAX_FRAMES && (nq == 0 || bytes + weightOf(f) <= MAX_BYTES);
  if (fits) {
    for (pos = 0; pos < nq && q[pos]->ini < ini; pos++) {}
    memmove(q + pos + 1, q + pos, (size_t)(nq - pos) * sizeof *q);
    q[pos] = f; nq++;
    bytes += weightOf(f);
  }
  pthread_mutex_unlock(&lock);
  if (!fits) { int k; for (k = 0; k < PGS_MAX_OBJ; k++) free(f->obj[k].rgba); free(f); }
}

void imgsub_cover(unsigned owner, double until) {
  pthread_mutex_lock(&lock);
  if (owner > ownerGen) { while (nq) strip(nq - 1); ownerGen = owner; covered = 0; }
  if (owner == ownerGen && until > covered) covered = until;
  pthread_mutex_unlock(&lock);
}

unsigned imgsub_owner_current(void) {
  unsigned g;
  pthread_mutex_lock(&lock); g = ownerGen; pthread_mutex_unlock(&lock);
  return g;
}

void imgsub_clear(void) {
  pthread_mutex_lock(&lock);
  ownerGen = 0;
  covered = 0;
  while (nq) strip(nq - 1);
  pthread_mutex_unlock(&lock);
}

ImgsubFrame *imgsub_take(double t) {
  ImgsubFrame *f = NULL;
  int i;
  pthread_mutex_lock(&lock);
  last = t;
  for (i = nq - 1; i >= 0 && q[i]->ini > t; i--) {}
  if (i >= 0) {
    ImgsubFrame *c = q[i];
    double end_pos = c->end_pos;
    // n==0 is the "clear" mark: it applies at once. Without its own end, a
    // frame lasts until the next one (or the default).
    // The last known frame stays at least until the end of the fetched
    // windows: no later set inside them means it is still on screen there.
    if (end_pos < 0) end_pos = i + 1 < nq ? q[i + 1]->ini
                     : covered > c->ini + IMGSUB_DUR_DEFAULT ? covered : c->ini + IMGSUB_DUR_DEFAULT;
    if (t < end_pos) { f = c; f->refs++; }
  }
  pthread_mutex_unlock(&lock);
  return f;
}

void imgsub_release(ImgsubFrame *f) {
  if (!f) return;
  pthread_mutex_lock(&lock);
  loose(f);
  pthread_mutex_unlock(&lock);
}
