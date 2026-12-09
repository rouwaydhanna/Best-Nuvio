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

// --- pieces -------------------------------------------------------------------
double autosync_pecas_midia(const AutosyncPecas *p, double t) {
  double u = t * p->escala;
  for (int j = p->n - 1; j >= 0; j--)
    if (u + p->extra[j] >= p->inicio[j]) return u + p->extra[j] + p->atraso;
  return u + p->atraso;
}

double autosync_pecas_arquivo(const AutosyncPecas *p, double m) {
  double u = m - p->atraso;
  for (int j = p->n - 1; j >= 0; j--)
    if (u >= p->inicio[j]) return (u - p->extra[j]) / p->escala;
  return u / p->escala;
}

typedef struct { double ini, fim, off; int i; } PcCue;
static int cmpPc(const void *a, const void *b) {
  double x = ((const PcCue *)a)->ini, y = ((const PcCue *)b)->ini;
  return (x > y) - (x < y);
}

static double pcScore(const int *pre, int nb, double t0, const PcCue *cu, int desloc) {
  int a = (int)((cu->ini - t0) / 0.05) + desloc, b = (int)((cu->fim - t0) / 0.05) + desloc;
  if (a < 0) a = 0;
  if (b > nb) b = nb;
  return b > a ? (double)(pre[b] - pre[a]) : 0.0;
}

#define PC_PASSO 0.1                 // s between candidate offsets
#define PC_BIN   0.05                // s per occupancy bin
#define PC_MAX_DP 3000               // target lines the DP may hold
int autosync_pecas(const double *refIni, const double *refFim, int nRef,
                   const double *alvoIni, const double *alvoFim, int nAlvo,
                   double fixoAte, AutosyncPecas *p) {
  const int K = (int)(2 * AUTOSYNC_PECA_ALCANCE / PC_PASSO) + 1, c = K / 2, PB = (int)lround(PC_PASSO / PC_BIN);
  const double custo = AUTOSYNC_PECA_CUSTO / PC_BIN, NEG = -1e300;
  double r0 = 1e18, r1 = -1e18, t0, total = 0, sSplit = 0, mediana, conf, base;
  int nb, lo = -1, hi = -1, nDp, ok = 0, ret = 0;
  PcCue *cs = NULL;
  int *pre = NULL, *dk = NULL;
  unsigned short *de = NULL;
  double *dp = NULL, *nv = NULL, *pm = NULL, *constante = NULL;
  int *pmArg = NULL;
  if (!p || nRef < 5 || nAlvo < 5 || !(p->escala > 0)) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < r0) r0 = refIni[i]; if (refFim[i] > r1) r1 = refFim[i]; }
  cs = malloc((size_t)nAlvo * sizeof *cs);
  if (!cs) return 0;
  for (int i = 0; i < nAlvo; i++) {
    double m = autosync_pecas_midia(p, alvoIni[i]);
    cs[i].off = m - alvoIni[i] * p->escala;
    cs[i].ini = m; cs[i].fim = alvoFim[i] * p->escala + cs[i].off; cs[i].i = i;
  }
  qsort(cs, (size_t)nAlvo, sizeof *cs, cmpPc);
  // DP region: the lines that some candidate offset can put on the reference.
  for (int i = 0; i < nAlvo; i++)
    if (cs[i].fim >= r0 - AUTOSYNC_PECA_ALCANCE && cs[i].ini <= r1 + AUTOSYNC_PECA_ALCANCE) {
      if (lo < 0) lo = i;
      hi = i;
    }
  if (lo < 0 || (nDp = hi - lo + 1) < 5 || nDp > PC_MAX_DP) goto fim;
  t0 = r0 - AUTOSYNC_PECA_ALCANCE - 2;
  nb = (int)((r1 + AUTOSYNC_PECA_ALCANCE + 2 - t0) / PC_BIN) + 2;
  if (nb <= 0 || nb > 4000000) goto fim;
  pre = calloc((size_t)nb + 1, sizeof *pre);
  dk = malloc((size_t)nAlvo * sizeof *dk);
  de = malloc((size_t)nDp * (size_t)K * sizeof *de);
  dp = malloc((size_t)K * sizeof *dp); nv = malloc((size_t)K * sizeof *nv);
  pm = malloc((size_t)K * sizeof *pm); pmArg = malloc((size_t)K * sizeof *pmArg);
  constante = calloc((size_t)K, sizeof *constante);
  if (!pre || !dk || !de || !dp || !nv || !pm || !pmArg || !constante) goto fim;
  { unsigned char *occ = calloc((size_t)nb, 1);
    if (!occ) goto fim;
    for (int i = 0; i < nRef; i++) {
      int a = (int)((refIni[i] - t0) / PC_BIN), b = (int)((refFim[i] - t0) / PC_BIN);
      if (a < 0) a = 0;
      if (b > nb) b = nb;
      for (int k = a; k < b; k++) occ[k] = 1;
    }
    for (int k = 0; k < nb; k++) pre[k + 1] = pre[k] + occ[k];
    free(occ); }
