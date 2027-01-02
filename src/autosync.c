#include "autosync.h"
#ifndef AUTOSYNC_SO_CORE   /* tests/autosync.sh builds only the pure core */
#include "subtitle.h"
#include "video.h"
#include "net.h"
#include "js.h"
#include "jsw.h"
#include "subtitle_engine.h"
#include "live_relay.h"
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

double autosync_compute(const double *refIni, const double *refEnd, int nRef,
                         const double *targetIni, const double *targetEnd, int nTarget,
                         double *confidence) {
  double t0 = 1e18, t1 = -1e18, totalTarget = 0;
  int nb, nSteps = (int)(2 * AUTOSYNC_REACH / AUTOSYNC_STEP) + 1;
  double best = 0, bestScore = -1;
  if (confidence) *confidence = 0;
  if (nRef < 5 || nTarget < 5) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < t0) t0 = refIni[i]; if (refEnd[i] > t1) t1 = refEnd[i]; }
  t0 -= AUTOSYNC_REACH + 1; t1 += AUTOSYNC_REACH + 1;
  nb = (int)((t1 - t0) / AUTOSYNC_STEP) + 2;
  if (nb <= 0 || nb > 2000000) return 0;
  // Prefix sum of "some reference cue is on screen" per bin.
  int *pre = calloc((size_t)nb + 1, sizeof *pre);
  unsigned char *occ = calloc((size_t)nb, 1);
  if (!pre || !occ) { free(pre); free(occ); return 0; }
  for (int i = 0; i < nRef; i++) {
    int a = (int)((refIni[i] - t0) / AUTOSYNC_STEP), b = (int)((refEnd[i] - t0) / AUTOSYNC_STEP);
    if (a < 0) a = 0;
    if (b > nb) b = nb;
    for (int k = a; k < b; k++) occ[k] = 1;
  }
  for (int k = 0; k < nb; k++) pre[k + 1] = pre[k] + occ[k];
  for (int j = 0; j < nTarget; j++) totalTarget += targetEnd[j] - targetIni[j];
  long *scores = malloc((size_t)nSteps * sizeof *scores);
  if (!scores) { free(pre); free(occ); return 0; }
  for (int p = 0; p < nSteps; p++) {
    double d = -AUTOSYNC_REACH + p * AUTOSYNC_STEP;
    long score = 0;
    for (int j = 0; j < nTarget; j++) {
      int a = (int)((targetIni[j] + d - t0) / AUTOSYNC_STEP), b = (int)((targetEnd[j] + d - t0) / AUTOSYNC_STEP);
      if (a < 0) a = 0;
      if (b > nb) b = nb;
      if (b > a) score += pre[b] - pre[a];
    }
    scores[p] = score;
    // Ties go to the smallest correction.
    if (score > bestScore || (score == bestScore && fabs(d) < fabs(best))) {
      bestScore = (double)score; best = d;
    }
  }
  free(pre); free(occ);
  // CONFIDENCE AGAINST CHANCE: any offset overlaps some speech just because
  // speech is on screen a good part of the time. The median offset measures
  // that chance level; confidence is how far the best one rises above it,
  // toward a perfect overlap.
  qsort(scores, (size_t)nSteps, sizeof *scores, cmpLong);
  { double median = (double)scores[nSteps / 2], total = totalTarget / AUTOSYNC_STEP;
    if (confidence && total > median) *confidence = (bestScore - median) / (total - median);
    if (confidence && *confidence < 0) *confidence = 0; }
  free(scores);
  return best;
}

// Usual frame-rate mix-ups: a subtitle timed on a 25 fps (PAL) or 24 fps copy
// played against a 23.976 fps video drifts by seconds per minute.
static const double SCALES[] = {
  1.0, 25.0 / 23.976, 23.976 / 25.0, 24.0 / 23.976, 23.976 / 24.0, 25.0 / 24.0, 24.0 / 25.0
};
#define N_SCALES ((int)(sizeof SCALES / sizeof *SCALES))

