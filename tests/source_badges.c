// Colored source badges and the seeders parser (source_badges.c).
//   bash tests/source_badges.sh
#include <assert.h>
#include "../src/badges.c"
#include "../src/source_badges.c"
#include "../src/pure.c"
// Drawing stubs: this test checks what the badges SAY, not how they look.
TxtLine txt_line(TxtStyle e, const char *s, int r, int g, int b, int a) {
  TxtLine l; (void)e; (void)r; (void)g; (void)b; (void)a; memset(&l, 0, sizeof l);
  l.w = (int)strlen(s) * 10; l.h = 20; return l; }
void txt_draw_alpha(TxtLine l, float x, float y, float a) { (void)l; (void)x; (void)y; (void)a; }
void gfx_color(GfxRect r, float radius, float cr, float cg, float cb, float a) {
  (void)r; (void)radius; (void)cr; (void)cg; (void)cb; (void)a; }
static int has(const SourceBadge *v, int n, const char *t) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].txt, t)) return 1;
  return 0; }
int main(void) {
  SourceBadge v[SOURCE_BADGE_MAX];
  Stream s;
  int n;
  // Torrentio, MediaFusion, Comet
  assert(source_seeders("Silo S02E05 2160p\n\xf0\x9f\x91\xa4 152 \xf0\x9f\x92\xbe 11.2 GB \xe2\x9a\x99\xef\xb8\x8f ThePirateBay") == 152);
  assert(source_seeders("\xf0\x9f\x91\xa4\xef\xb8\x8f 1,204") == 1204);
  assert(source_seeders("\xf0\x9f\x91\xa5 12") == 12);          // Jackettio
  assert(source_seeders("\xf0\x9f\x8c\xb1 40 | 2.1 GB") == 40);  // Prism
  assert(source_seeders("Seeders: 9") == 9);
  assert(source_seeders("1080p | 33 seeds") == 33);
  assert(source_seeders("\xf0\x9f\x91\xa4 0") == 0);
  assert(source_seeders("AIOStreams 1080p WEB-DL 2.1 GB") == -1);
  assert(source_seeders("Overseeders") == -1);
  assert(source_seeders("") == -1 && source_seeders(NULL) == -1);

  memset(&s, 0, sizeof s);
  s.height_px = 2160; s.dolbyVision = 1;
  s.badges = badges_detect("Movie.2160p.BluRay.REMUX.DV.HDR10.TrueHD.Atmos.7.1.HEVC");
  n = source_badges(&s, 0, v, SOURCE_BADGE_MAX);
  assert(has(v, n, "4K") && has(v, n, "Dolby Vision") && has(v, n, "HDR10"));
  assert(has(v, n, "REMUX") && !has(v, n, "BluRay") && has(v, n, "HEVC"));
  assert(v[0].dark == 1);   // gold 4K takes dark ink
  n = source_badges(&s, 1, v, SOURCE_BADGE_MAX);
  assert(has(v, n, "Dolby Atmos") && has(v, n, "7.1"));

  memset(&s, 0, sizeof s);
  s.height_px = 1080;
  s.badges = badges_detect("Show.S01E01.1080p.NF.WEB-DL.DDP5.1.H.264 NFLX");
  n = source_badges(&s, 0, v, SOURCE_BADGE_MAX);
  assert(has(v, n, "1080p") && has(v, n, "WEB-DL") && !has(v, n, "Dolby Vision"));
  n = source_badges(&s, 1, v, SOURCE_BADGE_MAX);
  assert(has(v, n, "DD+") && has(v, n, "5.1") && has(v, n, "Netflix"));

  assert(!badges_has(badges_detect("1080p WEB-DL \xf0\x9f\x92\xbe 5.1 GB"), "c-51"));
  assert(badges_has(badges_detect("x264 AAC5.1"), "c-51"));
  // Size and seeders: unknown stays hidden, never "0 seeders".
  memset(&s, 0, sizeof s);
  assert(source_badges_info(&s, v, 2) == 0);
  s.sizeMB = 11469; s.seeders = 3; s.hasSeeders = 1;
  n = source_badges_info(&s, v, 2);
  assert(n == 2 && !strcmp(v[0].txt, "11.2 GB") && !strcmp(v[1].txt, "3 seeders"));
  assert(v[1].r > 0.8f && v[1].g < 0.4f);   // few seeders: red
  s.seeders = 500;
  n = source_badges_info(&s, v, 2);
  assert(v[1].g > v[1].r);                  // healthy: green
  s.sizeMB = 700;
  source_badges_info(&s, v, 2);
  assert(!strcmp(v[0].txt, "700 MB"));
  { char d[200] = "Silo.2160p.mkv\n\xf0\x9f\x91\xa4 152 \xf0\x9f\x92\xbe 11.2 GB \xe2\x9a\x99\xef\xb8\x8f 1337x";
    source_clear_description(d);
    assert(!strcmp(d, "Silo.2160p.mkv\n\xe2\x9a\x99\xef\xb8\x8f 1337x"));
    strcpy(d, "\xf0\x9f\x91\xa5 12 | 700 MB");
    source_clear_description(d);
    assert(!strcmp(d, "| 700 MB")); }
  puts("fonteselos: PASS (seeders parser, badge families, size/seeders pills)");
  return 0;
}
