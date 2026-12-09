#include "vistoep.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// CAP. A person who follows 100 series with 50 episodes each has 5000
// entries; at 24 bytes that is 120 KB, which fits comfortably even in the FIXED 256 MiB
// heap of the Tizen target (tools/tizen.sh). The cap exists so that an
// absurd response does not become unbounded consumption, and not because 8000 is a special
// number. Once exceeded, the map STOPS GROWING and says so in the log — what has
// already gone in remains valid, because half a map is better than none.
//
// 2026-12-09: 8000 -> 60000. The map is now filled from Trakt's WHOLE watched
// history (traktvistos.c, /sync/watched/shows), not only from the shows that
// were in Continue watching; someone with years of history (Modern Family,
// South Park, long anime) passes 8000 easily. 120000 x 24 B is ~2.8 MB
// (each Trakt episode goes in twice since 1.5.101: under the IMDb id and the
// TMDB one, because TMDB-based rows key their cards by "tmdb:<id>").
#define VE_MAX 120000
// Cap on a gesture batch (see vistoep_lote): Simkl's SMK_LOTE_MAX.
#define VE_LOTE 256

typedef struct { char id[16]; short temp, ep; unsigned char visto; } Marca;
static Marca *mapa;
static int n, cap, avisouTeto;

// HASH INDEX over (id, season, episode). achar() was a linear sweep, fine at a
// few hundred entries and quadratic once the whole Trakt history is loaded
// (tens of thousands of inserts, each sweeping the map). Open addressing,
// power-of-two size, at most half full; entries are never removed one by one
// (vistoep_esquecer drops everything), so no tombstones are needed.
static int *indice;      // -1 empty, else position in mapa
static unsigned nIndice; // slots

// ONE LOCK FOR THE MAP. The Continue watching worker reads it (watch_service.c
// cw_enrich) while the UI thread writes; with the realloc and the rehash a read
// in the middle could walk freed memory. Recursive because the batch functions
// call the single-entry ones.
static pthread_mutex_t trava;
static pthread_once_t travaUma = PTHREAD_ONCE_INIT;
static void travaIniciar(void) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&trava, &a);
  pthread_mutexattr_destroy(&a);
}
static void travar(void) { pthread_once(&travaUma, travaIniciar); pthread_mutex_lock(&trava); }
static void soltar(void) { pthread_mutex_unlock(&trava); }

static unsigned hashDe(const char *id, int t, int e) {
  unsigned h = 2166136261u;
  for (; *id; id++) { h ^= (unsigned char)*id; h *= 16777619u; }
  h ^= (unsigned)t * 2654435761u;
  h ^= (unsigned)e * 40503u;
  h *= 16777619u;
  return h;
}
static void indexar(int pos) {
  unsigned m = nIndice - 1, h = hashDe(mapa[pos].id, mapa[pos].temp, mapa[pos].ep) & m;
  while (indice[h] >= 0) h = (h + 1) & m;
  indice[h] = pos;
}
// Keeps the index at least twice the entries. 0 when out of memory (the
// caller then refuses the insert rather than lose an entry from the index).
static int indiceCrescer(int quer) {
  unsigned novo = nIndice ? nIndice : 512;
  while (novo < (unsigned)quer * 2u) novo *= 2u;
  if (novo == nIndice && indice) return 1;
  int *ix = (int *)malloc(sizeof *ix * novo);
  if (!ix) return 0;
  for (unsigned i = 0; i < novo; i++) ix[i] = -1;
  free(indice); indice = ix; nIndice = novo;
  for (int i = 0; i < n; i++) indexar(i);
  return 1;
}

// Only the title id. "tt123:2:8" and "tt123" must match: the first is the format
// that CatItem.imdb carries in a "Continuar assistindo" item, and whoever calls
// from here does not always know which of the two they have in hand.
static void base(const char *origem, char *dst, size_t tam) {
  size_t k = 0;
  int doisPontos = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!origem) return;
  // "tt123:2:8" -> "tt123". A TMDB id carries its own ':' ("tmdb:1396:2:8"
  // -> "tmdb:1396"): cutting at the first one made every TMDB show the same
  // key, "tmdb". Other prefixes keep their first segment the same way.
  int limite = strncmp(origem, "tt", 2) ? 2 : 1;
  while (origem[k] && k + 1 < tam) {
    if (origem[k] == ':' && ++doisPontos >= limite) break;
    dst[k] = origem[k]; k++;
  }
  dst[k] = 0;
}

