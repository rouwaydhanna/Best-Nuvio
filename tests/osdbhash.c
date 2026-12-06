// OpenSubtitles movie hash (src/osdbhash.c), against a direct computation.
#include "../src/osdbhash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int falhas;
#define OK(c, m) do { if (!(c)) { printf("FALHOU: %s\n", m); falhas++; } } while (0)
int main(void) {
  static unsigned char ini[OSDB_BLOCO], fim[OSDB_BLOCO];
  char h[17];
  unsigned long long esperado = 0, tam = 5368709120ULL;   // 5 GiB: past 32 bits
  for (int i = 0; i < OSDB_BLOCO; i++) { ini[i] = (unsigned char)(i * 7 + 3); fim[i] = (unsigned char)(255 - i % 251); }
  esperado = tam;
  for (int i = 0; i < OSDB_BLOCO; i += 8) {
    unsigned long long a = 0, b = 0;
    for (int k = 0; k < 8; k++) { a |= (unsigned long long)ini[i + k] << (8 * k); b |= (unsigned long long)fim[i + k] << (8 * k); }
    esperado += a + b;
  }
  osdb_hash(ini, sizeof ini, fim, sizeof fim, tam, h);
  { char e[17]; snprintf(e, sizeof e, "%016llx", esperado);
    OK(!strcmp(h, e), "matches the reference sum"); }
  memset(ini, 0, sizeof ini); memset(fim, 0, sizeof fim);
  osdb_hash(ini, sizeof ini, fim, sizeof fim, 131072, h);
  OK(!strcmp(h, "0000000000020000"), "zero blocks give the size");
  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ok osdbhash\n");
  return 0;
}
