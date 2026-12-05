// Decodes a real WebP (collection cover from the Xperience CDN) through the
// system's libwebp, without SDL_image.
#include "../src/webp.h"
#include <assert.h>
#include <stdio.h>
int main(int argc, char **argv) {
  SDL_Surface *s = webp_carregar(argc > 1 ? argv[1] : "tests/amostra.webp");
  assert(s && s->w > 0 && s->h > 0 && s->format->format == SDL_PIXELFORMAT_ABGR8888);
  printf("ok  webp %dx%d\n", s->w, s->h);
  // DOWNSCALED IN THE DECODER: asked at 320 it comes out 320 wide, with the
  // height in proportion, and reports the file's size (1477x980 in the sample).
  { int ow = 0, oh = 0;
    SDL_Surface *r = webp_carregar_larg(argc > 1 ? argv[1] : "tests/amostra.webp", 320, &ow, &oh);
    assert(r && r->w == 320 && ow == s->w && oh == s->h);
    assert(r->h == (oh * 320 + ow / 2) / ow);
    { unsigned char *p = (unsigned char *)r->pixels + (r->h / 2) * r->pitch + (r->w / 2) * 4;
      printf("ok  webp reduzido %dx%d (arquivo %dx%d) pixel central rgba=%d,%d,%d,%d\n",
             r->w, r->h, ow, oh, p[0], p[1], p[2], p[3]);
      assert(p[3] == 255); }
    SDL_FreeSurface(r);
    // Limit larger than the file: comes out whole.
    r = webp_carregar_larg("tests/amostra.webp", 4000, &ow, &oh);
    assert(r && r->w == ow && r->h == oh);
    SDL_FreeSurface(r); }
  // SMALL AVATAR IN THE VARIANTS THE CDN DELIVERS (field log LG 1.4.1-1.4.3,
  // "decode falhou ... magica=52494646"). 64x64 fixtures generated with cwebp and
  // img2webp: red circle with a transparent border in frame 1, opaque
  // blue in frame 2. The animated one only has frame 1: red center, transparent
  // corner — even when the frame comes cropped (60x60 at 2,2).
  { static const char *arqs[] = { "vp8l", "alfa", "anim_lossy", "anim_vp8l" };
    unsigned i;
    for (i = 0; i < sizeof arqs / sizeof *arqs; i++) {
      char cam[96]; int ow = 0, oh = 0;
      SDL_Surface *a;
      unsigned char *c, *k;
      snprintf(cam, sizeof cam, "tests/fixtures/webp/%s.webp", arqs[i]);
      a = webp_carregar_larg(cam, 320, &ow, &oh);
      if (!a) { printf("FALHOU  %s nao decodificou\n", cam); return 1; }
      assert(a->w == 64 && a->h == 64 && ow == 64 && oh == 64);
      c = (unsigned char *)a->pixels + 32 * a->pitch + 32 * 4;
      k = (unsigned char *)a->pixels + 1 * a->pitch + 1 * 4;
      printf("ok  %-10s 64x64 centro rgba=%d,%d,%d,%d canto alfa=%d\n", arqs[i], c[0], c[1], c[2], c[3], k[3]);
      assert(c[0] > 200 && c[2] < 60 && c[3] == 255);   // red: frame 1, not the blue 2
      assert(k[3] == 0);
      SDL_FreeSurface(a);
    } }
  assert(webp_carregar("tests/webp.c") == NULL);   // not a WebP: NULL, quietly
  SDL_FreeSurface(s);
  puts("webp: tudo ok");
  return 0;
}