static int achar(const char *id, int t, int e) {
  if (!indice || !n) return -1;
  unsigned m = nIndice - 1, h = hashDe(id, t, e) & m;
  for (int k; (k = indice[h]) >= 0; h = (h + 1) & m)
    if (mapa[k].temp == t && mapa[k].ep == e && !strcmp(mapa[k].id, id)) return k;
  return -1;
}

void vistoep_definir(const char *imdb, int temporada, int episodio, int visto) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0] || temporada < 0 || episodio < 1) return;
  travar();
  i = achar(id, temporada, episodio);
  if (i >= 0) { mapa[i].visto = visto ? 1 : 0; soltar(); return; }
  if (n >= VE_MAX) {
    if (!avisouTeto) {
      avisouTeto = 1;
      printf("[vistoep] teto de %d episodios; o mapa para de crescer\n", VE_MAX);
      fflush(stdout);
    }
    soltar();
    return;
  }
  if (n == cap) {
    int novo = cap ? cap * 2 : 256;
    Marca *m;
    if (novo > VE_MAX) novo = VE_MAX;
    m = (Marca *)realloc(mapa, (size_t)novo * sizeof *m);
    if (!m) { soltar(); return; }
    mapa = m; cap = novo;
  }
  if (!indiceCrescer(n + 1)) { soltar(); return; }
  memset(&mapa[n], 0, sizeof mapa[n]);
  snprintf(mapa[n].id, sizeof mapa[n].id, "%s", id);
  mapa[n].temp = (short)temporada;
  mapa[n].ep = (short)episodio;
  mapa[n].visto = visto ? 1 : 0;
  indexar(n);
  n++;
  soltar();
}

static int vistoep_estado_u(const char *imdb, int temporada, int episodio) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  i = achar(id, temporada, episodio);
  return i < 0 ? -1 : (int)mapa[i].visto;
}

static int vistoep_contar_u(const char *imdb) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (mapa[i].visto && !strcmp(mapa[i].id, id)) k++;
  return k;
}

static int vistoep_conhecido_u(const char *imdb) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (!strcmp(mapa[i].id, id)) return 1;
  return 0;
}

static int vistoep_marcar_lote_u(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  int i, mudou = 0;
  if (!pares) return 0;
  for (i = 0; i < qtd; i++) {
    if (vistoep_estado_u(imdb, pares[i].temporada, pares[i].episodio) == (visto ? 1 : 0))
      continue;
    vistoep_definir(imdb, pares[i].temporada, pares[i].episodio, visto);
    mudou++;
  }
  return mudou;
}

// EPISODE ORDER IS (season, number), in that order — not the number alone.
// Season 0 of specials comes BEFORE 1, which is where Trakt also places it;
// marking "up to here" on episode 3 of season 2 must not drag in
// season 3 just because its number is smaller.
static int antesOuIgual(int t, int e, int tAlvo, int eAlvo) {
  if (t != tAlvo) return t < tAlvo;
  return e <= eAlvo;
}

static int vistoep_ate_aqui_u(const char *imdb, int temporada, int episodio,
                     VistoPar *saida, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  // `saida` NULL IS COUNT MODE, and `max` is ignored in it. The screen needs the
  // NUMBER before deciding whether it makes sense to offer the action ("Ate aqui (7 episodios)"), and
  // without this it would have to allocate a vector just to find out the size — or,
  // worse, pass max=0 and always receive 0, which was the first mistake here.
  for (i = 0; i < n; i++) {
    if (strcmp(mapa[i].id, id)) continue;
    if (!antesOuIgual(mapa[i].temp, mapa[i].ep, temporada, episodio)) continue;
    if (saida) {
      if (k >= max) break;
      saida[k].temporada = mapa[i].temp;
      saida[k].episodio = mapa[i].ep;
    }
    k++;
  }
  return k;
}

static int vistoep_temporada_u(const char *imdb, int temporada, VistoPar *saida, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) {                 // saida nula = contagem, ver acima
    if (mapa[i].temp != temporada || strcmp(mapa[i].id, id)) continue;
    if (saida) {
      if (k >= max) break;
      saida[k].temporada = mapa[i].temp;
      saida[k].episodio = mapa[i].ep;
    }
    k++;
  }
  return k;
}

