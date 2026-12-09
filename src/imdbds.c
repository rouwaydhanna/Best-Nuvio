// IMDb RATINGS FROM IMDb's OWN DAILY DATASET (1.6.10). See imdbds.h.
#include "imdbds.h"
#include "rede.h"
#include "dados.h"
#include <SDL2/SDL.h>
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#ifndef DS_URL
#define DS_URL     "https://datasets.imdbws.com/title.ratings.tsv.gz"
#endif
#define DS_ARQ     "imdb-notas.bin"
#define DS_VALIDO  (3L * 86400L)   // IMDb refreshes it daily; three days is fine
#define DS_FALHA   (30L * 60L)     // failed download: try again in 30 minutes
#define DS_REG     5               // record: uint32 id (little endian) + uint8 rating

static SDL_mutex *mtx;            // guards the open file and the state
static SDL_mutex *mtxBaixar;      // one download at a time
static FILE *arq;
static long nReg;
static int estado;                // IMDBDS_*
static long ultimaFalha;

// LOOKUP CACHE (1.6.14): the badges on Home, Library, Schedule and the
// title page ask every frame, and a lookup in the file is ~21 seeks. Each id
// is searched once; the answer (rating, or "not in the file") stays here
// until a newer file is loaded. Open addressing, overwrite on collision.
#define DS_CACHE 4096
static unsigned cacheId[DS_CACHE];
static unsigned char cacheNota[DS_CACHE];
static Uint32 ultimaChecagem;
static int pedindo;

