// Guest stars of one episode. See convidados.h.
#include "convidados.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TMDB "https://api.themoviedb.org/3"

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
// The episode asked for last and, once it arrives, its answer. A request for
// another episode replaces the key; a late answer for the old one is dropped.
static char chave[64];
static int pronto, n;
static Convidado lista[CONVIDADOS_MAX];

typedef struct { char imdb[24]; long tv; int t, e; char key[64]; } Pedido;

static void montarChave(char *k, size_t tam, const char *imdb, int t, int e) {
  snprintf(k, tam, "%s:%d:%d", imdb ? imdb : "", t, e);
}

int convidados_ler(const char *json, Convidado *out, int max) {
  const char *p = json ? js_array(json, NULL, "guest_stars") : NULL;
  int k = 0;
  while (p && k < max) {
    const char *f = js_fim(p);
    char caminho[128] = "";
    memset(&out[k], 0, sizeof out[k]);
    js_texto(p, f, "name", out[k].nome, sizeof out[k].nome);
    js_texto(p, f, "character", out[k].papel, sizeof out[k].papel);
    out[k].tmdb = (long)js_num(p, f, "id", 0.0);
    if (js_texto(p, f, "profile_path", caminho, sizeof caminho) && caminho[0] == '/')
      snprintf(out[k].foto, sizeof out[k].foto, "https://image.tmdb.org/t/p/w185%s", caminho);
    if (out[k].nome[0]) k++;
    p = js_prox(f);
  }
  return k;
}

static void *buscar(void *arg) {
  Pedido *q = arg;
  Convidado achados[CONVIDADOS_MAX];
  const char *k = desc_chave_tmdb_reserva();
  char url[400];
  char *resp;
  long tv = q->tv;
  int m = 0;
  if (k && *k && tv <= 0 && !strncmp(q->imdb, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, q->imdb, k);
    resp = rede_baixar(url, 10);
    if (resp) {
      const char *v = js_array(resp, NULL, "tv_results");
      if (v) tv = (long)js_num(v, js_fim(v), "id", 0.0);
      free(resp);
    }
  }
  if (k && *k && tv > 0) {
    snprintf(url, sizeof url, "%s/tv/%ld/season/%d/episode/%d/credits?api_key=%s",
             TMDB, tv, q->t, q->e, k);
    resp = rede_baixar(url, 10);
    if (resp) { m = convidados_ler(resp, achados, CONVIDADOS_MAX); free(resp); }
  }
  printf("[convidados] %s S%dE%d: %d (tmdb %ld)\n", q->imdb, q->t, q->e, m, tv);
  fflush(stdout);
  pthread_mutex_lock(&trava);
  if (!strcmp(chave, q->key)) {
    memcpy(lista, achados, (size_t)m * sizeof achados[0]);
    n = m; pronto = 1;
  }
  pthread_mutex_unlock(&trava);
  free(q);
  return NULL;
}

void convidados_pedir(const char *imdb, long tmdbTv, int temp, int ep) {
  char k[64];
  Pedido *q;
  pthread_t fio;
  if (!imdb || !*imdb || temp < 0 || ep <= 0) return;
  montarChave(k, sizeof k, imdb, temp, ep);
  pthread_mutex_lock(&trava);
  if (!strcmp(chave, k)) { pthread_mutex_unlock(&trava); return; }
  snprintf(chave, sizeof chave, "%s", k);
  pronto = 0; n = 0;
  pthread_mutex_unlock(&trava);
  q = calloc(1, sizeof *q);
  if (!q) return;
  snprintf(q->imdb, sizeof q->imdb, "%s", imdb);
  snprintf(q->key, sizeof q->key, "%s", k);
  q->tv = tmdbTv; q->t = temp; q->e = ep;
  if (pthread_create(&fio, NULL, buscar, q)) { free(q); return; }
  pthread_detach(fio);
}

void convidados_definir(const char *imdb, int temp, int ep, const Convidado *g, int m) {
  pthread_mutex_lock(&trava);
  montarChave(chave, sizeof chave, imdb, temp, ep);
  n = m < CONVIDADOS_MAX ? m : CONVIDADOS_MAX;
  memcpy(lista, g, (size_t)n * sizeof lista[0]);
  pronto = 1;
  pthread_mutex_unlock(&trava);
}

int convidados_copiar(const char *imdb, int temp, int ep, Convidado *out, int max) {
  char k[64];
  int m = 0;
  montarChave(k, sizeof k, imdb, temp, ep);
  pthread_mutex_lock(&trava);
  if (pronto && !strcmp(chave, k)) {
    m = n < max ? n : max;
    if (out) memcpy(out, lista, (size_t)m * sizeof lista[0]);
  }
  pthread_mutex_unlock(&trava);
  return m;
}
