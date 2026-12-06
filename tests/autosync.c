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
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok autosync\n");
  return 0;
}
