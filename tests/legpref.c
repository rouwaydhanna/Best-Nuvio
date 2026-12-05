// Subtitle choice per title (src/legpref.c).
#include "../src/legpref.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *guardado;
int dados_gravar(const char *n, const char *c) { (void)n; free(guardado); guardado = strdup(c); return 1; }
char *dados_ler(const char *n) { (void)n; return guardado ? strdup(guardado) : NULL; }
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  legpref_carregar(1);
  OK(!legpref_do_titulo("tt1"), "empty");
  legpref_guardar("tt1:2:3", "en");
  OK(legpref_do_titulo("tt1") && !strcmp(legpref_do_titulo("tt1:5:1"), "en"), "series-wide");
  legpref_guardar("tt1", "none");
  legpref_guardar("tt9", "pt-br");
  legpref_carregar(1);
  OK(!strcmp(legpref_do_titulo("tt1"), "none") && !strcmp(legpref_do_titulo("tt9"), "pt-br"), "persisted");
  for (int i = 0; i < 320; i++) { char id[16]; snprintf(id, sizeof id, "tt%d", 1000 + i); legpref_guardar(id, "fr"); }
  OK(!legpref_do_titulo("tt1") && legpref_do_titulo("tt1319"), "oldest dropped when full");
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok legpref\n");
  return 0;
}
