#include "vistoep.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// CAP. A person who follows 100 series with 50 episodes each has 5000
// entries; at 24 bytes that is 120 KB, which fits comfortably even in the FIXED 256 MiB
// heap of the Tizen target (tools/tizen.sh). The cap exists so that an
// absurd response does not become unbounded consumption, and not because 8000 is a special
// number. Once exceeded, the map STOPS GROWING and says so in the log — what has
// already gone in remains valid, because half a map is better than none.
#define VE_MAX 8000
// Cap on a gesture batch (see vistoep_lote): Simkl's SMK_LOTE_MAX.
#define VE_LOTE 256

typedef struct { char id[16]; short temp, ep; unsigned char visto; } Marca;
static Marca *mapa;
static int n, cap, avisouTeto;

// Only the title id. "tt123:2:8" and "tt123" must match: the first is the format
// that CatItem.imdb carries in a "Continuar assistindo" item, and whoever calls
// from here does not always know which of the two they have in hand.
static void base(const char *origem, char *dst, size_t tam) {
  size_t k = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!origem) return;
  while (origem[k] && origem[k] != ':' && k + 1 < tam) { dst[k] = origem[k]; k++; }
  dst[k] = 0;
}

static int achar(const char *id, int t, int e) {
  int i;
  for (i = 0; i < n; i++)
    if (mapa[i].temp == t && mapa[i].ep == e && !strcmp(mapa[i].id, id)) return i;
  return -1;
}

void vistoep_definir(const char *imdb, int temporada, int episodio, int visto) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0] || temporada < 0 || episodio < 1) return;
  i = achar(id, temporada, episodio);
  if (i >= 0) { mapa[i].visto = visto ? 1 : 0; return; }
  if (n >= VE_MAX) {
    if (!avisouTeto) {
      avisouTeto = 1;
      printf("[vistoep] teto de %d episodios; o mapa para de crescer\n", VE_MAX);
      fflush(stdout);
    }
    return;
  }
  if (n == cap) {
    int novo = cap ? cap * 2 : 256;
    Marca *m;
    if (novo > VE_MAX) novo = VE_MAX;
    m = (Marca *)realloc(mapa, (size_t)novo * sizeof *m);
    if (!m) return;
    mapa = m; cap = novo;
  }
  memset(&mapa[n], 0, sizeof mapa[n]);
  snprintf(mapa[n].id, sizeof mapa[n].id, "%s", id);
  mapa[n].temp = (short)temporada;
  mapa[n].ep = (short)episodio;
  mapa[n].visto = visto ? 1 : 0;
  n++;
}

int vistoep_estado(const char *imdb, int temporada, int episodio) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  i = achar(id, temporada, episodio);
  return i < 0 ? -1 : (int)mapa[i].visto;
}

int vistoep_contar(const char *imdb) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (mapa[i].visto && !strcmp(mapa[i].id, id)) k++;
  return k;
}

int vistoep_conhecido(const char *imdb) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  for (i = 0; i < n; i++) if (!strcmp(mapa[i].id, id)) return 1;
  return 0;
}

int vistoep_marcar_lote(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  int i, mudou = 0;
  if (!pares) return 0;
  for (i = 0; i < qtd; i++) {
    if (vistoep_estado(imdb, pares[i].temporada, pares[i].episodio) == (visto ? 1 : 0))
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

int vistoep_ate_aqui(const char *imdb, int temporada, int episodio,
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

int vistoep_temporada(const char *imdb, int temporada, VistoPar *saida, int max) {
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

int vistoep_lote(const char *imdb, int ateAqui, int temporada, int episodio,
                 const VistoPar *cat, int nCat, int agT, int agE,
                 VistoPar *saida, int max) {
  static VistoPar buf[VE_LOTE];
  int k, i, j;
  k = ateAqui ? vistoep_ate_aqui(imdb, temporada, episodio, buf, VE_LOTE)
              : vistoep_temporada(imdb, temporada, buf, VE_LOTE);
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
  free(mapa); mapa = NULL; n = 0; cap = 0; avisouTeto = 0;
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
