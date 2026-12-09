// Subtitle timing remembered per title/subtitle/source (src/legmemo.c).
#include "../src/legmemo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *guardado;
int dados_gravar(const char *n, const char *c) { (void)n; free(guardado); guardado = strdup(c); return 1; }
char *dados_ler(const char *n) { (void)n; return guardado ? strdup(guardado) : NULL; }
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  char k1[LEGMEMO_CHAVE], k2[LEGMEMO_CHAVE], longa[600];
  int ms = 0, origem = -1;
  double esc = 0;
  legmemo_carregar(1);
  legmemo_chave(k1, sizeof k1, "tt1:2:3", "OpenSubtitles v3 12345", "4294967296");
  OK(!strchr(k1, ' '), "no spaces in key");
  OK(!legmemo_buscar(k1, &ms, &esc, &origem), "empty");
  legmemo_guardar(k1, -1300, 1.0, LEGMEMO_MANUAL);
  OK(legmemo_buscar(k1, &ms, &esc, &origem) && ms == -1300 && fabs(esc - 1) < 1e-9 && origem == 1, "saved");
  memset(longa, 'x', sizeof longa - 1); longa[sizeof longa - 1] = 0;
  legmemo_chave(k2, sizeof k2, "tt9", longa, "Movie.2020.1080p.WEB-DL.mkv");
  OK(strlen(k2) < 120, "long part hashed");
  legmemo_guardar(k2, 2350, 25.0 / 23.976, LEGMEMO_AUTO);
  legmemo_guardar(k1, 400, 1.0, LEGMEMO_MANUAL);
  legmemo_carregar(1);
  OK(legmemo_buscar(k1, &ms, NULL, NULL) && ms == 400, "updated and persisted");
  OK(legmemo_buscar(k2, &ms, &esc, &origem) && ms == 2350 && fabs(esc - 25.0 / 23.976) < 2e-6 && origem == 0, "scale persisted");
  { double ini[2] = { 1980.25, 3000 }, ex[2] = { 40.0, -2.5 }, gi[8], ge[8];
    legmemo_guardar_pecas("tt9|x|y", 1500, 1.0, LEGMEMO_AUTO, 2, ini, ex);
    legmemo_carregar(1);
    OK(legmemo_pecas("tt9|x|y", gi, ge) == 2 && fabs(gi[0] - 1980.25) < 1e-6 && fabs(ge[1] + 2.5) < 1e-6,
       "pieces persisted");
    OK(legmemo_buscar("tt9|x|y", &ms, NULL, NULL) && ms == 1500, "key with pieces still found");
    OK(legmemo_pecas(k1, gi, ge) == 0, "no pieces on a plain entry");
    legmemo_guardar("tt9|x|y", 1600, 1.0, LEGMEMO_MANUAL);
    OK(legmemo_pecas("tt9|x|y", gi, ge) == 0, "plain save clears pieces"); }
  for (int i = 0; i < 420; i++) { char k[64]; snprintf(k, sizeof k, "tt%d|a|b", i); legmemo_guardar(k, i, 1, 1); }
  OK(!legmemo_buscar(k1, NULL, NULL, NULL) && legmemo_buscar("tt419|a|b", &ms, NULL, NULL) && ms == 419, "oldest dropped");
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok legmemo\n");
  return 0;
}
