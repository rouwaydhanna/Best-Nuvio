// The key art that Apple's search already brings (trailer_apple.c, chooseInSearch),
// against the real response of /search?searchTerm=Dune%20Part%20Two (23/09).
#define static
#include "../src/trailer_apple.c"
#undef static
#include <assert.h>

char *data_path(char *dst, unsigned size, const char *name_str) { (void)name_str; if (size) dst[0] = 0; return NULL; }
void data_mark_dirty(int light) { (void)light; }
int settings_trailer_quality(void) { return 0; }
char *net_download_with(const char *u, int s, const char *const *c) { (void)u; (void)s; (void)c; return NULL; }

int main(int argc, char **argv) {
  char c[600], id[80], art_img[600];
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
  assert(chooseInSearch(b, "Dune: Part Two", 2024, 0, id, sizeof id, art_img, sizeof art_img) == 1);
  assert(!strcmp(id, "umc.cmc.363aycnv6vy9qgekvew6fveb9"));
  assert(!strcmp(art_img, "https://is1-ssl.mzstatic.com/image/thumb/CjKP9J_FPtPin1VBVU4-mg/{w}x{h}.{f}"));
  printf("ok  apple: Dune: Part Two 2024 -> shelfImageBackground\n");
  // Two "Dune": the year tells them apart (2021 x 1984), and each has its own art.
  assert(chooseInSearch(b, "Dune", 2021, 0, id, sizeof id, art_img, sizeof art_img) == 1);
  assert(strstr(art_img, "oYA7X4qfGYv2Mgr1tqNlzg"));
  assert(chooseInSearch(b, "Dune", 1984, 0, id, sizeof id, art_img, sizeof art_img) == 1);
  assert(strstr(art_img, "3PLzKi40X457Kce0jDUi8Q"));
  printf("ok  apple: mesmo nome, o ano escolhe a arte certa\n");
  // A series with the same name does not match a movie; the wrong year does not match.
  assert(chooseInSearch(b, "Dune: Part Two", 2024, 1, id, sizeof id, art_img, sizeof art_img) == 0 && !art_img[0]);
  assert(chooseInSearch(b, "Dune: Part Two", 2019, 0, id, sizeof id, art_img, sizeof art_img) == 0);
  printf("ok  apple: wrong type and year don't invent art\n");
  free(b);
  printf("trailerapple-arte: tudo ok\n");
  return 0;
}