int autosync_map(const double *refIni, const double *refEnd, int nRef,
                    const double *targetIni, const double *targetEnd, int nTarget,
                    AutosyncMap *m) {
  double r0 = 1e18, r1 = -1e18;
  double *si, *sf;
  AutosyncMap one = { 1, 0, 0 }, best = { 1, 0, 0 };
  if (m) *m = best;
  if (nRef < 5 || nTarget < 5) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < r0) r0 = refIni[i]; if (refEnd[i] > r1) r1 = refEnd[i]; }
  si = malloc((size_t)nTarget * sizeof *si);
  sf = malloc((size_t)nTarget * sizeof *sf);
  if (!si || !sf) { free(si); free(sf); return 0; }
  for (int e = 0; e < N_SCALES; e++) {
    int k = 0;
    double conf = 0, d;
    // Only the target lines that can land on the reference's span count, or a
    // short reference window would be diluted by the whole film.
    for (int j = 0; j < nTarget; j++) {
      double a = targetIni[j] * SCALES[e], b = targetEnd[j] * SCALES[e];
      if (b < r0 - AUTOSYNC_REACH - 1 || a > r1 + AUTOSYNC_REACH + 1) continue;
      si[k] = a; sf[k] = b; k++;
    }
    d = autosync_compute(refIni, refEnd, nRef, si, sf, k, &conf);
    if (e == 0) { one.lag = d; one.confidence = conf; best = one; }
    else if (conf > best.confidence) { best.scale = SCALES[e]; best.lag = d; best.confidence = conf; }
  }
  free(si); free(sf);
  // Another rate has to beat the plain shift clearly: on a short window a
  // stretch can win by chance by a hair.
  if (best.scale != 1.0 && best.confidence < one.confidence + 0.1) best = one;
  if (m) *m = best;
  return best.confidence >= AUTOSYNC_RELIABLE;
}

// --- pieces -------------------------------------------------------------------
double autosync_pieces_media(const AutosyncPieces *p, double t) {
  double u = t * p->scale;
  for (int j = p->n - 1; j >= 0; j--)
    if (u + p->extra[j] >= p->start[j]) return u + p->extra[j] + p->lag;
  return u + p->lag;
}

double autosync_pieces_file(const AutosyncPieces *p, double m) {
  double u = m - p->lag;
  for (int j = p->n - 1; j >= 0; j--)
    if (u >= p->start[j]) return (u - p->extra[j]) / p->scale;
  return u / p->scale;
}

typedef struct { double ini, end_pos, off; int i; } PcCue;
static int cmpPc(const void *a, const void *b) {
  double x = ((const PcCue *)a)->ini, y = ((const PcCue *)b)->ini;
  return (x > y) - (x < y);
}

static double pcScore(const int *pre, int nb, double t0, const PcCue *cu, int offset) {
  int a = (int)((cu->ini - t0) / 0.05) + offset, b = (int)((cu->end_pos - t0) / 0.05) + offset;
  if (a < 0) a = 0;
  if (b > nb) b = nb;
  return b > a ? (double)(pre[b] - pre[a]) : 0.0;
}

