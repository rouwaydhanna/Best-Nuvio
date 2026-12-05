#include "legsync.h"
#include <math.h>
#include <string.h>

void legsync_limpar(LegSync *s) { if (s) memset(s, 0, sizeof *s); }

int legsync_marcar(LegSync *s, double video, double legenda, int *atrasoMs) {
  int i, pos = 0;
  if (!s || !atrasoMs || !isfinite(video) || !isfinite(legenda) || video < 0 || legenda < 0)
    return 0;
  // A mark near the previous one is a new delay adjustment, not a
  // reliable FPS measurement. The person may have selected the adjacent line.
  for (i = 0; i < s->n; i++) if (fabs(video - s->video[i]) < 120.0) {
    legsync_limpar(s);
    break;
  }
  if (!s->n) {
    if (fabs(legenda - video) > 180.0) return 0;
    s->video[0] = video;
    s->legenda[0] = legenda;
    s->n = 1;
    *atrasoMs = (int)lround((legenda - video) * 1000.0);
    return 1;
  }
  if (video < s->video[0]) {
    legsync_limpar(s);
    return legsync_marcar(s, video, legenda, atrasoMs);
  }
  while (pos < s->n && s->video[pos] < video) pos++;
  // A wrong pairing cannot produce an absurd rate for the rest of the
  // movie. 0.94..1.06 includes the 23.976/25 and 25/23.976 conversions.
  if (pos > 0) {
    double taxa = (legenda - s->legenda[pos-1]) / (video - s->video[pos-1]);
    if (taxa < .94 || taxa > 1.06) return 0;
  }
  if (pos < s->n) {
    double taxa = (s->legenda[pos] - legenda) / (s->video[pos] - video);
    if (taxa < .94 || taxa > 1.06) return 0;
  }
  if (s->n == LEGSYNC_MAX_PONTOS) {
    // Keeps the first point (base of the manual delay) and the most recent ones.
    memmove(s->video + 1, s->video + 2, (LEGSYNC_MAX_PONTOS-2) * sizeof(double));
    memmove(s->legenda + 1, s->legenda + 2, (LEGSYNC_MAX_PONTOS-2) * sizeof(double));
    s->n--;
    if (pos > 1) pos--;
  }
  memmove(s->video + pos + 1, s->video + pos, (size_t)(s->n - pos) * sizeof(double));
  memmove(s->legenda + pos + 1, s->legenda + pos, (size_t)(s->n - pos) * sizeof(double));
  s->video[pos] = video;
  s->legenda[pos] = legenda;
  s->n++;
  return 2;
}

double legsync_tempo(const LegSync *s, double video, int atrasoMs) {
  int i = 0;
  double taxa, base, manual;
  if (!s || s->n < 2) return video + atrasoMs / 1000.0;
  while (i + 2 < s->n && video > s->video[i+1]) i++;
  taxa = (s->legenda[i+1] - s->legenda[i]) / (s->video[i+1] - s->video[i]);
  base = s->legenda[i] + (video - s->video[i]) * taxa;
  manual = atrasoMs / 1000.0 - (s->legenda[0] - s->video[0]);
  return base + manual;
}
