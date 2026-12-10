// Colored source badges and the seeders parser (fonteselos.c).
//   bash tests/fonteselos.sh
#include <assert.h>
#include "../src/badges.c"
#include "../src/fonteselos.c"
#include "../src/puros.c"
// Drawing stubs: this test checks what the badges SAY, not how they look.
TxtLinha txt_linha(TxtEstilo e, const char *s, int r, int g, int b, int a) {
  TxtLinha l; (void)e; (void)r; (void)g; (void)b; (void)a; memset(&l, 0, sizeof l);
  l.w = (int)strlen(s) * 10; l.h = 20; return l; }
void txt_desenhar_alpha(TxtLinha l, float x, float y, float a) { (void)l; (void)x; (void)y; (void)a; }
void gfx_cor(GfxRect r, float raio, float cr, float cg, float cb, float a) {
  (void)r; (void)raio; (void)cr; (void)cg; (void)cb; (void)a; }
static int tem(const FonteSelo *v, int n, const char *t) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].txt, t)) return 1;
  return 0; }
int main(void) {
  FonteSelo v[FONTESELO_MAX];
  Stream s;
  int n;
  // Torrentio, MediaFusion, Comet
  assert(fonte_seeders("Silo S02E05 2160p\n\xf0\x9f\x91\xa4 152 \xf0\x9f\x92\xbe 11.2 GB \xe2\x9a\x99\xef\xb8\x8f ThePirateBay") == 152);
  assert(fonte_seeders("\xf0\x9f\x91\xa4\xef\xb8\x8f 1,204") == 1204);
  assert(fonte_seeders("\xf0\x9f\x91\xa5 12") == 12);          // Jackettio
  assert(fonte_seeders("\xf0\x9f\x8c\xb1 40 | 2.1 GB") == 40);  // Prism
  assert(fonte_seeders("Seeders: 9") == 9);
  assert(fonte_seeders("1080p | 33 seeds") == 33);
  assert(fonte_seeders("\xf0\x9f\x91\xa4 0") == 0);
  assert(fonte_seeders("AIOStreams 1080p WEB-DL 2.1 GB") == -1);
  assert(fonte_seeders("Overseeders") == -1);
  assert(fonte_seeders("") == -1 && fonte_seeders(NULL) == -1);

  memset(&s, 0, sizeof s);
  s.altura = 2160; s.dolbyVision = 1;
  s.badges = badges_detectar("Movie.2160p.BluRay.REMUX.DV.HDR10.TrueHD.Atmos.7.1.HEVC");
  n = fonte_selos(&s, 0, v, FONTESELO_MAX);
  assert(tem(v, n, "4K") && tem(v, n, "Dolby Vision") && tem(v, n, "HDR10"));
  assert(tem(v, n, "REMUX") && !tem(v, n, "BluRay") && tem(v, n, "HEVC"));
  assert(v[0].escuro == 1);   // gold 4K takes dark ink
  n = fonte_selos(&s, 1, v, FONTESELO_MAX);
  assert(tem(v, n, "Dolby Atmos") && tem(v, n, "7.1"));

  memset(&s, 0, sizeof s);
  s.altura = 1080;
  s.badges = badges_detectar("Show.S01E01.1080p.NF.WEB-DL.DDP5.1.H.264 NFLX");
  n = fonte_selos(&s, 0, v, FONTESELO_MAX);
  assert(tem(v, n, "1080p") && tem(v, n, "WEB-DL") && !tem(v, n, "Dolby Vision"));
  n = fonte_selos(&s, 1, v, FONTESELO_MAX);
  assert(tem(v, n, "DD+") && tem(v, n, "5.1") && tem(v, n, "Netflix"));

  assert(!badges_tem(badges_detectar("1080p WEB-DL \xf0\x9f\x92\xbe 5.1 GB"), "c-51"));
  assert(badges_tem(badges_detectar("x264 AAC5.1"), "c-51"));
  // Size and seeders: unknown stays hidden, never "0 seeders".
  memset(&s, 0, sizeof s);
  assert(fonte_selos_info(&s, v, 2) == 0);
  s.tamanhoMB = 11469; s.seeders = 3; s.temSeeders = 1;
  n = fonte_selos_info(&s, v, 2);
  assert(n == 2 && !strcmp(v[0].txt, "11.2 GB") && !strcmp(v[1].txt, "3 seeders"));
  assert(v[1].r > 0.8f && v[1].g < 0.4f);   // few seeders: red
  s.seeders = 500;
  n = fonte_selos_info(&s, v, 2);
  assert(v[1].g > v[1].r);                  // healthy: green
  s.tamanhoMB = 700;
  fonte_selos_info(&s, v, 2);
  assert(!strcmp(v[0].txt, "700 MB"));
  { char d[200] = "Silo.2160p.mkv\n\xf0\x9f\x91\xa4 152 \xf0\x9f\x92\xbe 11.2 GB \xe2\x9a\x99\xef\xb8\x8f 1337x";
    fonte_limpar_descricao(d);
    assert(!strcmp(d, "Silo.2160p.mkv\n\xe2\x9a\x99\xef\xb8\x8f 1337x"));
    strcpy(d, "\xf0\x9f\x91\xa5 12 | 700 MB");
    fonte_limpar_descricao(d);
    assert(!strcmp(d, "| 700 MB")); }
  puts("fonteselos: PASS (seeders parser, badge families, size/seeders pills)");
  return 0;
}