#define PC_STEP 0.1                 // s between candidate offsets
#define PC_BIN   0.05                // s per occupancy bin
#define PC_MAX_DP 3000               // target lines the DP may hold
int autosync_pieces(const double *refIni, const double *refEnd, int nRef,
                   const double *targetIni, const double *targetEnd, int nTarget,
                   double fixedUntil, AutosyncPieces *p) {
  const int K = (int)(2 * AUTOSYNC_PIECE_REACH / PC_STEP) + 1, c = K / 2, PB = (int)lround(PC_STEP / PC_BIN);
  const double cost = AUTOSYNC_PIECE_COST / PC_BIN, NEG = -1e300;
  double r0 = 1e18, r1 = -1e18, t0, total = 0, sSplit = 0, median, conf, base;
  int nb, lo = -1, hi = -1, nDp, ok = 0, ret = 0;
  PcCue *cs = NULL;
  int *pre = NULL, *dk = NULL;
  unsigned short *of = NULL;
  double *dp = NULL, *nv = NULL, *pm = NULL, *constant = NULL;
  int *pmArg = NULL;
  if (!p || nRef < 5 || nTarget < 5 || !(p->scale > 0)) return 0;
  for (int i = 0; i < nRef; i++) { if (refIni[i] < r0) r0 = refIni[i]; if (refEnd[i] > r1) r1 = refEnd[i]; }
  cs = malloc((size_t)nTarget * sizeof *cs);
  if (!cs) return 0;
  for (int i = 0; i < nTarget; i++) {
    double m = autosync_pieces_media(p, targetIni[i]);
    cs[i].off = m - targetIni[i] * p->scale;
    cs[i].ini = m; cs[i].end_pos = targetEnd[i] * p->scale + cs[i].off; cs[i].i = i;
  }
  qsort(cs, (size_t)nTarget, sizeof *cs, cmpPc);
  // DP region: the lines that some candidate offset can put on the reference.
  for (int i = 0; i < nTarget; i++)
    if (cs[i].end_pos >= r0 - AUTOSYNC_PIECE_REACH && cs[i].ini <= r1 + AUTOSYNC_PIECE_REACH) {
      if (lo < 0) lo = i;
      hi = i;
    }
  if (lo < 0 || (nDp = hi - lo + 1) < 5 || nDp > PC_MAX_DP) goto end_pos;
  t0 = r0 - AUTOSYNC_PIECE_REACH - 2;
  nb = (int)((r1 + AUTOSYNC_PIECE_REACH + 2 - t0) / PC_BIN) + 2;
  if (nb <= 0 || nb > 4000000) goto end_pos;
  pre = calloc((size_t)nb + 1, sizeof *pre);
  dk = malloc((size_t)nTarget * sizeof *dk);
  of = malloc((size_t)nDp * (size_t)K * sizeof *of);
  dp = malloc((size_t)K * sizeof *dp); nv = malloc((size_t)K * sizeof *nv);
  pm = malloc((size_t)K * sizeof *pm); pmArg = malloc((size_t)K * sizeof *pmArg);
  constant = calloc((size_t)K, sizeof *constant);
  if (!pre || !dk || !of || !dp || !nv || !pm || !pmArg || !constant) goto end_pos;
  { unsigned char *occ = calloc((size_t)nb, 1);
    if (!occ) goto end_pos;
    for (int i = 0; i < nRef; i++) {
      int a = (int)((refIni[i] - t0) / PC_BIN), b = (int)((refEnd[i] - t0) / PC_BIN);
      if (a < 0) a = 0;
      if (b > nb) b = nb;
      for (int k = a; k < b; k++) occ[k] = 1;
    }
    for (int k = 0; k < nb; k++) pre[k + 1] = pre[k] + occ[k];
    free(occ); }
#define PC_SCORE(cu, k) pcScore(pre, nb, t0, (cu), ((k) - c) * PB)
  for (int i = lo; i <= hi; i++) {
    const PcCue *cu = &cs[i];
    int fixed = cu->end_pos < fixedUntil;
    if (cu->end_pos >= r0 && cu->ini <= r1) total += (cu->end_pos - cu->ini) / PC_BIN;
    for (int k = 0; k < K; k++) constant[k] += PC_SCORE(cu, k);
    if (i == lo) {
      for (int k = 0; k < K; k++)
        dp[k] = fixed && k != c ? NEG : PC_SCORE(cu, k) - (k == c ? 0 : cost);
      for (int k = 0; k < K; k++) of[k] = (unsigned short)k;
      continue;
    }
    { double g = cu->ini - cs[i - 1].end_pos;
      int gk = g > 0 ? (int)(g / PC_STEP) : 0;
      pm[0] = dp[0]; pmArg[0] = 0;
      for (int k = 1; k < K; k++) {
        if (dp[k] > pm[k - 1]) { pm[k] = dp[k]; pmArg[k] = k; }
        else { pm[k] = pm[k - 1]; pmArg[k] = pmArg[k - 1]; }
      }
      for (int k = 0; k < K; k++) {
        int lim = k + gk < K ? k + gk : K - 1;
        double stays = dp[k], swap_ = pm[lim] - cost;
        unsigned short *orig = &of[(size_t)(i - lo) * K + k];
        if (fixed && k != c) { nv[k] = NEG; *orig = (unsigned short)k; continue; }
        // Ties stay in the same piece.
        if (stays >= swap_) { nv[k] = stays; *orig = (unsigned short)k; }
        else { nv[k] = swap_; *orig = (unsigned short)pmArg[lim]; }
        if (nv[k] > NEG / 2) nv[k] += PC_SCORE(cu, k);
      }
      memcpy(dp, nv, (size_t)K * sizeof *dp); }
  }
#undef PC_SCORE
  { int k = c;
    for (int j = 0; j < K; j++) if (dp[j] > dp[k]) k = j;
    for (int i = hi; i >= lo; i--) {
      dk[i] = k;
      k = of[(size_t)(i - lo) * K + k];
    } }
  // Lines outside the region follow their nearest neighbour inside it,
  // except checked lines, which never move.
  for (int i = 0; i < lo; i++) dk[i] = cs[i].end_pos < fixedUntil ? c : dk[lo];
  for (int i = hi + 1; i < nTarget; i++) dk[i] = dk[hi];
  for (int i = lo; i <= hi; i++) {
    const PcCue *cu = &cs[i];
    int a = (int)((cu->ini - t0) / PC_BIN) + (dk[i] - c) * PB, b = (int)((cu->end_pos - t0) / PC_BIN) + (dk[i] - c) * PB;
    if (a < 0) a = 0;
    if (b > nb) b = nb;
    if (b > a) sSplit += pre[b] - pre[a];
  }
  { double *ord = malloc((size_t)K * sizeof *ord);
    if (!ord) goto end_pos;
    memcpy(ord, constant, (size_t)K * sizeof *ord);
    for (int a = 1; a < K; a++) { double v = ord[a]; int b = a - 1;   // small K: insertion is fine
      while (b >= 0 && ord[b] > v) { ord[b + 1] = ord[b]; b--; } ord[b + 1] = v; }
    median = ord[K / 2];
    free(ord); }
  if (total <= median + 1) goto end_pos;
  conf = (sSplit - median) / (total - median);
  if (conf < 0) conf = 0;
  if (conf > 1) conf = 1;
  // Runs of equal final offset become the pieces.
  { AutosyncPieces q = *p;
    double before = 0;
    base = cs[0].off + (dk[0] - c) * PC_STEP;
    q.lag = base; q.n = 0; q.confidence = conf;
    for (int i = 0; i < nTarget; i++) {
      double o = cs[i].off + (dk[i] - c) * PC_STEP;
      if (i > 0 && fabs(o - before) > 1e-6) {
        double endAnt = cs[i - 1].end_pos + (dk[i - 1] - c) * PC_STEP, iniNew = cs[i].ini + (dk[i] - c) * PC_STEP;
        if (q.n == AUTOSYNC_MAX_PIECES) goto end_pos;
        q.start[q.n] = (endAnt + iniNew) * .5 - base;
        q.extra[q.n] = o - base;
        q.n++;
      }
      before = o;
    }
    *p = q;
    ok = 1; }
  ret = ok && conf >= AUTOSYNC_RELIABLE;
end_pos:
  free(cs); free(pre); free(dk); free(of); free(dp); free(nv); free(pm); free(pmArg); free(constant);
  if (p && !ok) p->confidence = 0;
  return ret;
}

