#include "trailerytb.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// One title at a time: the button on the page that is open.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static char idAtual[32], chave[16], motivo[64];
static int  respondeu, emVoo;
static unsigned geracao;

typedef struct { char id[32]; long tmdb; int serie; unsigned ger; } Pedido;

static int keyValida(const char *k) {
  int i;
  for (i = 0; k[i]; i++)
    if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'z') ||
          (k[i] >= 'A' && k[i] <= 'Z') || k[i] == '-' || k[i] == '_')) return 0;
  return i >= 6 && i <= 15;
}

// Trailer first, then Teaser; English or no language before others.
static int escolher(const char *corpo, char *out, size_t n) {
  const char *v = js_array(corpo, NULL, "results");
  int melhor = -1;
  out[0] = 0;
  for (; v; v = js_prox(js_fim(v))) {
    const char *vf = js_fim(v);
    char site[24] = "", tipo[24] = "", key[20] = "", lg[8] = "";
    int nota;
    js_texto(v, vf, "site", site, sizeof site);
    js_texto(v, vf, "type", tipo, sizeof tipo);
    js_texto(v, vf, "key", key, sizeof key);
    js_texto(v, vf, "iso_639_1", lg, sizeof lg);
    if (strcmp(site, "YouTube") || !keyValida(key)) continue;
    nota = !strcmp(tipo, "Trailer") ? 4 : !strcmp(tipo, "Teaser") ? 2 : -1;
    if (nota < 0) continue;
    if (!lg[0] || !strcmp(lg, "en")) nota += 1;
    if (nota > melhor) { melhor = nota; snprintf(out, n, "%s", key); }
  }
  return out[0] != 0;
}

static void publicar(const Pedido *p, const char *k, const char *m) {
  pthread_mutex_lock(&trava);
  if (p->ger == geracao) {
    snprintf(chave, sizeof chave, "%s", k ? k : "");
    snprintf(motivo, sizeof motivo, "%s", m ? m : "");
    respondeu = 1; emVoo = 0;
  }
  pthread_mutex_unlock(&trava);
  printf("[trailer] youtube %s: %s\n", p->id, k && k[0] ? k : m);
  fflush(stdout);
}

static void *buscar(void *arg) {
  Pedido *p = arg;
  const char *ch = desc_chave_tmdb_reserva();
  char url[400], key[20] = "";
  char *corpo;
  long tmdb = p->tmdb;
  int serie = p->serie;
  if (!ch || !ch[0]) { publicar(p, "", "no TMDB key in this build"); free(p); return NULL; }
  if (tmdb <= 0 && !strncmp(p->id, "tmdb:", 5)) tmdb = atol(p->id + 5);
  if (tmdb <= 0 && !strncmp(p->id, "tt", 2)) {
    const char *r;
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
             p->id, ch);
    corpo = rede_baixar(url, 15);
    if (!corpo) { publicar(p, "", "TMDB no answer"); free(p); return NULL; }
    r = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
    if (!r) { r = js_array(corpo, NULL, serie ? "movie_results" : "tv_results"); if (r) serie = !serie; }
    if (r) tmdb = (long)js_num(r, js_fim(r), "id", 0.0);
    free(corpo);
    if (tmdb <= 0) { publicar(p, "", "not on TMDB"); free(p); return NULL; }
  }
  if (tmdb <= 0) { publicar(p, "", "no id"); free(p); return NULL; }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/videos?api_key=%s",
           serie ? "tv" : "movie", tmdb, ch);
  corpo = rede_baixar(url, 15);
  if (!corpo) { publicar(p, "", "TMDB no answer"); free(p); return NULL; }
  if (!escolher(corpo, key, sizeof key)) publicar(p, "", "TMDB lists no trailer");
  else publicar(p, key, "");
  free(corpo);
  free(p);
  return NULL;
}

void trailerytb_pedir(const char *id, long tmdb, int serie) {
  Pedido *p;
  pthread_t f;
  if (!id || !id[0] || strlen(id) >= sizeof idAtual) return;
  pthread_mutex_lock(&trava);
  if (!strcmp(idAtual, id) && (emVoo || respondeu)) { pthread_mutex_unlock(&trava); return; }
  snprintf(idAtual, sizeof idAtual, "%s", id);
  chave[0] = motivo[0] = 0; respondeu = 0; emVoo = 1;
  geracao++;
  p = calloc(1, sizeof *p);
  if (p) { snprintf(p->id, sizeof p->id, "%s", id); p->tmdb = tmdb; p->serie = serie ? 1 : 0; p->ger = geracao; }
  pthread_mutex_unlock(&trava);
  if (!p) return;
  if (pthread_create(&f, NULL, buscar, p) == 0) pthread_detach(f);
  else { free(p); pthread_mutex_lock(&trava); emVoo = 0; respondeu = 1;
         snprintf(motivo, sizeof motivo, "no thread"); pthread_mutex_unlock(&trava); }
}

int trailerytb_estado(const char *id, const char **key) {
  static char copia[16];
  int r;
  pthread_mutex_lock(&trava);
  r = id && !strcmp(id, idAtual) && respondeu;
  snprintf(copia, sizeof copia, "%s", r ? chave : "");
  pthread_mutex_unlock(&trava);
  if (key) *key = copia;
  return r;
}

const char *trailerytb_motivo(void) {
  static char copia[64];
  pthread_mutex_lock(&trava);
  snprintf(copia, sizeof copia, "%s", motivo);
  pthread_mutex_unlock(&trava);
  return copia;
}
