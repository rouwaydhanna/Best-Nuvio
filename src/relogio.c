#include "relogio.h"

#include <string.h>

// More than this difference between the sample and the prediction is a jump
// (seek, source change, resume): the history is no longer valid.
#define REL_SALTO     0.75
// The prediction never goes beyond this past the last sample: if the pipeline
// stopped sending position (buffering), the subtitle stops soon after it.
#define REL_TETO      0.35
// Backward step tolerated without following: samples oscillate by tens of ms;
// walking backward because of that would make the caption jitter. More than
// this is a real jump.
#define REL_RECUO     0.25

void relogio_zerar(Relogio *r) { memset(r, 0, sizeof *r); }

static double maxOff(const Relogio *r) {
  int i; double m = r->off[0];
  for (i = 1; i < r->n; i++) if (r->off[i] > m) m = r->off[i];
  return m;
}

void relogio_amostra(Relogio *r, double posSeg, double agora, int tocando) {
  int nova = !r->temAmostra || posSeg != r->ultPos;
  if (!tocando) {
    // Paused: the position is the pipeline's, without prediction, and the history
    // drops — on resuming, the offset is different.
    r->tocando = 0; r->n = r->prox = 0;
    r->ultPos = posSeg; r->ultAgora = agora; r->temAmostra = 1;
    r->saida = posSeg;
    return;
  }
  if (!r->tocando) { r->tocando = 1; r->n = r->prox = 0; nova = 1; }
  if (!nova) return;
  { double off = posSeg - agora;
    if (r->n && (off - maxOff(r) > REL_SALTO || maxOff(r) - off > REL_SALTO)) {
      r->n = r->prox = 0;
      r->saida = posSeg;
    } else if (r->temAmostra && posSeg < r->ultPos - REL_RECUO) {
      r->n = r->prox = 0;
      r->saida = posSeg;
    }
    r->off[r->prox] = off;
    r->prox = (r->prox + 1) % RELOGIO_AMOSTRAS;
    if (r->n < RELOGIO_AMOSTRAS) r->n++; }
  r->ultPos = posSeg; r->ultAgora = agora; r->temAmostra = 1;
}

double relogio_ler(Relogio *r, double agora) {
  double v;
  if (!r->temAmostra) return 0.0;
  if (!r->tocando || !r->n) { r->saida = r->ultPos; return r->ultPos; }
  v = agora + maxOff(r);
  if (v > r->ultPos + REL_TETO) v = r->ultPos + REL_TETO;
  if (v < r->ultPos - REL_RECUO) v = r->ultPos;
  // Monotonic between jumps: a small step back (a sample that arrived early left
  // the window) holds the value instead of going back.
  if (v < r->saida && r->saida - v < REL_RECUO) v = r->saida;
  r->saida = v;
  return v;
}