#ifndef AUTOSYNC_SO_CORE
// --- background job ---------------------------------------------------------
#define AS_MAX 6000
typedef struct {
  double pos;
  AutosyncRef refs[AUTOSYNC_MAX_REF];
  AutosyncTarget targets[AUTOSYNC_MAX_TARGET];
  int nRefs, nTargets;
  unsigned gen;
  int check;        // follow-up check (autosync_start_check)
  AutosyncPieces current;
  double fixedUntil;
} Job;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int working, ready;
static unsigned genCurrent;
static AutosyncResult result;

static void finish(unsigned gen, const AutosyncResult *r) {
  pthread_mutex_lock(&mu);
  working = 0;
  if (gen == genCurrent) { ready = 1; result = *r; }
  pthread_mutex_unlock(&mu);
}

static int cancelled(unsigned gen) {
  pthread_mutex_lock(&mu);
  int c = gen != genCurrent;
  pthread_mutex_unlock(&mu);
  return c;
}

static int storeCues(const SubtitleCue *cues, int n, double *ini, double *end_pos) {
  int k = 0;
  for (int i = 0; i < n && k < AS_MAX; i++)
    if (cues[i].end_pos > cues[i].start) { ini[k] = cues[i].start; end_pos[k] = cues[i].end_pos; k++; }
  return k;
}

