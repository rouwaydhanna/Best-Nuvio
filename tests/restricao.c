// Age-rating limit (src/restricao.c): rating parsing and blocking.
#include "../src/restricao.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *guardado;
int dados_gravar(const char *n, const char *c) { (void)n; free(guardado); guardado = strdup(c); return 1; }
char *dados_ler(const char *n) { (void)n; return guardado ? strdup(guardado) : NULL; }
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  OK(restricao_idade("PG-13") == 13, "PG-13");
  OK(restricao_idade("tv-ma") == 17, "TV-MA");
  OK(restricao_idade("L") == 0, "L");
  OK(restricao_idade(" 16 ") == 16, "16");
  OK(restricao_idade("FSK 12") == 12, "FSK 12");
  OK(restricao_idade("18+") == 18, "18+");
  OK(restricao_idade("") == -1 && restricao_idade(NULL) == -1, "empty");
  OK(restricao_idade("NR") == -1, "NR");
  restricao_carregar(2);
  OK(restricao_limite() == 0 && !restricao_bloqueia("R"), "no limit by default");
  restricao_definir(3);   // up to 12
  OK(restricao_bloqueia("PG-13") && restricao_bloqueia("R") && !restricao_bloqueia("12"), "up to 12");
  OK(!restricao_bloqueia(NULL) && !restricao_bloqueia("NR"), "unknown not blocked");
  restricao_carregar(2);
  OK(restricao_limite() == 3, "persisted");
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok restricao\n");
  return 0;
}
