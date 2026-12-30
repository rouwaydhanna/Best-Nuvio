// See film_mat.sh.   film_mat URL OUT
#include "film_mkv.h"
#include "film_mat.h"
#include "net.h"
#include <stdio.h>
#include <string.h>

static int64_t due = -1;
static int n, late;
static int out(void *u, const uint8_t *burst, int64_t ns) {
  if (due >= 0 && ns != due) late++;
  due = ns + MAT_NS; n++;
  return fwrite(burst, MAT_BURST, 1, u) == 1;
}
int main(int argc, char **argv) {
  static FilmMkv m;
  static FilmMat mat;
  FilmPiece p;
  char why[128];
  int r, t = -1, units = 0;
  if (argc < 3) return 2;
  net_prepare();
  FilmSrc *s = src_open(argv[1], NULL, 32u << 20);
  FILE *f = fopen(argv[2], "wb");
  if (!f || !fm_open(&m, s, NULL, NULL, why, sizeof why)) { printf("no: %s\n", why); return 3; }
  for (int i = 0; i < m.n && t < 0; i++) if (!strcmp(m.t[i].codec, "A_TRUEHD")) t = i;
  fm_want(&m, 1ull << t);
  fm_seek(&m, 0);
  mat_start(&mat);
  while ((r = fm_next(&m, &p)) >= 0) {
    if (!r) { src_wait(s, 50); continue; }
    if (!units && !mat_begins(p.data, p.n)) { printf("does not begin with a head\n"); return 3; }
    if (!mat_put(&mat, p.data, p.n, p.ns, out, f)) { printf("refused unit %d\n", units); return 3; }
    units++;
  }
  printf("%d units, %d bursts, %d at odd times, %u odd stamps\n", units, n, late, mat.odd);
  fm_close(&m); src_close(s);
  return fclose(f) != 0;
}
