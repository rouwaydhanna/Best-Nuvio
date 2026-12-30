// See film_rpu.sh.
#include "film_rpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int unit(FILE *f, uint8_t *b) {
  const int lo = fgetc(f), hi = fgetc(f);
  if (hi < 0) return -1;
  const int n = lo | hi << 8;
  return fread(b, 1, n, f) == (size_t)n ? n : -1;
}
// Zeros behind the end mean nothing; the library keeps them, this file leaves them out.
static int trimmed(const uint8_t *b, int n) { while (n && !b[n - 1]) n--; return n; }

int main(int argc, char **argv) {
  static uint8_t in[65536], want[65536], got[RPU_MAX];
  int n, good = 0, none = 0, wrong = 0;
  FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
  if (!f) return 2;
  for (int at = 0; (n = unit(f, in)) >= 0; at++) {
    const int w = trimmed(want, unit(f, want)), g = rpu_to_81(in, n, got, sizeof got);
    const int was = rpu_profile(in, n), is = g ? rpu_profile(got, g) : 0;
    if (g && ((was != 7 && was != 8) || is != 8)) { wrong++; printf("%d: profile %d became %d\n", at, was, is); }
    if (g == w && !memcmp(got, want, (size_t)w)) { if (w) good++; else none++; }
    else { wrong++; printf("%d: %d bytes became %d, the library makes %d\n", at, n, g, w); }
    // Any damage must be seen, never read past the end or written past the room there is.
    for (int cut = 0; cut < n; cut += 7) {
      uint8_t *copy = malloc((size_t)cut + 1);
      memcpy(copy, in, (size_t)cut);
      rpu_to_81(copy, cut, got, sizeof got);
      free(copy);
      in[cut] ^= 0x10;
      if (cut > 2 && cut < trimmed(in, n) - 1 && rpu_to_81(in, n, got, sizeof got)) { wrong++; printf("%d: byte %d is wrong and it did not see it\n", at, cut); }
      in[cut] ^= 0x10;
    }
    if (g > 0 && rpu_to_81(in, n, want, g - 1)) { wrong++; printf("%d: wrote more than there is room for\n", at); }
  }
  fclose(f);
  printf("%d converted as the library does, %d refused as it does, %d wrong\n", good, none, wrong);
  return wrong || !good;
}