#define PC_SCORE(cu, k) pcScore(pre, nb, t0, (cu), ((k) - c) * PB)
  for (int i = lo; i <= hi; i++) {
    const PcCue *cu = &cs[i];
    int fixo = cu->fim < fixoAte;
    if (cu->fim >= r0 && cu->ini <= r1) total += (cu->fim - cu->ini) / PC_BIN;
    for (int k = 0; k < K; k++) constante[k] += PC_SCORE(cu, k);
    if (i == lo) {
      for (int k = 0; k < K; k++)
        dp[k] = fixo && k != c ? NEG : PC_SCORE(cu, k) - (k == c ? 0 : custo);
      for (int k = 0; k < K; k++) de[k] = (unsigned short)k;
      continue;
    }
    { double g = cu->ini - cs[i - 1].fim;
      int gk = g > 0 ? (int)(g / PC_PASSO) : 0;
      pm[0] = dp[0]; pmArg[0] = 0;
      for (int k = 1; k < K; k++) {
        if (dp[k] > pm[k - 1]) { pm[k] = dp[k]; pmArg[k] = k; }
        else { pm[k] = pm[k - 1]; pmArg[k] = pmArg[k - 1]; }
      }
      for (int k = 0; k < K; k++) {
        int lim = k + gk < K ? k + gk : K - 1;
        double fica = dp[k], troca = pm[lim] - custo;
        unsigned short *orig = &de[(size_t)(i - lo) * K + k];
        if (fixo && k != c) { nv[k] = NEG; *orig = (unsigned short)k; continue; }
        // Ties stay in the same piece.
        if (fica >= troca) { nv[k] = fica; *orig = (unsigned short)k; }
        else { nv[k] = troca; *orig = (unsigned short)pmArg[lim]; }
        if (nv[k] > NEG / 2) nv[k] += PC_SCORE(cu, k);
      }
      memcpy(dp, nv, (size_t)K * sizeof *dp); }
  }
