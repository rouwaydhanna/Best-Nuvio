// Decoded image subtitles (PGS) indexed by time. Ported from Nuvio Native
// Legacy (iqui27/nuvio-native-legacy, src/imgsub.c, GPL-3.0). See imgsub.h.
#include "imgsub.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MAX_QUADROS 512
#define MAX_BYTES (48u << 20)   // a full 1080p PGS frame is ~8 MB; the usual is tens of KB

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static ImgsubQuadro *q[MAX_QUADROS];    // sorted by ini
static int nq;
static size_t bytes;
static unsigned proximoId;
static double ultimo;                   // last `t` asked for: frames far from it go first

static size_t pesoDe(const ImgsubQuadro *f) {
  size_t b = sizeof *f;
  int i;
  for (i = 0; i < f->n; i++) b += (size_t)f->obj[i].w * f->obj[i].h * 4;
  return b;
}

static void solta(ImgsubQuadro *f) {
  int i;
  if (--f->refs > 0) return;
  for (i = 0; i < PGS_MAX_OBJ; i++) free(f->obj[i].rgba);
  free(f);
}

static void tira(int i) {
  bytes -= pesoDe(q[i]);
  solta(q[i]);
  memmove(q + i, q + i + 1, (size_t)(nq - i - 1) * sizeof *q);
  nq--;
}

static double dist(const ImgsubQuadro *f) {
  double d = f->ini - ultimo;
  return d < 0 ? -d : d;
}

static unsigned donoGeracao;
static double coberto;   // the fetched windows cover the file up to here (s)

// `dono` is the subtitle selection that decoded the frame. The newest wins: a
// frame from an older owner (a fetch that finished after the track changed) is
// dropped, and a newer owner evicts the old frames.
void imgsub_por(unsigned dono, double ini, double fim, PgsQuadro *src) {
  ImgsubQuadro *f = src ? calloc(1, sizeof *f) : NULL;
  int i, pos, cabe;
  if (!f) return;
  f->ini = ini; f->fim = fim; f->refs = 1;
  f->tela_w = src->tela_w; f->tela_h = src->tela_h; f->n = src->n;
  memcpy(f->obj, src->obj, sizeof f->obj);   // takes the rgba over; no copy
  memset(src->obj, 0, sizeof src->obj);
  src->n = 0;
  pthread_mutex_lock(&trava);
  if (dono < donoGeracao) {
    pthread_mutex_unlock(&trava);
    for (i = 0; i < PGS_MAX_OBJ; i++) free(f->obj[i].rgba);
    free(f);
    return;
  }
  if (dono > donoGeracao) { while (nq) tira(nq - 1); donoGeracao = dono; coberto = 0; }
  f->id = ++proximoId;
  for (pos = 0; pos < nq && q[pos]->ini < ini; pos++) {}
  if (pos < nq && q[pos]->ini == ini) tira(pos);   // same frame fetched twice (overlapping windows)
  // Scans up to 512 under the lock: pointers only, the bitmap is already ours.
  while (nq >= MAX_QUADROS || (nq && bytes + pesoDe(f) > MAX_BYTES)) {
    int longe = 0;
    for (i = 1; i < nq; i++) if (dist(q[i]) > dist(q[longe])) longe = i;
    if (dist(q[longe]) < dist(f)) break;
    tira(longe);
  }
  cabe = nq < MAX_QUADROS && (nq == 0 || bytes + pesoDe(f) <= MAX_BYTES);
  if (cabe) {
    for (pos = 0; pos < nq && q[pos]->ini < ini; pos++) {}
    memmove(q + pos + 1, q + pos, (size_t)(nq - pos) * sizeof *q);
    q[pos] = f; nq++;
    bytes += pesoDe(f);
  }
  pthread_mutex_unlock(&trava);
  if (!cabe) { int k; for (k = 0; k < PGS_MAX_OBJ; k++) free(f->obj[k].rgba); free(f); }
}

void imgsub_cobrir(unsigned dono, double ate) {
  pthread_mutex_lock(&trava);
  if (dono > donoGeracao) { while (nq) tira(nq - 1); donoGeracao = dono; coberto = 0; }
  if (dono == donoGeracao && ate > coberto) coberto = ate;
  pthread_mutex_unlock(&trava);
}

unsigned imgsub_dono_atual(void) {
  unsigned g;
  pthread_mutex_lock(&trava); g = donoGeracao; pthread_mutex_unlock(&trava);
  return g;
}

void imgsub_limpar(void) {
  pthread_mutex_lock(&trava);
  donoGeracao = 0;
  coberto = 0;
  while (nq) tira(nq - 1);
  pthread_mutex_unlock(&trava);
}

ImgsubQuadro *imgsub_pegar(double t) {
  ImgsubQuadro *f = NULL;
  int i;
  pthread_mutex_lock(&trava);
  ultimo = t;
  for (i = nq - 1; i >= 0 && q[i]->ini > t; i--) {}
  if (i >= 0) {
    ImgsubQuadro *c = q[i];
    double fim = c->fim;
    // n==0 is the "clear" mark: it applies at once. Without its own end, a
    // frame lasts until the next one (or the default).
    // The last known frame stays at least until the end of the fetched
    // windows: no later set inside them means it is still on screen there.
    if (fim < 0) fim = i + 1 < nq ? q[i + 1]->ini
                     : coberto > c->ini + IMGSUB_DUR_PADRAO ? coberto : c->ini + IMGSUB_DUR_PADRAO;
    if (t < fim) { f = c; f->refs++; }
  }
  pthread_mutex_unlock(&trava);
  return f;
}

void imgsub_soltar(ImgsubQuadro *f) {
  if (!f) return;
  pthread_mutex_lock(&trava);
  solta(f);
  pthread_mutex_unlock(&trava);
}