// Downloads and parses an addon subtitle. Header lines are "Name: value\n".
static int downloadSubtitle(const char *url, const char *cab, double *ini, double *end_pos) {
  const char *lines[17];
  char copy[2048], *saves = NULL, *l;
  int nl = 0, n = 0;
  long size = 0;
  snprintf(copy, sizeof copy, "%s", cab ? cab : "");
  for (l = strtok_r(copy, "\n", &saves); l && nl < 16; l = strtok_r(NULL, "\n", &saves)) lines[nl++] = l;
  lines[nl] = NULL;
  NetControl ctl = { .max_bytes = 8L << 20 };
  NetMeasure measure;
  char *raw = net_download_bin_measured_control(url, 25, lines, &ctl, &size, &measure);
  if (!raw || size <= 0) { free(raw); return 0; }
  char *text = subtitle_decode(raw, (size_t)size);
  free(raw);
  if (text) {
    SubtitleCue *cues = NULL;
    int c = subtitle_extract(text, &cues);
    n = storeCues(cues, c, ini, end_pos);
    free(cues);
    free(text);
  }
  return n;
}

static int windowEmbedded(const AutosyncRef *r, double ini, double endWindow,
                          double *ri, double *rf) {
  Jsw w;
  int status = 0, n = 0;
  char *body_text = NULL;
  jsw_start(&w); jsw_obj_ini(&w);
  { char way[4400]; jsw_cs(&w, "url", live_relay_way(r->url, r->cab, way, sizeof way) ? way : ""); }
  jsw_ci(&w, "trackOrdinal", r->ordinal);
  if (r->number > 0) jsw_ci(&w, "trackNumber", r->number);
  jsw_ci(&w, "startSeconds", (long long)ini);
  jsw_ci(&w, "endSeconds", (long long)endWindow);
  jsw_key(&w, "includeAssBody"); jsw_bool(&w, 0);
  subtitle_engine_json_headers(&w, r->cab); jsw_obj_end(&w);
  { const char *endpoint = getenv("NUVIO_SUBTITLE_SERVICE_URL");
    if (!endpoint || !*endpoint) endpoint = "http://127.0.0.1:2742/subtitles/window";
    char *resp = net_post_st(endpoint, 90, NULL, jsw_text_final(&w), &status);
    jsw_free(&w);
    if (resp && status == 200) {
      size_t cap = 4u << 20;
      body_text = calloc(1, cap + 1);
      if (body_text) js_text_lines(resp, js_end(resp), "body", body_text, cap + 1);
    }
    free(resp); }
  if (body_text && body_text[0]) {
    SubtitleCue *cues = NULL;
    int c = subtitle_extract(body_text, &cues);
    n = storeCues(cues, c, ri, rf);
    free(cues);
  }
  free(body_text);
  return n;
}

// Plain map first; then pieces, which win only when they explain clearly more.
static int align(const double *ri, const double *rf, int nRef, const double *ai, const double *af,
                   int nTarget, AutosyncPieces *out2) {
  AutosyncMap m;
  AutosyncPieces pc;
  int ok = autosync_map(ri, rf, nRef, ai, af, nTarget, &m);
  memset(out2, 0, sizeof *out2);
  out2->scale = m.scale; out2->lag = m.lag; out2->confidence = ok ? m.confidence : 0;
  pc = *out2; pc.confidence = 0;
  if (autosync_pieces(ri, rf, nRef, ai, af, nTarget, -1e18, &pc) && pc.confidence >= m.confidence + 0.05) {
    *out2 = pc;
    ok = 1;
  }
  printf("[autosync]   plan: scale %.5f delay %+.2fs conf %.2f | pieces: %d, delay %+.2fs conf %.2f\n",
         m.scale, m.lag, m.confidence, pc.n, pc.lag, pc.confidence);
  return ok;
}

static void fill(AutosyncResult *res, int idx_, int kind, const AutosyncPieces *pc) {
  res->ok = 1; res->idx_ = idx_; res->kindRef = kind;
  res->pieces = *pc;
  res->delayMs = (int)lround(pc->lag * 1000.0);
  res->pieces.lag = res->delayMs / 1000.0;
  res->scale = pc->scale; res->confidence = pc->confidence;
}