#undef PC_SCORE
  { int k = c;
    for (int j = 0; j < K; j++) if (dp[j] > dp[k]) k = j;
    for (int i = hi; i >= lo; i--) {
      dk[i] = k;
      k = de[(size_t)(i - lo) * K + k];
    } }
  // Lines outside the region follow their nearest neighbour inside it,
  // except checked lines, which never move.
  for (int i = 0; i < lo; i++) dk[i] = cs[i].fim < fixoAte ? c : dk[lo];
  for (int i = hi + 1; i < nAlvo; i++) dk[i] = dk[hi];
  for (int i = lo; i <= hi; i++) {
    const PcCue *cu = &cs[i];
    int a = (int)((cu->ini - t0) / PC_BIN) + (dk[i] - c) * PB, b = (int)((cu->fim - t0) / PC_BIN) + (dk[i] - c) * PB;
    if (a < 0) a = 0;
    if (b > nb) b = nb;
    if (b > a) sSplit += pre[b] - pre[a];
  }
  { double *ord = malloc((size_t)K * sizeof *ord);
    if (!ord) goto fim;
    memcpy(ord, constante, (size_t)K * sizeof *ord);
    for (int a = 1; a < K; a++) { double v = ord[a]; int b = a - 1;   // small K: insertion is fine
      while (b >= 0 && ord[b] > v) { ord[b + 1] = ord[b]; b--; } ord[b + 1] = v; }
    mediana = ord[K / 2];
    free(ord); }
  if (total <= mediana + 1) goto fim;
  conf = (sSplit - mediana) / (total - mediana);
  if (conf < 0) conf = 0;
  if (conf > 1) conf = 1;
  // Runs of equal final offset become the pieces.
  { AutosyncPecas q = *p;
    double antes = 0;
    base = cs[0].off + (dk[0] - c) * PC_PASSO;
    q.atraso = base; q.n = 0; q.confianca = conf;
    for (int i = 0; i < nAlvo; i++) {
      double o = cs[i].off + (dk[i] - c) * PC_PASSO;
      if (i > 0 && fabs(o - antes) > 1e-6) {
        double fimAnt = cs[i - 1].fim + (dk[i - 1] - c) * PC_PASSO, iniNovo = cs[i].ini + (dk[i] - c) * PC_PASSO;
        if (q.n == AUTOSYNC_MAX_PECAS) goto fim;
        q.inicio[q.n] = (fimAnt + iniNovo) * .5 - base;
        q.extra[q.n] = o - base;
        q.n++;
      }
      antes = o;
    }
    *p = q;
    ok = 1; }
  ret = ok && conf >= AUTOSYNC_CONFIAVEL;
fim:
  free(cs); free(pre); free(dk); free(de); free(dp); free(nv); free(pm); free(pmArg); free(constante);
  if (p && !ok) p->confianca = 0;
  return ret;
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
  int conferencia;        // follow-up check (autosync_iniciar_conferencia)
  AutosyncPecas atual;
  double fixoAte;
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

// Plain map first; then pieces, which win only when they explain clearly more.
static int alinhar(const double *ri, const double *rf, int nRef, const double *ai, const double *af,
                   int nAlvo, AutosyncPecas *saida) {
  AutosyncMapa m;
  AutosyncPecas pc;
  int ok = autosync_mapear(ri, rf, nRef, ai, af, nAlvo, &m);
  memset(saida, 0, sizeof *saida);
  saida->escala = m.escala; saida->atraso = m.atraso; saida->confianca = ok ? m.confianca : 0;
  pc = *saida; pc.confianca = 0;
  if (autosync_pecas(ri, rf, nRef, ai, af, nAlvo, -1e18, &pc) && pc.confianca >= m.confianca + 0.05) {
    *saida = pc;
    ok = 1;
  }
  printf("[autosync]   plano: escala %.5f atraso %+.2fs conf %.2f | pecas: %d, atraso %+.2fs conf %.2f\n",
         m.escala, m.atraso, m.confianca, pc.n, pc.atraso, pc.confianca);
  return ok;
}

static void preencher(AutosyncResultado *res, int indice, int tipo, const AutosyncPecas *pc) {
  res->ok = 1; res->indice = indice; res->tipoRef = tipo;
  res->pecas = *pc;
  res->atrasoMs = (int)lround(pc->atraso * 1000.0);
  res->pecas.atraso = res->atrasoMs / 1000.0;
  res->escala = pc->escala; res->confianca = pc->confianca;
}

