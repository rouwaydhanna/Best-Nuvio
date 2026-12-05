#include "autosync.h"
#ifndef AUTOSYNC_SO_NUCLEO   /* tests/autosync.sh builds only the pure core */
#include "legenda.h"
#include "video.h"
#include "rede.h"
#include "js.h"
#include "jsw.h"
#endif
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmpLong(const void *a, const void *b) {
  long x = *(const long *)a, y = *(const long *)b;
  return (x > y) - (x < y);
}

double autosync_calcular(const double *refIni, const double *refFim, int nRef,
                         const double *alvoIni, const double *alvoFim, int nAlvo,
                         double *confianca) {
  double t0 = 1e18, t1 = -1e18, totalAlvo = 0;
  int nb, nPassos = (int)(2 * AUTOSYNC_ALCANCE / AUTOSYNC_PASSO) + 1;
  double melhor = 0, melhorScore = -1;
  if (confianca) *confianca = 0;
  if (nRef < 5 || nAlvo < 5) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < t0) t0 = refIni[i]; if (refFim[i] > t1) t1 = refFim[i]; }
  t0 -= AUTOSYNC_ALCANCE + 1; t1 += AUTOSYNC_ALCANCE + 1;
  nb = (int)((t1 - t0) / AUTOSYNC_PASSO) + 2;
  if (nb <= 0 || nb > 2000000) return 0;
  // Prefix sum of "some reference cue is on screen" per bin.
  int *pre = calloc((size_t)nb + 1, sizeof *pre);
  unsigned char *occ = calloc((size_t)nb, 1);
  if (!pre || !occ) { free(pre); free(occ); return 0; }
  for (int i = 0; i < nRef; i++) {
    int a = (int)((refIni[i] - t0) / AUTOSYNC_PASSO), b = (int)((refFim[i] - t0) / AUTOSYNC_PASSO);
    if (a < 0) a = 0;
    if (b > nb) b = nb;
    for (int k = a; k < b; k++) occ[k] = 1;
  }
  for (int k = 0; k < nb; k++) pre[k + 1] = pre[k] + occ[k];
  for (int j = 0; j < nAlvo; j++) totalAlvo += alvoFim[j] - alvoIni[j];
  long *scores = malloc((size_t)nPassos * sizeof *scores);
  if (!scores) { free(pre); free(occ); return 0; }
  for (int p = 0; p < nPassos; p++) {
    double d = -AUTOSYNC_ALCANCE + p * AUTOSYNC_PASSO;
    long score = 0;
    for (int j = 0; j < nAlvo; j++) {
      int a = (int)((alvoIni[j] + d - t0) / AUTOSYNC_PASSO), b = (int)((alvoFim[j] + d - t0) / AUTOSYNC_PASSO);
      if (a < 0) a = 0;
      if (b > nb) b = nb;
      if (b > a) score += pre[b] - pre[a];
    }
    scores[p] = score;
    // Ties go to the smallest correction.
    if (score > melhorScore || (score == melhorScore && fabs(d) < fabs(melhor))) {
      melhorScore = (double)score; melhor = d;
    }
  }
  free(pre); free(occ);
  // CONFIDENCE AGAINST CHANCE: any offset overlaps some speech just because
  // speech is on screen a good part of the time. The median offset measures
  // that chance level; confidence is how far the best one rises above it,
  // toward a perfect overlap.
  qsort(scores, (size_t)nPassos, sizeof *scores, cmpLong);
  { double mediana = (double)scores[nPassos / 2], total = totalAlvo / AUTOSYNC_PASSO;
    if (confianca && total > mediana) *confianca = (melhorScore - mediana) / (total - mediana);
    if (confianca && *confianca < 0) *confianca = 0; }
  free(scores);
  return melhor;
}

#ifndef AUTOSYNC_SO_NUCLEO
// --- background run ---------------------------------------------------------
#define AS_MAX 4000
typedef struct { char url[4096]; int ordinal; double ini, fim; } Pedido;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int trabalhando, pronto, resultadoOk, resultadoMs;

static int ordinalTexto(void) {
  for (int i = 0; i < video_n_legenda(); i++) {
    const VideoFaixa *f = video_legenda(i);
    if (f && !strncmp(f->codec, "S_TEXT/", 7)) return video_legenda_ordinal_mkv(i);
  }
  return -1;
}

