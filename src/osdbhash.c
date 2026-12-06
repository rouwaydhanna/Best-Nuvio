#include "osdbhash.h"
#ifndef OSDB_SO_NUCLEO
#include "rede.h"
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long soma(const unsigned char *p, size_t n) {
  unsigned long long s = 0;
  for (size_t i = 0; i + 8 <= n; i += 8) {
    unsigned long long w = 0;
    for (int k = 7; k >= 0; k--) w = (w << 8) | p[i + (size_t)k];
    s += w;
  }
  return s;
}

void osdb_hash(const unsigned char *ini, size_t nIni, const unsigned char *fim, size_t nFim,
               unsigned long long tamanho, char out[17]) {
  unsigned long long h = tamanho + soma(ini, nIni) + soma(fim, nFim);
  snprintf(out, 17, "%016llx", h);
}

#ifndef OSDB_SO_NUCLEO
typedef struct { char url[4096], cab[1024]; unsigned geracao; } Pedido;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned geracaoAtual;
static int estado;   // 0 idle/running, 1 done, -1 failed
static char resultado[17];
static unsigned long long resultadoTam;

static void *rodar(void *u) {
  Pedido *q = u;
  const char *linhas[17];
  char copia[1024], *salva = NULL, *l, hash[17] = "";
  int nl = 0, ok = 0;
  long nIni = 0, nFim = 0;
  long long total = -1, total2 = -1;
  unsigned char *ini = NULL, *fim = NULL;
  snprintf(copia, sizeof copia, "%s", q->cab);
  for (l = strtok_r(copia, "\n", &salva); l && nl < 16; l = strtok_r(NULL, "\n", &salva)) linhas[nl++] = l;
  linhas[nl] = NULL;
  ini = (unsigned char *)rede_baixar_faixa_total(q->url, 12, linhas, "bytes=0-65535", &nIni, &total);
  // The tail by suffix range: no 64-bit offset arithmetic in a 32-bit long.
  if (ini && total >= OSDB_BLOCO * 2)
    fim = (unsigned char *)rede_baixar_faixa_total(q->url, 12, linhas, "bytes=-65536", &nFim, &total2);
  if (ini && fim && nIni == OSDB_BLOCO && nFim == OSDB_BLOCO && (total2 < 0 || total2 == total)) {
    osdb_hash(ini, (size_t)nIni, fim, (size_t)nFim, (unsigned long long)total, hash);
    ok = 1;
  }
  printf("[osdbhash] %s (%lld bytes)\n", ok ? hash : "falhou", total);
  fflush(stdout);
  free(ini); free(fim);
  pthread_mutex_lock(&mu);
  if (q->geracao == geracaoAtual) {
    estado = ok ? 1 : -1;
    if (ok) { memcpy(resultado, hash, sizeof resultado); resultadoTam = (unsigned long long)total; }
  }
  pthread_mutex_unlock(&mu);
  free(q);
  return NULL;
}

void osdb_hash_iniciar(const char *url, const char *cab) {
  Pedido *q = calloc(1, sizeof *q);
  pthread_t t;
  if (!q) return;
  snprintf(q->url, sizeof q->url, "%s", url ? url : "");
  snprintf(q->cab, sizeof q->cab, "%s", cab ? cab : "");
  pthread_mutex_lock(&mu);
  q->geracao = ++geracaoAtual;
  estado = 0;
  pthread_mutex_unlock(&mu);
  if (pthread_create(&t, NULL, rodar, q)) {
    pthread_mutex_lock(&mu); estado = -1; pthread_mutex_unlock(&mu);
    free(q);
    return;
  }
  pthread_detach(t);
}

int osdb_hash_pronto(char out[17], unsigned long long *tamanho) {
  int e;
  pthread_mutex_lock(&mu);
  e = estado;
  if (e == 1) { if (out) memcpy(out, resultado, 17); if (tamanho) *tamanho = resultadoTam; }
  pthread_mutex_unlock(&mu);
  return e;
}
#endif