// CONSENSUS: each other subtitle, as a reference, maps the one on screen. Maps
// that agree (same scale, delay within 0.2 s, no pieces) are votes; the one on
// screen votes for "no change". The largest group wins if it has 2+ votes and
// beats "no change".
static void consenso(Job *q, AutosyncResultado *res, double *ri, double *rf, double *ai, double *af) {
  AutosyncMapa votos[AUTOSYNC_MAX_REF + AUTOSYNC_MAX_ALVO];
  int nv = 0, nAlvo = legenda_tempos(-1e9, 1e9, ai, af, AS_MAX);
  if (nAlvo < 30) return;
  for (int r = 0; r < q->nRefs && !cancelado(q->geracao); r++) {
    AutosyncMapa m;
    int nRef = baixarLegenda(q->refs[r].url, q->refs[r].cab, ri, rf);
    if (nRef < 30) continue;
    if (autosync_mapear(ri, rf, nRef, ai, af, nAlvo, &m)) votos[nv++] = m;
    printf("[autosync] consenso %d (%d falas): escala %.5f atraso %+.2fs conf %.2f\n",
           r, nRef, m.escala, m.atraso, m.confianca);
    fflush(stdout);
  }
  { int melhor = -1, melhorN = 0, zero = 1;
    for (int a = 0; a < nv; a++) {
      int k = 0;
      if (votos[a].escala == 1.0 && fabs(votos[a].atraso) <= 0.2) { zero++; continue; }
      for (int b = 0; b < nv; b++)
        if (votos[b].escala == votos[a].escala && fabs(votos[b].atraso - votos[a].atraso) <= 0.2) k++;
      if (k > melhorN) { melhorN = k; melhor = a; }
    }
    if (melhor >= 0 && melhorN >= 2 && melhorN > zero) {
      // Median delay of the group.
      double ds[AUTOSYNC_MAX_REF + AUTOSYNC_MAX_ALVO], conf = 0;
      int k = 0;
      AutosyncPecas pc;
      for (int b = 0; b < nv; b++)
        if (votos[b].escala == votos[melhor].escala && fabs(votos[b].atraso - votos[melhor].atraso) <= 0.2) {
          ds[k++] = votos[b].atraso;
          if (votos[b].confianca > conf) conf = votos[b].confianca;
        }
      for (int a = 1; a < k; a++) { double v = ds[a]; int b = a - 1; while (b >= 0 && ds[b] > v) { ds[b + 1] = ds[b]; b--; } ds[b + 1] = v; }
      memset(&pc, 0, sizeof pc);
      pc.escala = votos[melhor].escala; pc.atraso = ds[k / 2]; pc.confianca = conf;
      preencher(res, q->alvos[0].indice, AS_REF_CONSENSO, &pc);
      res->votos = melhorN;
    }
    printf("[autosync] consenso: %d voto(s) validos, grupo %d, sem mudanca %d%s\n",
           nv, melhorN, zero, res->ok ? " -> aplicado" : "");
    fflush(stdout); }
}