static void terminar(int ok, int ms) {
  pthread_mutex_lock(&mu);
  trabalhando = 0; pronto = 1; resultadoOk = ok; resultadoMs = ms;
  pthread_mutex_unlock(&mu);
}

static void *rodar(void *u) {
  Pedido *q = u;
  Jsw w;
  int status = 0, nRef = 0, nAlvo = 0, ok = 0, ms = 0;
  double *ri = malloc(AS_MAX * sizeof *ri), *rf = malloc(AS_MAX * sizeof *rf);
  double *ai = malloc(AS_MAX * sizeof *ai), *af = malloc(AS_MAX * sizeof *af);
  char *corpo = NULL;
  if (!ri || !rf || !ai || !af) goto fim;
  jsw_iniciar(&w); jsw_obj_ini(&w);
  jsw_cs(&w, "url", q->url); jsw_ci(&w, "trackOrdinal", q->ordinal);
  jsw_ci(&w, "startSeconds", (long long)q->ini);
  jsw_ci(&w, "endSeconds", (long long)q->fim);
  jsw_chave(&w, "includeAssBody"); jsw_bool(&w, 0); jsw_obj_fim(&w);
  { const char *endpoint = getenv("NUVIO_SUBTITLE_SERVICE_URL");
    if (!endpoint || !*endpoint) endpoint = "http://127.0.0.1:2742/subtitles/window";
    char *resp = rede_postar_st(endpoint, 90, NULL, jsw_texto_final(&w), &status);
    jsw_livre(&w);
    if (resp && status == 200) {
      size_t cap = 4u << 20;
      corpo = calloc(1, cap + 1);
      if (corpo) js_texto_linhas(resp, js_fim(resp), "body", corpo, cap + 1);
    }
    free(resp); }
  if (corpo && corpo[0]) {
    LegendaCue *cues = NULL;
    int n = legenda_extrair(corpo, &cues);
    for (int i = 0; i < n && nRef < AS_MAX; i++)
      if (cues[i].fim > cues[i].inicio) { ri[nRef] = cues[i].inicio; rf[nRef] = cues[i].fim; nRef++; }
    free(cues);
  }
  nAlvo = legenda_tempos(q->ini - AUTOSYNC_ALCANCE, q->fim + AUTOSYNC_ALCANCE, ai, af, AS_MAX);
  { double conf = 0, d = autosync_calcular(ri, rf, nRef, ai, af, nAlvo, &conf);
    printf("[autosync] ref=%d alvo=%d atraso=%+.2fs confianca=%.2f (HTTP %d)\n", nRef, nAlvo, d, conf, status);
    fflush(stdout);
    if (conf >= 0.5) { ok = 1; ms = (int)lround(d * 1000.0); } }
fim:
  free(corpo); free(ri); free(rf); free(ai); free(af); free(q);
  terminar(ok, ms);
  return NULL;
}

int autosync_iniciar(double posSeg) {
  Pedido *q;
  pthread_t t;
  int ordinal = ordinalTexto();
  if (ordinal < 0 || !video_url_atual() || !video_url_atual()[0]) return 0;
  pthread_mutex_lock(&mu);
  if (trabalhando) { pthread_mutex_unlock(&mu); return 0; }
  trabalhando = 1; pronto = 0;
  pthread_mutex_unlock(&mu);
  q = calloc(1, sizeof *q);
  if (!q) { terminar(0, 0); return 0; }
  snprintf(q->url, sizeof q->url, "%s", video_url_atual());
  q->ordinal = ordinal;
  q->ini = floor(fmax(0, posSeg - 90) / 90.0) * 90.0;
  q->fim = q->ini + 300;
  if (pthread_create(&t, NULL, rodar, q)) { free(q); terminar(0, 0); return 0; }
  pthread_detach(t);
  return 1;
}

int autosync_trabalhando(void) { pthread_mutex_lock(&mu); int v = trabalhando; pthread_mutex_unlock(&mu); return v; }

int autosync_resultado(int *atrasoMs, int *ok) {
  int v;
  pthread_mutex_lock(&mu);
  v = pronto; pronto = 0;
  if (v) { if (atrasoMs) *atrasoMs = resultadoMs; if (ok) *ok = resultadoOk; }
  pthread_mutex_unlock(&mu);
  return v;
}
#endif
