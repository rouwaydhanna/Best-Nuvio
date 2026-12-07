#include "autosync.h"
#ifndef AUTOSYNC_SO_NUCLEO   /* tests/autosync.sh builds only the pure core */
#include "legenda.h"
#include "video.h"
#include "rede.h"
#include "js.h"
#include "jsw.h"
#include "subtitle_engine.h"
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

// Usual frame-rate mix-ups: a subtitle timed on a 25 fps (PAL) or 24 fps copy
// played against a 23.976 fps video drifts by seconds per minute.
static const double ESCALAS[] = {
  1.0, 25.0 / 23.976, 23.976 / 25.0, 24.0 / 23.976, 23.976 / 24.0, 25.0 / 24.0, 24.0 / 25.0
};
#define N_ESCALAS ((int)(sizeof ESCALAS / sizeof *ESCALAS))

int autosync_mapear(const double *refIni, const double *refFim, int nRef,
                    const double *alvoIni, const double *alvoFim, int nAlvo,
                    AutosyncMapa *m) {
  double r0 = 1e18, r1 = -1e18;
  double *si, *sf;
  AutosyncMapa um = { 1, 0, 0 }, melhor = { 1, 0, 0 };
  if (m) *m = melhor;
  if (nRef < 5 || nAlvo < 5) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < r0) r0 = refIni[i]; if (refFim[i] > r1) r1 = refFim[i]; }
  si = malloc((size_t)nAlvo * sizeof *si);
  sf = malloc((size_t)nAlvo * sizeof *sf);
  if (!si || !sf) { free(si); free(sf); return 0; }
  for (int e = 0; e < N_ESCALAS; e++) {
    int k = 0;
    double conf = 0, d;
    // Only the target lines that can land on the reference's span count, or a
    // short reference window would be diluted by the whole film.
    for (int j = 0; j < nAlvo; j++) {
      double a = alvoIni[j] * ESCALAS[e], b = alvoFim[j] * ESCALAS[e];
      if (b < r0 - AUTOSYNC_ALCANCE - 1 || a > r1 + AUTOSYNC_ALCANCE + 1) continue;
      si[k] = a; sf[k] = b; k++;
    }
    d = autosync_calcular(refIni, refFim, nRef, si, sf, k, &conf);
    if (e == 0) { um.atraso = d; um.confianca = conf; melhor = um; }
    else if (conf > melhor.confianca) { melhor.escala = ESCALAS[e]; melhor.atraso = d; melhor.confianca = conf; }
  }
  free(si); free(sf);
  // Another rate has to beat the plain shift clearly: on a short window a
  // stretch can win by chance by a hair.
  if (melhor.escala != 1.0 && melhor.confianca < um.confianca + 0.1) melhor = um;
  if (m) *m = melhor;
  return melhor.confianca >= AUTOSYNC_CONFIAVEL;
}

#ifndef AUTOSYNC_SO_NUCLEO
// --- background job ---------------------------------------------------------
#define AS_MAX 6000
typedef struct {
  double pos;
  AutosyncRef refs[AUTOSYNC_MAX_REF];
  AutosyncAlvo alvos[AUTOSYNC_MAX_ALVO];
  int nRefs, nAlvos;
  unsigned geracao;
} Job;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int trabalhando, pronto;
static unsigned geracaoAtual;
static AutosyncResultado resultado;

static void terminar(unsigned geracao, const AutosyncResultado *r) {
  pthread_mutex_lock(&mu);
  trabalhando = 0;
  if (geracao == geracaoAtual) { pronto = 1; resultado = *r; }
  pthread_mutex_unlock(&mu);
}

static int cancelado(unsigned geracao) {
  pthread_mutex_lock(&mu);
  int c = geracao != geracaoAtual;
  pthread_mutex_unlock(&mu);
  return c;
}

static int guardarCues(const LegendaCue *cues, int n, double *ini, double *fim) {
  int k = 0;
  for (int i = 0; i < n && k < AS_MAX; i++)
    if (cues[i].fim > cues[i].inicio) { ini[k] = cues[i].inicio; fim[k] = cues[i].fim; k++; }
  return k;
}

// Downloads and parses an addon subtitle. Header lines are "Name: value\n".
static int baixarLegenda(const char *url, const char *cab, double *ini, double *fim) {
  const char *linhas[17];
  char copia[2048], *salva = NULL, *l;
  int nl = 0, n = 0;
  long tam = 0;
  snprintf(copia, sizeof copia, "%s", cab ? cab : "");
  for (l = strtok_r(copia, "\n", &salva); l && nl < 16; l = strtok_r(NULL, "\n", &salva)) linhas[nl++] = l;
  linhas[nl] = NULL;
  RedeControle ctl = { .max_bytes = 8L << 20 };
  RedeMedida medida;
  char *bruto = rede_baixar_bin_medido_controle(url, 25, linhas, &ctl, &tam, &medida);
  if (!bruto || tam <= 0) { free(bruto); return 0; }
  char *texto = legenda_decodificar(bruto, (size_t)tam);
  free(bruto);
  if (texto) {
    LegendaCue *cues = NULL;
    int c = legenda_extrair(texto, &cues);
    n = guardarCues(cues, c, ini, fim);
    free(cues);
    free(texto);
  }
  return n;
}