// CONSENSUS: each other subtitle, as a reference, maps the one on screen. Maps
// that agree (same scale, delay within 0.2 s, no pieces) are votes; the one on
// screen votes for "no change". The largest group wins if it has 2+ votes and
// beats "no change".
static void consensus(Job *q, AutosyncResult *res, double *ri, double *rf, double *ai, double *af) {
  AutosyncMap votes[AUTOSYNC_MAX_REF + AUTOSYNC_MAX_TARGET];
  int nv = 0, nTarget = subtitle_times(-1e9, 1e9, ai, af, AS_MAX);
  if (nTarget < 30) return;
  for (int r = 0; r < q->nRefs && !cancelled(q->gen); r++) {
    AutosyncMap m;
    int nRef = downloadSubtitle(q->refs[r].url, q->refs[r].cab, ri, rf);
    if (nRef < 30) continue;
    if (autosync_map(ri, rf, nRef, ai, af, nTarget, &m)) votes[nv++] = m;
    printf("[autosync] consensus %d (%d lines): scale %.5f delay %+.2fs conf %.2f\n",
           r, nRef, m.scale, m.lag, m.confidence);
    fflush(stdout);
  }
  { int best = -1, bestN = 0, zero = 1;
    for (int a = 0; a < nv; a++) {
      int k = 0;
      if (votes[a].scale == 1.0 && fabs(votes[a].lag) <= 0.2) { zero++; continue; }
      for (int b = 0; b < nv; b++)
        if (votes[b].scale == votes[a].scale && fabs(votes[b].lag - votes[a].lag) <= 0.2) k++;
      if (k > bestN) { bestN = k; best = a; }
    }
    if (best >= 0 && bestN >= 2 && bestN > zero) {
      // Median delay of the group.
      double ds[AUTOSYNC_MAX_REF + AUTOSYNC_MAX_TARGET], conf = 0;
      int k = 0;
      AutosyncPieces pc;
      for (int b = 0; b < nv; b++)
        if (votes[b].scale == votes[best].scale && fabs(votes[b].lag - votes[best].lag) <= 0.2) {
          ds[k++] = votes[b].lag;
          if (votes[b].confidence > conf) conf = votes[b].confidence;
        }
      for (int a = 1; a < k; a++) { double v = ds[a]; int b = a - 1; while (b >= 0 && ds[b] > v) { ds[b + 1] = ds[b]; b--; } ds[b + 1] = v; }
      memset(&pc, 0, sizeof pc);
      pc.scale = votes[best].scale; pc.lag = ds[k / 2]; pc.confidence = conf;
      fill(res, q->targets[0].idx_, AS_REF_CONSENSUS, &pc);
      res->votes = bestN;
    }
    printf("[autosync] consensus: %d valid vote(s), group %d, no change %d%s\n",
           nv, bestN, zero, res->ok ? " -> applied" : "");
    fflush(stdout); }
}

