// Automatic subtitle sync core (src/autosync.c: autosync_calcular).
#include "../src/autosync.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  static double ri[2000], rf[2000], ai[2000], af[2000];
  double conf;
  AutosyncMapa mapa;
  int n = 0, m = 0;
  srand(7);
  double t = 100;
  for (n = 0; n < 150; n++) {
    t += 1.0 + (rand() % 400) / 100.0;           // gaps 1..5 s
    ri[n] = t; t += 0.8 + (rand() % 300) / 100.0;  // lines 0.8..3.8 s
    rf[n] = t;
  }
  // Target: same speech, 2.35 s EARLY, a different cut (some lines merged/dropped).
  for (int i = 0; i < n; i++) {
    if (i % 9 == 4) continue;
    ai[m] = ri[i] - 2.35 + ((rand() % 21) - 10) / 100.0;
    af[m] = rf[i] - 2.35 + ((rand() % 21) - 10) / 100.0;
    m++;
  }
  double d = autosync_calcular(ri, rf, n, ai, af, m, &conf);
  OK(fabs(d - 2.35) <= 0.11, "finds +2.35 s");
  OK(conf > 0.6, "confident on a real match");
  d = autosync_calcular(ri, rf, n, ri, rf, n, &conf);
  OK(fabs(d) < 0.01 && conf > 0.95, "already in sync stays at 0");
  // Unrelated target: low confidence.
  for (int i = 0; i < m; i++) { ai[i] = 100 + i * 7.3; af[i] = ai[i] + 0.4; }
  d = autosync_calcular(ri, rf, n, ai, af, m, &conf);
  OK(conf < 0.5, "unrelated target is not trusted");
  d = autosync_calcular(ri, rf, 3, ai, af, m, &conf);
  OK(d == 0 && conf == 0, "too little data");
  // FRAME RATE: a whole film (about 1 h 40) timed for 25 fps against a 23.976
  // fps video, with a 1.2 s shift on top. A plain shift cannot fix it.
  srand(11); t = 30; n = 0;
  while (n < 1500 && t < 6000) {
    t += 0.5 + (rand() % 500) / 100.0;
    ri[n] = t; t += 0.8 + (rand() % 300) / 100.0; rf[n] = t; n++;
  }
  { double s = 25.0 / 23.976, d0 = 1.2;
    m = 0;
    for (int i = 0; i < n; i++) {
      if (i % 7 == 3) continue;
      ai[m] = (ri[i] - d0) / s + ((rand() % 11) - 5) / 100.0;
      af[m] = (rf[i] - d0) / s + ((rand() % 11) - 5) / 100.0;
      m++;
    }
    OK(autosync_mapear(ri, rf, n, ai, af, m, &mapa), "frame-rate map trusted");
    OK(fabs(mapa.escala - s) < 1e-6, "finds the 25 -> 23.976 scale");
    OK(fabs(mapa.atraso - d0) <= 0.11, "and the shift on top");
    // The same film, only shifted: scale 1 stays.
    for (int i = 0; i < n; i++) { ai[i] = ri[i] + 0.7; af[i] = rf[i] + 0.7; }
    OK(autosync_mapear(ri, rf, n, ai, af, n, &mapa) && mapa.escala == 1.0 &&
       fabs(mapa.atraso + 0.7) <= 0.06, "plain shift keeps scale 1");
    // A short embedded window (5 min at minute 40) still sees the stretch.
    { int k = 0; static double wi[400], wf[400];
      for (int i = 0; i < n; i++) if (ri[i] >= 2400 && rf[i] <= 2700 && k < 400) { wi[k] = ri[i]; wf[k] = rf[i]; k++; }
      for (int i = 0; i < n; i++) { ai[i] = (ri[i] - d0) / s; af[i] = (rf[i] - d0) / s; }
      OK(autosync_mapear(wi, wf, k, ai, af, n, &mapa) && fabs(mapa.escala - s) < 1e-6 &&
         fabs(mapa.atraso - d0) <= 0.11, "window reference finds the stretch"); }
  }
  // PIECES: the subtitle is for another cut. Up to minute 33 it is 1.5 s
  // early; then the film has a 40 s scene the subtitle's cut lacks, so from
  // there the subtitle is 41.5 s early. No single shift fits.
  { AutosyncPecas pc;
    srand(5); t = 20; n = 0;
    while (n < 1500 && t < 5400) {
      t += 0.5 + (rand() % 500) / 100.0;
      ri[n] = t; t += 0.8 + (rand() % 300) / 100.0; rf[n] = t; n++;
    }
    m = 0;
    for (int i = 0; i < n; i++) {
      double d0 = ri[i] < 2000 ? 1.5 : 41.5;
      if (ri[i] >= 2000 && ri[i] < 2040) continue;      // the scene itself
      if (i % 11 == 5) continue;
      ai[m] = ri[i] - d0 + ((rand() % 11) - 5) / 100.0;
      af[m] = rf[i] - d0 + ((rand() % 11) - 5) / 100.0;
      m++;
    }
    autosync_mapear(ri, rf, n, ai, af, m, &mapa);
    pc.escala = mapa.escala; pc.atraso = mapa.atraso; pc.n = 0;
    OK(autosync_pecas(ri, rf, n, ai, af, m, -1e18, &pc), "different cut: pieces trusted");
    OK(pc.n == 1, "different cut: one extra piece");
    OK(pc.confianca > mapa.confianca + 0.1, "pieces beat the plain shift");
    { int ruins = 0;
      for (int i = 0; i < n; i++) {
        double d0 = ri[i] < 2000 ? 1.5 : 41.5;
        if (ri[i] >= 1995 && ri[i] < 2045) continue;
        if (fabs(autosync_pecas_arquivo(&pc, ri[i]) - (ri[i] - d0)) > 0.12) ruins++;
      }
      printf("  pecas: n=%d atraso %.2f extra %.2f desde %.1f conf %.2f (plano %.2f), ruins %d\n",
             pc.n, pc.atraso, pc.n ? pc.extra[0] : 0, pc.n ? pc.inicio[0] : 0, pc.confianca, mapa.confianca, ruins);
      OK(ruins == 0, "every line lands within 0.12 s"); }
    // A plain shift stays one piece.
    for (int i = 0; i < n; i++) { ai[i] = ri[i] - 2.0; af[i] = rf[i] - 2.0; }
    pc.escala = 1; pc.atraso = 0; pc.n = 0;
    OK(autosync_pecas(ri, rf, n, ai, af, n, -1e18, &pc) && pc.n == 0 && fabs(pc.atraso - 2.0) < 0.06,
       "plain shift: no pieces, base found even from 0");
    // Unrelated subtitle: not trusted.
    for (int i = 0; i < n; i++) { ai[i] = 30 + i * 3.7; af[i] = ai[i] + 1.1; }
    pc.escala = 1; pc.atraso = 0; pc.n = 0;
    OK(!autosync_pecas(ri, rf, n, ai, af, n, -1e18, &pc), "unrelated: pieces not trusted");
    // FOLLOW-UP CHECK: in sync up to minute 30 (checked up to 1500 s); an ad
    // break the subtitle lacks makes it 3 s early after 2200 s. The embedded
    // window at 2400..2700 s sees it; the checked part must not move.
    { static double wi[400], wf[400]; int k = 0;
      for (int i = 0; i < n; i++) if (ri[i] >= 2400 && rf[i] <= 2700 && k < 400) { wi[k] = ri[i]; wf[k] = rf[i]; k++; }
      for (int i = 0; i < n; i++) { double d0 = ri[i] < 2200 ? 0 : 3.0; ai[i] = ri[i] - d0; af[i] = rf[i] - d0; }
      pc.escala = 1; pc.atraso = 0; pc.n = 0;
      OK(autosync_pecas(wi, wf, k, ai, af, n, 1500, &pc), "follow-up trusted");
      printf("  conferencia: n=%d atraso %.2f extra %.2f desde %.1f conf %.2f\n",
             pc.n, pc.atraso, pc.n ? pc.extra[0] : 0, pc.n ? pc.inicio[0] : 0, pc.confianca);
      OK(pc.n == 1 && fabs(pc.atraso) < 1e-9 && fabs(pc.extra[0] - 3.0) < 0.06, "adds +3 s as a new piece");
      OK(pc.n == 1 && pc.inicio[0] >= 1490 && pc.inicio[0] <= 2400, "piece starts after the checked part");
      OK(fabs(autosync_pecas_arquivo(&pc, 1000) - 1000) < 1e-9, "checked part unchanged");
      OK(fabs(autosync_pecas_arquivo(&pc, 2500) - 2497) < 0.06, "later part moved"); }
  }
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok autosync\n");
  return 0;
}