static int janelaEmbutida(const AutosyncRef *r, double ini, double fimJanela,
                          double *ri, double *rf) {
  Jsw w;
  int status = 0, n = 0;
  char *corpo = NULL;
  jsw_iniciar(&w); jsw_obj_ini(&w);
  jsw_cs(&w, "url", r->url); jsw_ci(&w, "trackOrdinal", r->ordinal);
  if (r->numero > 0) jsw_ci(&w, "trackNumber", r->numero);
  jsw_ci(&w, "startSeconds", (long long)ini);
  jsw_ci(&w, "endSeconds", (long long)fimJanela);
  jsw_chave(&w, "includeAssBody"); jsw_bool(&w, 0);
  subtitle_engine_json_headers(&w, r->cab); jsw_obj_fim(&w);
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
    int c = legenda_extrair(corpo, &cues);
    n = guardarCues(cues, c, ri, rf);
    free(cues);
  }
  free(corpo);
  return n;
}

static void *rodar(void *u) {
  Job *q = u;
  AutosyncResultado res = { 0, -1, 0, 0, 1.0, 0 };
  double *ri = malloc(AS_MAX * sizeof *ri), *rf = malloc(AS_MAX * sizeof *rf);
  double *ai = malloc(AS_MAX * sizeof *ai), *af = malloc(AS_MAX * sizeof *af);
  if (!ri || !rf || !ai || !af) goto fim;
  for (int r = 0; r < q->nRefs && !res.ok && !cancelado(q->geracao); r++) {
    const AutosyncRef *ref = &q->refs[r];
    int nRef;
    if (ref->tipo == AS_REF_EMBUTIDA) {
      double ini = floor(fmax(0, q->pos - 90) / 90.0) * 90.0;
      nRef = janelaEmbutida(ref, ini, ini + 300, ri, rf);
    } else nRef = baixarLegenda(ref->url, ref->cab, ri, rf);
    printf("[autosync] referencia %s: %d falas\n",
           ref->tipo == AS_REF_EMBUTIDA ? "embutida" : "addon", nRef);
    fflush(stdout);
    if (nRef < (ref->tipo == AS_REF_EMBUTIDA ? 5 : 30)) continue;
    for (int a = 0; a < q->nAlvos && !cancelado(q->geracao); a++) {
      const AutosyncAlvo *alvo = &q->alvos[a];
      AutosyncMapa m;
      int nAlvo = alvo->url[0] ? baixarLegenda(alvo->url, alvo->cab, ai, af)
                               : legenda_tempos(-1e9, 1e9, ai, af, AS_MAX);
      int ok = autosync_mapear(ri, rf, nRef, ai, af, nAlvo, &m);
      printf("[autosync] alvo %d (%d falas): escala %.5f atraso %+.2fs confianca %.2f%s\n",
             alvo->indice, nAlvo, m.escala, m.atraso, m.confianca, ok ? " CONFIAVEL" : "");
      fflush(stdout);
      if (ok) {
        res.ok = 1; res.indice = alvo->indice; res.tipoRef = ref->tipo;
        res.atrasoMs = (int)lround(m.atraso * 1000.0);
        res.escala = m.escala; res.confianca = m.confianca;
        break;
      }
    }
  }
fim:
  free(ri); free(rf); free(ai); free(af);
  terminar(q->geracao, &res);
  free(q);
  return NULL;
}

int autosync_iniciar_job(double posSeg, const AutosyncRef *refs, int nRefs,
                         const AutosyncAlvo *alvos, int nAlvos) {
  Job *q;
  pthread_t t;
  AutosyncResultado vazio = { 0, -1, 0, 0, 1.0, 0 };
  if (nRefs <= 0 || nAlvos <= 0) return 0;
  q = calloc(1, sizeof *q);
  if (!q) return 0;
  pthread_mutex_lock(&mu);
  if (trabalhando) { pthread_mutex_unlock(&mu); free(q); return 0; }
  trabalhando = 1; pronto = 0;
  q->geracao = ++geracaoAtual;
  pthread_mutex_unlock(&mu);
  q->pos = posSeg;
  q->nRefs = nRefs > AUTOSYNC_MAX_REF ? AUTOSYNC_MAX_REF : nRefs;
  q->nAlvos = nAlvos > AUTOSYNC_MAX_ALVO ? AUTOSYNC_MAX_ALVO : nAlvos;
  memcpy(q->refs, refs, (size_t)q->nRefs * sizeof *refs);
  memcpy(q->alvos, alvos, (size_t)q->nAlvos * sizeof *alvos);
  if (pthread_create(&t, NULL, rodar, q)) { unsigned g = q->geracao; free(q); terminar(g, &vazio); return 0; }
  pthread_detach(t);
  return 1;
}

int autosync_trabalhando(void) { pthread_mutex_lock(&mu); int v = trabalhando; pthread_mutex_unlock(&mu); return v; }

void autosync_cancelar(void) {
  pthread_mutex_lock(&mu);
  geracaoAtual++; pronto = 0;
  pthread_mutex_unlock(&mu);
}

int autosync_resultado(AutosyncResultado *r) {
  int v;
  pthread_mutex_lock(&mu);
  v = pronto; pronto = 0;
  if (v && r) *r = resultado;
  pthread_mutex_unlock(&mu);
  return v;
}
#endif