static void *run(void *u) {
  Job *q = u;
  AutosyncResult res;
  double *ri = malloc(AS_MAX * sizeof *ri), *rf = malloc(AS_MAX * sizeof *rf);
  double *ai = malloc(AS_MAX * sizeof *ai), *af = malloc(AS_MAX * sizeof *af);
  memset(&res, 0, sizeof res);
  res.idx_ = -1; res.scale = 1.0; res.pieces.scale = 1.0;
  if (!ri || !rf || !ai || !af) goto end_pos;
  if (q->check) {
    res.check = 1;
    // Follow-up: only the subtitle on screen, under its current map.
    double ini = floor(fmax(0, q->pos - 90) / 90.0) * 90.0;
    int nRef = windowEmbedded(&q->refs[0], ini, ini + 300, ri, rf);
    int nTarget = subtitle_times(-1e9, 1e9, ai, af, AS_MAX);
    AutosyncPieces pc = q->current;
    int ok = nRef >= 5 && autosync_pieces(ri, rf, nRef, ai, af, nTarget, q->fixedUntil, &pc);
    printf("[autosync] check at %.0fs: %d lines, %d pieces, delay %+.2fs conf %.2f%s\n",
           q->pos, nRef, pc.n, pc.lag, pc.confidence, ok ? " RELIABLE" : "");
    fflush(stdout);
    if (ok) {
      fill(&res, q->targets[0].idx_, AS_REF_EMBEDDED, &pc);
      res.checkedUntil = ini + 300;
    }
    goto end_pos;
  }
  if (q->refs[0].kind == AS_REF_CONSENSUS) { consensus(q, &res, ri, rf, ai, af); goto end_pos; }
  for (int r = 0; r < q->nRefs && !res.ok && !cancelled(q->gen); r++) {
    const AutosyncRef *ref = &q->refs[r];
    int nRef;
    double checked = 1e18;
    if (ref->kind == AS_REF_EMBEDDED) {
      double ini = floor(fmax(0, q->pos - 90) / 90.0) * 90.0;
      nRef = windowEmbedded(ref, ini, ini + 300, ri, rf);
      checked = ini + 300;
    } else nRef = downloadSubtitle(ref->url, ref->cab, ri, rf);
    printf("[autosync] reference %s: %d lines\n",
           ref->kind == AS_REF_EMBEDDED ? "embedded" : "addon", nRef);
    fflush(stdout);
    if (nRef < (ref->kind == AS_REF_EMBEDDED ? 5 : 30)) continue;
    for (int a = 0; a < q->nTargets && !cancelled(q->gen); a++) {
      const AutosyncTarget *target = &q->targets[a];
      AutosyncPieces pc;
      int nTarget = target->url[0] ? downloadSubtitle(target->url, target->cab, ai, af)
                               : subtitle_times(-1e9, 1e9, ai, af, AS_MAX);
      int ok = align(ri, rf, nRef, ai, af, nTarget, &pc);
      printf("[autosync] target %d (%d lines): scale %.5f delay %+.2fs pieces %d confidence %.2f%s\n",
             target->idx_, nTarget, pc.scale, pc.lag, pc.n, pc.confidence, ok ? " RELIABLE" : "");
      fflush(stdout);
      if (ok) {
        fill(&res, target->idx_, ref->kind, &pc);
        res.checkedUntil = checked;
        break;
      }
    }
  }
end_pos:
  free(ri); free(rf); free(ai); free(af);
  finish(q->gen, &res);
  free(q);
  return NULL;
}

static int launch(Job *q) {
  pthread_t t;
  AutosyncResult empty;
  memset(&empty, 0, sizeof empty);
  empty.idx_ = -1; empty.scale = 1.0;
  pthread_mutex_lock(&mu);
  if (working) { pthread_mutex_unlock(&mu); free(q); return 0; }
  working = 1; ready = 0;
  q->gen = ++genCurrent;
  pthread_mutex_unlock(&mu);
  if (pthread_create(&t, NULL, run, q)) { unsigned g = q->gen; free(q); finish(g, &empty); return 0; }
  pthread_detach(t);
  return 1;
}

int autosync_start_job(double posSec, const AutosyncRef *refs, int nRefs,
                         const AutosyncTarget *targets, int nTargets) {
  Job *q;
  if (nRefs <= 0 || nTargets <= 0) return 0;
  q = calloc(1, sizeof *q);
  if (!q) return 0;
  q->pos = posSec;
  q->nRefs = nRefs > AUTOSYNC_MAX_REF ? AUTOSYNC_MAX_REF : nRefs;
  q->nTargets = nTargets > AUTOSYNC_MAX_TARGET ? AUTOSYNC_MAX_TARGET : nTargets;
  memcpy(q->refs, refs, (size_t)q->nRefs * sizeof *refs);
  memcpy(q->targets, targets, (size_t)q->nTargets * sizeof *targets);
  return launch(q);
}

int autosync_start_check(double posSec, const AutosyncRef *ref,
                                 const AutosyncPieces *current, double fixedUntil) {
  Job *q;
  if (!ref || !current || ref->kind != AS_REF_EMBEDDED) return 0;
  q = calloc(1, sizeof *q);
  if (!q) return 0;
  q->pos = posSec; q->check = 1; q->current = *current; q->fixedUntil = fixedUntil;
  q->nRefs = 1; q->refs[0] = *ref;
  q->nTargets = 1; q->targets[0].idx_ = -1;
  return launch(q);
}

int autosync_working(void) { pthread_mutex_lock(&mu); int v = working; pthread_mutex_unlock(&mu); return v; }

void autosync_cancel(void) {
  pthread_mutex_lock(&mu);
  genCurrent++; ready = 0;
  pthread_mutex_unlock(&mu);
}

int autosync_result(AutosyncResult *r) {
  int v;
  pthread_mutex_lock(&mu);
  v = ready; ready = 0;
  if (v && r) *r = result;
  pthread_mutex_unlock(&mu);
  return v;
}
#endif
