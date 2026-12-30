// Preview pictures cut from an HDR film as they were (src/seekr_pale.c): told from ordinary
// ones, and given their color back.
#include "../src/seekr_pale.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 960, H = 540 };
static unsigned char px[W * H * 4], was[W * H * 4];
static int failures;
static void ok(int yes, const char *what) { printf("  %-70s %s\n", what, yes ? "ok" : "FAILED"); failures += !yes; }

static double pq(double nits) {
  double y = pow(nits / 10000, 2610 / 16384.);
  return pow((3424 / 4096. + 2413 / 128. * y) / (1 + 2392 / 128. * y), 2523 / 32.);
}
// 48 patches of many colors, light and dark, with black bars above and below. `stops` darker.
static void film(double stops, int credits) {
  srand(7);
  static unsigned char c[48][3];
  for (int i = 0; i < 48; i++) {
    double hue = i / 48. * 6, s = .05 + .08 * (i % 8), v = (.12 + .88 * ((i * 7) % 48) / 47.) * pow(2, -stops / 2.2);
    for (int k = 0; k < 3; k++) { double f = fmod(5 - 2 * k + hue, 6), m = fmax(0, fmin(1, fmin(f, 4 - f))); c[i][k] = (unsigned char)(255 * v * (1 - s * m)); }
  }
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    unsigned char *p = px + (y * W + x) * 4;
    int bar = y < 60 || y >= H - 60, word = credits && y > 240 && y < 250 && x > 300 && x < 500;
    for (int k = 0; k < 3; k++) p[k] = bar ? 0 : word ? 235 : c[(y - 60) / 70 * 8 % 48 + x / 120][k];
    p[3] = 255;
  }
  memcpy(was, px, sizeof px);
}
static void asHdr(void) {
  static const double M[3][3] = { { .6274, .3293, .0433 }, { .0691, .9195, .0114 }, { .0164, .0880, .8956 } };
  for (int i = 0; i < W * H; i++) {
    double l[3];
    for (int k = 0; k < 3; k++) l[k] = 100 * pow(px[i * 4 + k] / 255., 2.2);
    for (int k = 0; k < 3; k++) { double n = M[k][0] * l[0] + M[k][1] * l[1] + M[k][2] * l[2]; px[i * 4 + k] = (unsigned char)(n <= 0 ? 0 : 255 * pq(n) + .5); }
  }
}
static int pale(void) { PaleCount c = { 0 }; pale_count(&c, px, W, H, W * 4); printf("      %lu lit, %lu near white, color %.2f\n", c.lit, c.white, c.lit ? c.color / c.lit : 0); return pale_is(&c); }

int main(int argc, char **argv) {
  if (argc == 5) {
    int w = atoi(argv[2]), h = atoi(argv[3]);
    unsigned char *b = malloc((size_t)w * h * 4);
    FILE *f = fopen(argv[1], "rb");
    PaleCount c = { 0 };
    if (!b || !f || fread(b, 4, (size_t)w * h, f) != (size_t)w * h) return 2;
    fclose(f);
    pale_count(&c, b, w, h, w * 4);
    printf("pale %d: %.4f%% near white, color %.2f\n", pale_is(&c), 100. * c.white / c.lit, c.color / c.lit);
    pale_fix(b, w, h, w * 4);
    if (!(f = fopen(argv[4], "wb"))) return 2;
    fwrite(b, 4, (size_t)w * h, f); fclose(f);
    return 0;
  }
  film(0, 0); ok(!pale(), "an ordinary film stays as it is");
  film(2, 1); ok(!pale(), "a dark one with a few white words too");
  film(0, 1); asHdr(); ok(pale(), "HDR shown as it was is found");
  { double off = 0; int worst = 0;
    pale_fix(px, W, H, W * 4);
    for (int i = 0; i < W * H * 4; i++) { int d = abs(px[i] - was[i]); off += d; if (d > worst) worst = d; }
    printf("      off by %.1f of 255, at most %d\n", off / (W * H * 4), worst);
    // The very bright gives way a little for what HDR has above it.
    ok(off / (W * H * 4) < 8 && worst < 40, "and gets its colors back"); }
  { unsigned char c[3] = { 0, 0, 0 }, g[3] = { 130, 130, 130 };
    pale_fix_color(c); pale_fix_color(g);
    ok(!c[0] && !c[1] && !c[2], "black stays black");
    ok(abs(g[0] - g[1]) < 3 && abs(g[1] - g[2]) < 3 && g[0] > 200, "gray stays gray, and paper is white again"); }
  memset(px, 0, sizeof px); ok(!pale(), "nothing but black says nothing");
  printf(failures ? "%d FAILED\n" : "seekr_pale: ok\n", failures);
  return failures != 0;
}