static void trancar(void) { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destrancar(void) { SDL_UnlockMutex(mtx); }

static int caminho(char *dst, unsigned tam, const char *nome) {
  return dados_caminho(dst, tam, nome) != NULL;
}

static int cmp64(const void *a, const void *b) {
  unsigned long long x = *(const unsigned long long *)a, y = *(const unsigned long long *)b;
  return x < y ? -1 : x > y;
}

// "tt0903747" -> 903747; 0 when it is not an IMDb id.
unsigned imdbds_id(const char *tt) {
  unsigned v = 0;
  int k = 2;
  if (!tt || tt[0] != 't' || tt[1] != 't') return 0;
  for (; tt[k] >= '0' && tt[k] <= '9'; k++) v = v * 10u + (unsigned)(tt[k] - '0');
  return k > 2 ? v : 0;
}

// Parses the inflated TSV ("tconst\taverageRating\tnumVotes") into packed
// (id << 8 | rating) values. Exposed for tests through imdbds_ler_tsv.
long imdbds_ler_tsv(const char *tsv, size_t n, unsigned long long *out, long max) {
  const char *p = tsv, *fim = tsv + n;
  long q = 0;
  while (p < fim && q < max) {
    const char *nl = memchr(p, '\n', (size_t)(fim - p));
    const char *lf = nl ? nl : fim;
    if (lf - p > 4 && p[0] == 't' && p[1] == 't') {
      unsigned id = 0;
      const char *c = p + 2;
      while (c < lf && *c >= '0' && *c <= '9') id = id * 10u + (unsigned)(*c++ - '0');
      if (c < lf && *c == '\t') {
        int inteiro = 0, dec = 0;
        c++;
        while (c < lf && *c >= '0' && *c <= '9') inteiro = inteiro * 10 + (*c++ - '0');
        if (c < lf && *c == '.') { c++; if (c < lf && *c >= '0' && *c <= '9') dec = *c - '0'; }
        if (id > 0 && inteiro <= 10)
          out[q++] = ((unsigned long long)id << 8) | (unsigned)(inteiro * 10 + dec);
      }
    }
    p = lf + 1;
  }
  return q;
}

static void abrirArquivo(void) {
  char c[600];
  struct stat st;
  if (arq) { fclose(arq); arq = NULL; }
  nReg = 0;
  memset(cacheId, 0, sizeof cacheId);
  if (!caminho(c, sizeof c, DS_ARQ) || stat(c, &st) != 0 || st.st_size < DS_REG) return;
  arq = fopen(c, "rb");
  if (arq) { nReg = (long)(st.st_size / DS_REG); estado = IMDBDS_PRONTO; }
}

static long idadeArquivo(void) {
  char c[600];
  struct stat st;
  if (!caminho(c, sizeof c, DS_ARQ) || stat(c, &st) != 0) return -1;
  return (long)time(NULL) - (long)st.st_mtime;
}

// Downloads, inflates, sorts and writes the file. Called with mtxBaixar held.
static int baixar(void) {
  long n = 0, cap = 1800000, q = 0;
  char *gz;
  unsigned long long *v;
  z_stream z;
  char *tsv = NULL;
  size_t tsvCap = 0, tsvN = 0;
  int r, ok = 0;
  Uint32 t0 = SDL_GetTicks();
  printf("[imdbds] baixando %s\n", DS_URL); fflush(stdout);
  gz = rede_baixar_bin(DS_URL, 180, &n);
  if (!gz || n < 1000) {
    printf("[imdbds] download falhou (%ld bytes)\n", n); fflush(stdout);
    free(gz); return 0;
  }
  memset(&z, 0, sizeof z);
  if (inflateInit2(&z, 16 + 15) != Z_OK) { free(gz); return 0; }
  tsvCap = (size_t)n * 4 + (1u << 20);
  tsv = malloc(tsvCap);
  z.next_in = (Bytef *)gz; z.avail_in = (uInt)n;
  do {
    if (!tsv) break;
    if (tsvCap - tsvN < (1u << 20)) {
      char *t2 = realloc(tsv, tsvCap * 2);
      if (!t2) { free(tsv); tsv = NULL; break; }
      tsv = t2; tsvCap *= 2;
    }
    z.next_out = (Bytef *)(tsv + tsvN); z.avail_out = (uInt)(tsvCap - tsvN);
    r = inflate(&z, Z_NO_FLUSH);
    tsvN = tsvCap - z.avail_out;
  } while (r == Z_OK);
  inflateEnd(&z);
  free(gz);
  if (!tsv || r != Z_STREAM_END) {
    printf("[imdbds] gzip invalido (%d)\n", r); fflush(stdout);
    free(tsv); return 0;
  }
  // Up to ~1.6M titles; the vector grows if IMDb ever has more.
  for (;;) {
    v = malloc((size_t)cap * sizeof *v);
    if (!v) break;
    q = imdbds_ler_tsv(tsv, tsvN, v, cap);
    if (q < cap) break;
    free(v); v = NULL; cap *= 2;
  }
  free(tsv);
  if (!v || q < 1000) { free(v); return 0; }
  qsort(v, (size_t)q, sizeof *v, cmp64);
  { char c[600], tmp[620];
    FILE *f;
    long i;
    if (caminho(c, sizeof c, DS_ARQ)) {
      snprintf(tmp, sizeof tmp, "%s.tmp", c);
      if ((f = fopen(tmp, "wb"))) {
        unsigned char rg[DS_REG];
        ok = 1;
        for (i = 0; i < q && ok; i++) {
          unsigned id = (unsigned)(v[i] >> 8);
          rg[0] = (unsigned char)id; rg[1] = (unsigned char)(id >> 8);
          rg[2] = (unsigned char)(id >> 16); rg[3] = (unsigned char)(id >> 24);
          rg[4] = (unsigned char)(v[i] & 0xff);
          ok = fwrite(rg, 1, DS_REG, f) == DS_REG;
        }
        if (fclose(f) != 0) ok = 0;
        if (ok) {
          trancar();
          if (arq) { fclose(arq); arq = NULL; }
          ok = rename(tmp, c) == 0;
          abrirArquivo();
          destrancar();
        } else remove(tmp);
      }
    } }
  free(v);
  printf("[imdbds] %s: %ld notas em %u ms\n", ok ? "pronto" : "falhou ao gravar", q,
         SDL_GetTicks() - t0);
  fflush(stdout);
  return ok;
}

int imdbds_garantir(void) {
  long idade;
  int pronto;
  if (!mtxBaixar) { trancar(); if (!mtxBaixar) mtxBaixar = SDL_CreateMutex(); destrancar(); }
  trancar();
  if (!arq) abrirArquivo();
  pronto = arq != NULL;
  destrancar();
  idade = idadeArquivo();
  if (pronto && idade >= 0 && idade < DS_VALIDO) return 1;
  // Stale or missing. Only one thread downloads; the others use the old file
  // when there is one, or wait for the download when there is none.
  if (pronto) {
    if (SDL_TryLockMutex(mtxBaixar) != 0) return 1;
  } else SDL_LockMutex(mtxBaixar);
  trancar();
  if (!arq) abrirArquivo();
  pronto = arq != NULL;
  destrancar();
  idade = idadeArquivo();
  if (!(pronto && idade >= 0 && idade < DS_VALIDO) &&
      (long)time(NULL) - ultimaFalha > DS_FALHA) {
    trancar(); if (!pronto) estado = IMDBDS_BAIXANDO; destrancar();
    if (!baixar()) {
      ultimaFalha = (long)time(NULL);
      trancar(); if (!arq) estado = IMDBDS_FALHOU; destrancar();
    }
  }
  SDL_UnlockMutex(mtxBaixar);
  trancar(); pronto = arq != NULL; destrancar();
  return pronto;
}

static int fioGarantir(void *x) {
  (void)x;
  imdbds_garantir();
  trancar(); pedindo = 0; destrancar();
  return 0;
}

// Starts a background download when the file is missing or stale, checked at
// most once a minute. Called with the lock held.
static void talvezPedir(void) {
  Uint32 agora = SDL_GetTicks();
  long idade;
  if (pedindo || (ultimaChecagem && agora - ultimaChecagem < 60000)) return;
  ultimaChecagem = agora;
  idade = idadeArquivo();
  if (arq && idade >= 0 && idade < DS_VALIDO) return;
  if ((long)time(NULL) - ultimaFalha <= DS_FALHA) return;
  pedindo = 1;
  { SDL_Thread *t = SDL_CreateThread(fioGarantir, "imdbds", NULL);
    if (t) SDL_DetachThread(t); else pedindo = 0; }
}

int imdbds_nota(const char *tt) {
  unsigned id = imdbds_id(tt), h;
  long lo, hi;
  int r = 0;
  if (!id) return 0;
  h = (id * 2654435761u) % DS_CACHE;
  trancar();
  talvezPedir();
  if (!arq) abrirArquivo();
  if (arq && cacheId[h] == id) { r = cacheNota[h]; destrancar(); return r; }
  lo = 0; hi = nReg - 1;
  while (arq && lo <= hi) {
    long m = lo + (hi - lo) / 2;
    unsigned char rg[DS_REG];
    unsigned v;
    if (fseek(arq, m * DS_REG, SEEK_SET) != 0 || fread(rg, 1, DS_REG, arq) != DS_REG) break;
    v = (unsigned)rg[0] | ((unsigned)rg[1] << 8) | ((unsigned)rg[2] << 16) | ((unsigned)rg[3] << 24);
    if (v == id) { r = rg[4]; break; }
    if (v < id) lo = m + 1; else hi = m - 1;
  }
  if (arq) { cacheId[h] = id; cacheNota[h] = (unsigned char)r; }
  destrancar();
  return r;
}

int imdbds_estado(void) {
  int e;
  trancar();
  if (!arq && estado == IMDBDS_NADA) abrirArquivo();
  e = estado;
  destrancar();
  return e;
}