static int vistoep_lote_u(const char *imdb, int ateAqui, int temporada, int episodio,
                 const VistoPar *cat, int nCat, int agT, int agE,
                 VistoPar *saida, int max) {
  static VistoPar buf[VE_LOTE];
  int k, i, j;
  k = ateAqui ? vistoep_ate_aqui_u(imdb, temporada, episodio, buf, VE_LOTE)
              : vistoep_temporada_u(imdb, temporada, buf, VE_LOTE);
  for (i = 0; cat && i < nCat && k < VE_LOTE; i++) {
    int t = cat[i].temporada, e = cat[i].episodio, dentro;
    if (e < 1) continue;
    // Has not aired: from (agT, agE) on, the next episode in the schedule.
    if (agT > 0 && agE > 0 && (t != agT ? t > agT : e >= agE)) continue;
    dentro = ateAqui ? t > 0 && antesOuIgual(t, e, temporada, episodio)
                     : t == temporada;
    if (!dentro) continue;
    for (j = 0; j < k; j++) if (buf[j].temporada == t && buf[j].episodio == e) break;
    if (j < k) continue;
    buf[k].temporada = (short)t;
    buf[k].episodio = (short)e;
    k++;
  }
  if (saida) {
    if (k > max) k = max;
    memcpy(saida, buf, sizeof(VistoPar) * (size_t)(k > 0 ? k : 0));
  }
  return k;
}

int vistoep_n(void) { return n; }

void vistoep_esquecer(void) {
  travar();
  free(mapa); mapa = NULL; n = 0; cap = 0; avisouTeto = 0;
  free(indice); indice = NULL; nIndice = 0;
  soltar();
}

// The public entry points: the same functions under the map's lock.
int vistoep_estado(const char *imdb, int t, int e) {
  travar(); int r = vistoep_estado_u(imdb, t, e); soltar(); return r;
}
int vistoep_contar(const char *imdb) {
  travar(); int r = vistoep_contar_u(imdb); soltar(); return r;
}
int vistoep_conhecido(const char *imdb) {
  travar(); int r = vistoep_conhecido_u(imdb); soltar(); return r;
}
int vistoep_marcar_lote(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  travar(); int r = vistoep_marcar_lote_u(imdb, pares, qtd, visto); soltar(); return r;
}
int vistoep_ate_aqui(const char *imdb, int t, int e, VistoPar *saida, int max) {
  travar(); int r = vistoep_ate_aqui_u(imdb, t, e, saida, max); soltar(); return r;
}
int vistoep_temporada(const char *imdb, int t, VistoPar *saida, int max) {
  travar(); int r = vistoep_temporada_u(imdb, t, saida, max); soltar(); return r;
}
int vistoep_lote(const char *imdb, int ateAqui, int t, int e,
                 const VistoPar *cat, int nCat, int agT, int agE,
                 VistoPar *saida, int max) {
  travar(); int r = vistoep_lote_u(imdb, ateAqui, t, e, cat, nCat, agT, agE, saida, max); soltar(); return r;
}

// ------------------------------------------------------------------- Trakt

// /shows/<id>/progress/watched:
//   { aired, completed, seasons: [ { number, aired, completed,
//       episodes: [ { number, completed, last_watched_at } ] } ] }
//
// HERE `completed` IS EXPLICIT, and that is why this reader writes 0 TOO. That is the
// difference from a map built from "what was watched": there the absence of an
// episode proves nothing, here the response enumerates the whole series and says yes or
// no for each row. After this read, vistoep_estado only returns -1 for a
// series that was never queried — and the screen can trust the 0.
int vistoep_ler_progresso(const char *imdb, const char *json) {
  const char *temps;
  const char *fim;
  int total = 0;
  if (!imdb || !imdb[0] || !json) return -1;
  fim = json + strlen(json);
  temps = js_array(json, fim, "seasons");
  if (!temps) { printf("[vistoep] %s: resposta sem \"seasons\"\n", imdb); fflush(stdout); return -1; }
  for (; temps && *temps == '{'; temps = js_prox(js_fim(temps))) {
    const char *ft = js_fim(temps), *eps;
    int nt = (int)js_num(temps, ft, "number", -1.0);
    if (!ft || nt < 0) break;
    eps = js_array(temps, ft, "episodes");
    for (; eps && *eps == '{'; eps = js_prox(js_fim(eps))) {
      const char *fe = js_fim(eps);
      int ne, feito;
      if (!fe) break;
      ne = (int)js_num(eps, fe, "number", -1.0);
      // js_bool does not exist in this layer; `completed` is a raw true/false.
      { const char *c = strstr(eps, "\"completed\"");
        feito = (c && c < fe && strstr(c, "true") && strstr(c, "true") < fe &&
                 (size_t)(strstr(c, "true") - c) < 16) ? 1 : 0; }
      if (ne >= 1) { vistoep_definir(imdb, nt, ne, feito); total++; }
      if (fe >= ft) break;
    }
    if (ft >= fim) break;
  }
  printf("[vistoep] %s: %d episodios no mapa (%d vistos)\n",
         imdb, total, vistoep_contar(imdb));
  fflush(stdout);
  return total;
}
