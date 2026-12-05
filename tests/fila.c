// Watch queue (src/fila.c): add/remove, order, next, binge flag, persistence.
#include "../src/fila.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *guardado;
int dados_gravar(const char *n, const char *c) { (void)n; free(guardado); guardado = strdup(c); return 1; }
char *dados_ler(const char *n) { (void)n; return guardado ? strdup(guardado) : NULL; }
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  fila_carregar(1);
  OK(fila_n() == 0 && !fila_proximo(NULL), "starts empty");
  OK(fila_alternar("tt001", "movie", "A\tB"), "add 1");
  OK(fila_alternar("tt002:1:2", "series", "S"), "add 2 (episode id keeps the title id)");
  OK(!fila_alternar("x", "movie", "bad"), "non-IMDb refused");
  OK(fila_n() == 2 && fila_tem("tt002") && !strcmp(fila_item(1)->imdb, "tt002"), "order and ids");
  OK(!strcmp(fila_item(0)->titulo, "A B"), "tabs stripped");
  OK(!strcmp(fila_proximo("tt001")->imdb, "tt002"), "next skips current");
  fila_definir_maratona(1);
  fila_carregar(1);
  OK(fila_n() == 2 && fila_maratona(), "persisted");
  OK(!fila_alternar("tt001", "movie", "A"), "toggle removes");
  OK(fila_n() == 1 && !strcmp(fila_proximo(NULL)->imdb, "tt002"), "after remove");
  fila_limpar();
  OK(fila_n() == 0, "clear");
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok fila\n");
  return 0;
}