static void *rodar(void *u) {
  Job *q = u;
  AutosyncResultado res;
  double *ri = malloc(AS_MAX * sizeof *ri), *rf = malloc(AS_MAX * sizeof *rf);
  double *ai = malloc(AS_MAX * sizeof *ai), *af = malloc(AS_MAX * sizeof *af);
  memset(&res, 0, sizeof res);
  res.indice = -1; res.escala = 1.0; res.pecas.escala = 1.0;
  if (!ri || !rf || !ai || !af) goto fim;
  if (q->conferencia) {
    res.conferencia = 1;
    // Follow-up: only the subtitle on screen, under its current map.
    double ini = floor(fmax(0, q->pos - 90) / 90.0) * 90.0;
    int nRef = janelaEmbutida(&q->refs[0], ini, ini + 300, ri, rf);
    int nAlvo = legenda_tempos(-1e9, 1e9, ai, af, AS_MAX);
    AutosyncPecas pc = q->atual;
    int ok = nRef >= 5 && autosync_pecas(ri, rf, nRef, ai, af, nAlvo, q->fixoAte, &pc);
    printf("[autosync] conferencia aos %.0fs: %d falas, %d pecas, atraso %+.2fs conf %.2f%s\n",
           q->pos, nRef, pc.n, pc.atraso, pc.confianca, ok ? " CONFIAVEL" : "");
    fflush(stdout);
    if (ok) {
      preencher(&res, q->alvos[0].indice, AS_REF_EMBUTIDA, &pc);
      res.conferidoAte = ini + 300;
    }
    goto fim;
  }
  if (q->refs[0].tipo == AS_REF_CONSENSO) { consenso(q, &res, ri, rf, ai, af); goto fim; }
  for (int r = 0; r < q->nRefs && !res.ok && !cancelado(q->geracao); r++) {
    const AutosyncRef *ref = &q->refs[r];
    int nRef;
    double conferido = 1e18;
    if (ref->tipo == AS_REF_EMBUTIDA) {
      double ini = floor(fmax(0, q->pos - 90) / 90.0) * 90.0;
      nRef = janelaEmbutida(ref, ini, ini + 300, ri, rf);
      conferido = ini + 300;
    } else nRef = baixarLegenda(ref->url, ref->cab, ri, rf);
    printf("[autosync] referencia %s: %d falas\n",
           ref->tipo == AS_REF_EMBUTIDA ? "embutida" : "addon", nRef);
    fflush(stdout);
    if (nRef < (ref->tipo == AS_REF_EMBUTIDA ? 5 : 30)) continue;
    for (int a = 0; a < q->nAlvos && !cancelado(q->geracao); a++) {
      const AutosyncAlvo *alvo = &q->alvos[a];
      AutosyncPecas pc;
      int nAlvo = alvo->url[0] ? baixarLegenda(alvo->url, alvo->cab, ai, af)
                               : legenda_tempos(-1e9, 1e9, ai, af, AS_MAX);
      int ok = alinhar(ri, rf, nRef, ai, af, nAlvo, &pc);
      printf("[autosync] alvo %d (%d falas): escala %.5f atraso %+.2fs pecas %d confianca %.2f%s\n",
             alvo->indice, nAlvo, pc.escala, pc.atraso, pc.n, pc.confianca, ok ? " CONFIAVEL" : "");
      fflush(stdout);
      if (ok) {
        preencher(&res, alvo->indice, ref->tipo, &pc);
        res.conferidoAte = conferido;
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

static int lancar(Job *q) {
  pthread_t t;
  AutosyncResultado vazio;
  memset(&vazio, 0, sizeof vazio);
  vazio.indice = -1; vazio.escala = 1.0;
  pthread_mutex_lock(&mu);
  if (trabalhando) { pthread_mutex_unlock(&mu); free(q); return 0; }
  trabalhando = 1; pronto = 0;
  q->geracao = ++geracaoAtual;
  pthread_mutex_unlock(&mu);
  if (pthread_create(&t, NULL, rodar, q)) { unsigned g = q->geracao; free(q); terminar(g, &vazio); return 0; }
  pthread_detach(t);
  return 1;
}

int autosync_iniciar_job(double posSeg, const AutosyncRef *refs, int nRefs,
                         const AutosyncAlvo *alvos, int nAlvos) {
  Job *q;
  if (nRefs <= 0 || nAlvos <= 0) return 0;
  q = calloc(1, sizeof *q);
  if (!q) return 0;
  q->pos = posSeg;
  q->nRefs = nRefs > AUTOSYNC_MAX_REF ? AUTOSYNC_MAX_REF : nRefs;
  q->nAlvos = nAlvos > AUTOSYNC_MAX_ALVO ? AUTOSYNC_MAX_ALVO : nAlvos;
  memcpy(q->refs, refs, (size_t)q->nRefs * sizeof *refs);
  memcpy(q->alvos, alvos, (size_t)q->nAlvos * sizeof *alvos);
  return lancar(q);
}

int autosync_iniciar_conferencia(double posSeg, const AutosyncRef *ref,
                                 const AutosyncPecas *atual, double fixoAte) {
  Job *q;
  if (!ref || !atual || ref->tipo != AS_REF_EMBUTIDA) return 0;
  q = calloc(1, sizeof *q);
  if (!q) return 0;
  q->pos = posSeg; q->conferencia = 1; q->atual = *atual; q->fixoAte = fixoAte;
  q->nRefs = 1; q->refs[0] = *ref;
  q->nAlvos = 1; q->alvos[0].indice = -1;
  return lancar(q);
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
