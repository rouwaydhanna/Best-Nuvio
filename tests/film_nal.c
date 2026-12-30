// See film_nal.sh. A film taken apart and its pictures made ready, written behind each other.
//   film_nal URL OUT [one]     one: two layers become one
#include "film_mkv.h"
#include "film_nal.h"
#include "film_rpu.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  static FilmMkv m;
  FilmNal f;
  FilmPiece p;
  char why[128];
  int r, n = 0, v = -1;
  if (argc < 3) return 2;
  net_prepare();
  FilmSrc *s = src_open(argv[1], NULL, 32u << 20);
  FILE *out = fopen(argv[2], "wb");
  if (!out || !fm_open(&m, s, NULL, NULL, why, sizeof why)) { printf("no: %s\n", why); return 3; }
  for (int i = 0; i < m.n && v < 0; i++) if (m.t[i].kind == FT_VIDEO) v = i;
  if (!nal_open(&f, strstr(m.t[v].codec, "HEVC") != NULL, m.t[v].priv, m.t[v].nPriv)) { printf("no settings\n"); return 3; }
  // Settings cut short anywhere are refused, not read past.
  for (int cut = 0; cut < m.t[v].nPriv; cut++) {
    FilmNal g;
    uint8_t *c = malloc((size_t)cut + 1);
    memcpy(c, m.t[v].priv, (size_t)cut);
    if (nal_open(&g, f.hevc, c, cut)) { if (f.hevc) printf("took %d of %d bytes\n", cut, m.t[v].nPriv); nal_close(&g); }
    free(c);
  }
  f.toOne = argc > 3;
  fm_want(&m, 1ull << v);
  fm_seek(&m, 0);
  while ((r = fm_next(&m, &p)) >= 0) {
    const uint8_t *b;
    if (!r) { src_wait(s, 50); continue; }
    if (!n) {
      const NalDolby d = nal_dolby(&f, p.data, p.n);
      printf("dolby %d second %d profile %d\n", d.data, d.second, d.profile);
    }
    const size_t k = nal_make(&f, p.data, p.n, p.key, &b);
    fwrite(b, 1, k, out);
    n++;
  }
  printf("%d pictures, %u with Dolby Vision, %u refused\n", n, f.data, f.refused);
  nal_close(&f); fm_close(&m); src_close(s);
  return fclose(out) != 0 || r != -1;
}
