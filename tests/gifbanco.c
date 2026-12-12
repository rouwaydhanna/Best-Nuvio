// BENCH OF THE GIF DECODER ON THE MAC (tests/gifbanco.sh, #84).
//
//   gifbanco <file.gif> <card width> [frames.rgba from ffmpeg]
//
// Measures what the decode thread spends per frame — on the whole logical screen and
// reduced to the card — against the delay the GIF itself asks for. With the third
// argument (the frames composed by ffmpeg, `-f rawvideo -pix_fmt rgba`),
// it also checks the first loop pixel by pixel against another decoder.
#include "../src/gif.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static unsigned char *read_in(const char *c, size_t *n) {
  FILE *f = fopen(c, "rb");
  unsigned char *b;
  long t;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); t = ftell(f); rewind(f);
  b = (unsigned char *)malloc((size_t)t);
  *n = b ? fread(b, 1, (size_t)t, f) : 0;
  fclose(f);
  return b;
}

// Tres voltas; devolve ms por quadro.
static double measure(const char *c, int sw, int sh, int *nq, int *nominal) {
  size_t n;
  unsigned char *b = read_in(c, &n);
  GifDec *d = gif_dec_open(b, n, sw, sh);
  double t0, t;
  int i, y0, y1, total;
  if (!d) { fprintf(stderr, "couldn't open %s\n", c); exit(1); }
  *nq = gif_dec_frames(d);
  *nominal = 0;
  for (i = 0; i < *nq; i++) *nominal += gif_dec_delay(d, i);
  total = *nq * 3;
  t0 = now();
  for (i = 0; i < total; i++) gif_dec_next(d, &y0, &y1);
  t = now() - t0;
  gif_dec_close(d);
  return t / total;
}

int main(int argc, char **argv) {
  int tw, th, sw, sh, nq, nominal;
  double whole, reduced;
  size_t n;
  unsigned char *b;
  if (argc < 3) { fprintf(stderr, "usage: gifbanco file.gif width [ref.rgba]\n"); return 2; }
  b = read_in(argv[1], &n);
  if (!b || n < 10) return 1;
  tw = b[6] | (b[7] << 8); th = b[8] | (b[9] << 8);
  free(b);
  gif_size_out(tw, th, atoi(argv[2]), &sw, &sh);
  whole = measure(argv[1], tw, th, &nq, &nominal);
  reduced = measure(argv[1], sw, sh, &nq, &nominal);
  printf("%-10s %3d quadros %dx%d -> %dx%d  nominal %5d ms/volta (%.1f ms/quadro)  "
         "decode %.2f ms/quadro inteiro, %.2f reduzido  => volta em %.0f ms de CPU\n",
         strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1], nq, tw, th, sw, sh,
         nominal, (double)nominal / nq, whole, reduced, reduced * nq);

  if (argc > 3) {
    size_t rn, frame_ = (size_t)tw * th * 4, dif = 0, tot = 0;
    unsigned char *ref = read_in(argv[3], &rn);
    GifDec *d;
    int i, y0, y1;
    b = read_in(argv[1], &n);
    d = gif_dec_open(b, n, tw, th);
    if (!ref || !d) return 1;
    for (i = 0; i < nq && (size_t)(i + 1) * frame_ <= rn; i++) {
      const unsigned char *a = gif_dec_composite(d), *r = ref + (size_t)i * frame_;
      size_t k;
      gif_dec_next(d, &y0, &y1);
      for (k = 0; k < frame_; k += 4) {
        int alphaA = a[k + 3] > 127, alphaR = r[k + 3] > 127;
        tot++;
        if (alphaA != alphaR || (alphaA && memcmp(a + k, r + k, 3))) dif++;
      }
    }
    printf("           conferido contra o ffmpeg: %d quadros, %zu de %zu pixels diferentes\n", i, dif, tot);
    gif_dec_close(d);
    free(ref);
    if (dif) return 1;
  }
  return 0;
}
