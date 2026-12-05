// The key art that Apple's search already brings (trailerapple.c, escolherNaBusca),
// against the real response of /search?searchTerm=Dune%20Part%20Two (23/09).
#define static
#include "../src/trailerapple.c"
#undef static
#include <assert.h>

char *dados_caminho(char *dst, unsigned tam, const char *nome) { (void)nome; if (tam) dst[0] = 0; return NULL; }
void dados_marcar_sujo(int leve) { (void)leve; }
int ajustes_trailer_qualidade(void) { return 0; }
char *rede_baixar_com(const char *u, int s, const char *const *c) { (void)u; (void)s; (void)c; return NULL; }

int main(int argc, char **argv) {
  char c[600], id[80], arte[600];
  FILE *f;
  long n;
  char *b;
  snprintf(c, sizeof c, "%s/apple_busca_dune_part_two.json", argc > 1 ? argv[1] : "tests/fixtures/arte");
  f = fopen(c, "rb");
  assert(f);
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  assert(fread(b, 1, (size_t)n, f) == (size_t)n); b[n] = 0; fclose(f);
  // The same movie appears on two shelves: it is still ONE candidate.
  assert(escolherNaBusca(b, "Dune: Part Two", 2024, 0, id, sizeof id, arte, sizeof arte) == 1);
  assert(!strcmp(id, "umc.cmc.363aycnv6vy9qgekvew6fveb9"));
  assert(!strcmp(arte, "https://is1-ssl.mzstatic.com/image/thumb/CjKP9J_FPtPin1VBVU4-mg/{w}x{h}.{f}"));
  printf("ok  apple: Dune: Part Two 2024 -> shelfImageBackground\n");
  // Two "Dune": the year tells them apart (2021 x 1984), and each has its own art.
  assert(escolherNaBusca(b, "Dune", 2021, 0, id, sizeof id, arte, sizeof arte) == 1);
  assert(strstr(arte, "oYA7X4qfGYv2Mgr1tqNlzg"));
  assert(escolherNaBusca(b, "Dune", 1984, 0, id, sizeof id, arte, sizeof arte) == 1);
  assert(strstr(arte, "3PLzKi40X457Kce0jDUi8Q"));
  printf("ok  apple: mesmo nome, o ano escolhe a arte certa\n");
  // A series with the same name does not match a movie; the wrong year does not match.
  assert(escolherNaBusca(b, "Dune: Part Two", 2024, 1, id, sizeof id, arte, sizeof arte) == 0 && !arte[0]);
  assert(escolherNaBusca(b, "Dune: Part Two", 2019, 0, id, sizeof id, arte, sizeof arte) == 0);
  printf("ok  apple: tipo e ano errados nao inventam arte\n");
  free(b);
  printf("trailerapple-arte: tudo ok\n");
  return 0;
}
