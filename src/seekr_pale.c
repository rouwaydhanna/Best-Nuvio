// See seekr_pale.h.
#include "seekr_pale.h"
#include <math.h>
#include <pthread.h>

#define STEP  3          // every third pixel of every third line is plenty
#define WHITE 217        // as HDR this would be 2500 nits
#define OUT   1024

void pale_count(PaleCount *c, const unsigned char *px, int w, int h, int pitch) {
  for (int y = 0; y < h; y += STEP) {
    const unsigned char *p = px + (long)y * pitch;
    for (int x = 0; x < w; x += STEP, p += 4 * STEP) {
      int hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1];
      if (p[2] > hi) hi = p[2];
      if (p[2] < lo) lo = p[2];
      if (hi < 40) continue;          // black bars, and darkness has no color either way
      c->lit++; c->white += hi >= WHITE; c->color += (double)(hi - lo) / hi;
    }
  }
}
int pale_is(const PaleCount *c) {
  return c->lit > 20000 && c->white * 10000 < c->lit && c->color < .25 * (double)c->lit;
}

static float nits[256];                   // of an HDR number (SMPTE ST 2084), 1 = 100 nits
static unsigned char shown[OUT + 1];      // of the root of the light that is to come out
static void tables(void) {
  const double m1 = 2610 / 16384., m2 = 2523 / 32., c1 = 3424 / 4096., c2 = 2413 / 128., c3 = 2392 / 128.;
  for (int i = 0; i < 256; i++) {
    double e = pow(i / 255., 1 / m2), over = e - c1;
    nits[i] = over <= 0 ? 0 : (float)(100 * pow(over / (c2 - c3 * e), 1 / m1));
  }
  for (int i = 0; i <= OUT; i++) shown[i] = (unsigned char)(255 * pow((double)i / OUT, 2 / 2.2) + .5);
}
// HDR's wide colors to ordinary ones, and what is brighter than paper bends towards white,
// all three by the same amount so that the color stays.
static void fix(unsigned char *p) {
  const float r = nits[p[0]], g = nits[p[1]], b = nits[p[2]];
  float o[3] = { 1.6605f * r - .5876f * g - .0728f * b, -.1246f * r + 1.1329f * g - .0083f * b, -.0182f * r - .1006f * g + 1.1187f * b };
  float top = o[0] > o[1] ? o[0] : o[1], by = 1;
  if (o[2] > top) top = o[2];
  if (top > .5f) by = (.5f + .5f * (1 - expf(-(top - .5f) * 2))) / top;
  for (int i = 0; i < 3; i++) {
    float v = o[i] > 0 ? o[i] * by : 0;
    p[i] = shown[(int)(sqrtf(v < 1 ? v : 1) * OUT + .5f)];
  }
}
static pthread_once_t once = PTHREAD_ONCE_INIT;
void pale_fix(unsigned char *px, int w, int h, int pitch) {
  pthread_once(&once, tables);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) fix(px + (long)y * pitch + x * 4);
}
void pale_fix_color(unsigned char rgb[3]) { pthread_once(&once, tables); fix(rgb); }
