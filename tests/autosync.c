// Automatic subtitle sync core (src/autosync.c: autosync_calcular).
#include "../src/autosync.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  double ri[200], rf[200], ai[200], af[200], conf;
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
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok autosync\n");
  return 0;
}
