// OpenSubtitles movie hash (src/osdbhash.c), against a direct computation.
#include "../src/osdbhash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } } while (0)
int main(void) {
  static unsigned char ini[OSDB_BLOCK], end_pos[OSDB_BLOCK];
  char h[17];
  unsigned long long expected = 0, size = 5368709120ULL;   // 5 GiB: past 32 bits
  for (int i = 0; i < OSDB_BLOCK; i++) { ini[i] = (unsigned char)(i * 7 + 3); end_pos[i] = (unsigned char)(255 - i % 251); }
  expected = size;
  for (int i = 0; i < OSDB_BLOCK; i += 8) {
    unsigned long long a = 0, b = 0;
    for (int k = 0; k < 8; k++) { a |= (unsigned long long)ini[i + k] << (8 * k); b |= (unsigned long long)end_pos[i + k] << (8 * k); }
    expected += a + b;
  }
  osdb_hash(ini, sizeof ini, end_pos, sizeof end_pos, size, h);
  { char e[17]; snprintf(e, sizeof e, "%016llx", expected);
    OK(!strcmp(h, e), "matches the reference sum"); }
  memset(ini, 0, sizeof ini); memset(end_pos, 0, sizeof end_pos);
  osdb_hash(ini, sizeof ini, end_pos, sizeof end_pos, 131072, h);
  OK(!strcmp(h, "0000000000020000"), "zero blocks give the size");
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ok osdbhash\n");
  return 0;
}
