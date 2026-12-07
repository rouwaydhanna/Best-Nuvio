#include "fontecache.h"
#include "addons.h"
#include "player.h"
#include "plugins.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// The clock is a macro so the test can advance time without sleeping. In the app
// it is SDL_GetTicks, the same clock as stream_idade_ms.
#ifndef FC_AGORA
#define FC_AGORA() SDL_GetTicks()
#endif

// The type the prefetch requests. It is what tocarCanal (app.c) requests for a guide
// channel — and the cache key is id+type, so the two must coincide for the
// hit to happen. addons_consultar tries "channel" on its own when "tv" does not
// answer, like the real search.
#define FC_TIPO "tv"

static int ehVod(const char *tipo) {
  return tipo && (!strcmp(tipo, "movie") || !strcmp(tipo, "series"));
}

typedef struct {
  char    id[64];
  char    tipo[16];
  Stream *lista;          // malloc de n * sizeof(Stream); NULL = vaga
  int     n;
  Uint32  quando;         // FC_AGORA() from when the list arrived
} Entrada;

// EVERYTHING BELOW IS SHARED between the UI thread (engatilhar/pegar/avancar), the
// main search thread (guardar) and the prefetch thread. A single lock, in the
// pattern of addTrava/legTrava in addons.c: the sections are short and none does
// network with the lock held.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static Entrada cache[FONTECACHE_MAX];

// The guide's requests: at most two (one neighbor on each side). Replaced
// whole on every engatilhar — the focus changed, the previous neighbors
// no longer matter.
static char   pend[2][64];
// The base of the addon that published each neighbor, so the prefetch asks ONLY
// it (same rule as alvoBase in addons.c; without it each prefetch went to all
// the source addons). Empty = all.
static char   pendBase[2][600];
static char   emCursoBase[600];
static Uint32 pedidoEm;

// The prefetch in progress. `emCurso` is the id on the network; `cancelar` is read by the
// network thread between one addon and the next; `criado` says whether there is a pthread_t to join
// (the fioLegCriado pattern), because a finished thread that nobody joins leaks.
static pthread_t fio;
static int    vivo, criado;
static char   emCurso[64];
static char   emCursoTipo[16] = FC_TIPO;
// The Home spotlight's resume target (fontecache_engatilhar_vod): one slot,
// served after the guide's neighbours.
static char   pendVod[64], pendVodTipo[16];
static int    cancelar;

static int expirada(const Entrada *e, Uint32 agora) {
  return (Uint32)(agora - e->quando) >
         (ehVod(e->tipo) ? FONTECACHE_VALIDADE_VOD_MS : FONTECACHE_VALIDADE_MS);
}

// With the lock held.
static void soltar(Entrada *e) {
  free(e->lista);
  memset(e, 0, sizeof *e);
}

// With the lock held. Index of the valid entry for this id+type, or -1. Expired
// ones found along the way are released right away — memory that no longer serves
// is not left occupied waiting for someone to request exactly that channel.
static int achar(const char *id, const char *tipo, Uint32 agora) {
  int i, r = -1;
  for (i = 0; i < FONTECACHE_MAX; i++) {
    if (!cache[i].lista) continue;
    if (expirada(&cache[i], agora)) { soltar(&cache[i]); continue; }
    if (!strcmp(cache[i].id, id) && !strcmp(cache[i].tipo, tipo)) r = i;
  }
  return r;
}

static int ehCanal(const char *tipo) {
  return tipo && (!strcmp(tipo, "tv") || !strcmp(tipo, "channel"));
}

// With the lock held. Copies the list into the right entry: the one with the same id (the
// new list replaces the old one), otherwise a free slot, otherwise the OLDEST — which is
// the closest to expiring and the one the next zap least likely wants.
static void guardarSemTrava(const char *id, const char *tipo, const Stream *lista, int n,
                            Uint32 agora) {
  int i, alvo = -1;
  Stream *copia;
  alvo = achar(id, tipo, agora);
  if (alvo < 0)
    for (i = 0; i < FONTECACHE_MAX; i++) if (!cache[i].lista) { alvo = i; break; }
  if (alvo < 0) {
    alvo = 0;
    for (i = 1; i < FONTECACHE_MAX; i++)
      if ((Sint32)(cache[i].quando - cache[alvo].quando) < 0) alvo = i;
  }
  copia = malloc(sizeof(Stream) * (size_t)n);
  if (!copia) { printf("[fontecache] sem memoria para %d fontes de %s\n", n, id); return; }
  memcpy(copia, lista, sizeof(Stream) * (size_t)n);
  soltar(&cache[alvo]);
  snprintf(cache[alvo].id, sizeof cache[alvo].id, "%s", id);
  snprintf(cache[alvo].tipo, sizeof cache[alvo].tipo, "%s", tipo);
  cache[alvo].lista = copia;
  cache[alvo].n = n;
  cache[alvo].quando = agora;
}

void fontecache_guardar(const char *id, const char *tipo, const Stream *lista, int n) {
  if (!id || !*id || !lista || n <= 0 || !ehCanal(tipo)) return;
  if (n > FONTECACHE_FONTES_MAX) {
    // Out, and not cut: see the math in fontecache.h.
    printf("[fontecache] %s: %d fontes passam do teto de %d; nao guardo\n",
           id, n, FONTECACHE_FONTES_MAX);
    return;
  }
  pthread_mutex_lock(&trava);
  guardarSemTrava(id, tipo, lista, n, FC_AGORA());
  pthread_mutex_unlock(&trava);
}

int fontecache_pegar(const char *id, const char *tipo, Stream **lista, int *n) {
  int i, r = FC_NADA;
  if (lista) *lista = NULL;
  if (n) *n = 0;
  if (!id || !*id || !tipo) return FC_NADA;
  pthread_mutex_lock(&trava);
  i = achar(id, tipo, FC_AGORA());
  if (i >= 0) {
    // CONSUMES: the entry leaves the cache and ownership of the list passes to the
    // caller, without copying.
    if (lista) { *lista = cache[i].lista; cache[i].lista = NULL; }
    if (n) *n = cache[i].n;
    soltar(&cache[i]);
    r = FC_ACERTO;
  } else if (vivo && !cancelar && !strcmp(emCurso, id) && !strcmp(emCursoTipo, tipo)) {
    r = FC_EM_CURSO;
  }
  pthread_mutex_unlock(&trava);
  return r;
}

int fontecache_n(void) {
  int i, k = 0;
  Uint32 agora = FC_AGORA();
  pthread_mutex_lock(&trava);
  for (i = 0; i < FONTECACHE_MAX; i++)
    if (cache[i].lista && !expirada(&cache[i], agora)) k++;
  pthread_mutex_unlock(&trava);
  return k;
}

// --- the prefetch thread ----------------------------------------------------------

static int cancelado(void *u) {
  int c;
  (void)u;
  pthread_mutex_lock(&trava); c = cancelar; pthread_mutex_unlock(&trava);
  return c;
}

static void *prefetch(void *u) {
  Stream *lista = NULL;
  char id[64], base[600], tipo[16];
  int n;
  (void)u;
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", emCurso);
  snprintf(base, sizeof base, "%s", emCursoBase);
  snprintf(tipo, sizeof tipo, "%s", emCursoTipo);
  pthread_mutex_unlock(&trava);

  n = addons_consultar(id, tipo, base, ehVod(tipo) ? FONTECACHE_FIOS_VOD : FONTECACHE_FIOS,
                       cancelado, NULL, &lista);
  // A movie/episode also asks the JS plugins, like the real search does
  // (addons.c), so the list served from here is the same one.
  if (n >= 0 && ehVod(tipo) && plugins_ativos() && !cancelado(NULL)) {
    Stream *extras = NULL;
    int ne = plugins_consultar(id, tipo, &extras);
    if (ne > 0 && extras) {
      Stream *junto = realloc(lista, (size_t)(n + ne) * sizeof *junto);
      if (junto) { lista = junto; memcpy(lista + n, extras, (size_t)ne * sizeof *extras); n += ne; }
    }
    free(extras);
  }

  pthread_mutex_lock(&trava);
  if (cancelar) {
    // Yielded to a real request, or the app is closing. What came back may be
    // half done: out.
    printf("[fontecache] %s: prefetch cedeu (%d fontes descartadas)\n", id, n > 0 ? n : 0);
  } else if (n > 0) {
    guardarSemTrava(id, tipo, lista, n, FC_AGORA());
    printf("[fontecache] %s: %d fontes engatilhadas\n", id, n);
  } else {
    // Nothing or error: do not store. The real request goes to the network and sees for itself.
    printf("[fontecache] %s: prefetch sem fontes\n", id);
  }
  emCurso[0] = 0;
  vivo = 0;
  pthread_mutex_unlock(&trava);
  free(lista);
  fflush(stdout);
  return NULL;
}

// WITHOUT the lock. Starts the next pending request that is not yet in the cache,
// if there is no thread running and the focus has already rested. Whoever calls has already guaranteed that the
// main search is idle and that the player is not loading.
static void tentar(void) {
  char id[64] = "", base[600] = "", tipo[16] = FC_TIPO;
  int k, juntar;
  Uint32 agora = FC_AGORA();
  pthread_mutex_lock(&trava);
  if (vivo || (Uint32)(agora - pedidoEm) < FONTECACHE_ESPERA_MS) {
    pthread_mutex_unlock(&trava);
    return;
  }
  for (k = 0; k < 2 && !id[0]; k++) {
    if (!pend[k][0]) continue;
    if (achar(pend[k], FC_TIPO, agora) >= 0) { pend[k][0] = 0; continue; }   // ja tem
    snprintf(id, sizeof id, "%s", pend[k]);
    snprintf(base, sizeof base, "%s", pendBase[k]);
    pend[k][0] = 0;
  }
  if (!id[0] && pendVod[0]) {
    // A VOD list younger than the refresh age stays; older ones are fetched
    // again so what Resume plays is never near the debrid link's expiry.
    int i = achar(pendVod, pendVodTipo, agora);
    if (i < 0 || (Uint32)(agora - cache[i].quando) > FONTECACHE_REFRESCO_VOD_MS) {
      snprintf(id, sizeof id, "%s", pendVod);
      snprintf(tipo, sizeof tipo, "%s", pendVodTipo);
    }
    pendVod[0] = 0;
  }
  if (!id[0]) { pthread_mutex_unlock(&trava); return; }
  juntar = criado;
  pthread_mutex_unlock(&trava);

  // The previous thread has already finished (vivo == 0), but still needs to be joined.
  if (juntar) pthread_join(fio, NULL);

  pthread_mutex_lock(&trava);
  criado = 0;
  cancelar = 0;
  vivo = 1;
  snprintf(emCurso, sizeof emCurso, "%s", id);
  snprintf(emCursoBase, sizeof emCursoBase, "%s", base);
  snprintf(emCursoTipo, sizeof emCursoTipo, "%s", tipo);
  if (pthread_create(&fio, NULL, prefetch, NULL) != 0) { vivo = 0; emCurso[0] = 0; }
  else criado = 1;
  pthread_mutex_unlock(&trava);
}

void fontecache_engatilhar(const char *idAntes, const char *baseAntes,
                           const char *idDepois, const char *baseDepois) {
  int mantem = 0;
  if (!addons_n()) return;
  pthread_mutex_lock(&trava);
  // The one BELOW first: it is where the same arrow that brought the focus here
  // keeps going, and it is the remote's CH+.
  snprintf(pend[0], sizeof pend[0], "%s", idDepois ? idDepois : "");
  snprintf(pend[1], sizeof pend[1], "%s", idAntes  ? idAntes  : "");
  snprintf(pendBase[0], sizeof pendBase[0], "%s", baseDepois ? baseDepois : "");
  snprintf(pendBase[1], sizeof pendBase[1], "%s", baseAntes  ? baseAntes  : "");
  pedidoEm = FC_AGORA();
  // The prefetch that is on the network continues if it is still a neighbor of the new focus;
  // otherwise it stops asking the remaining addons — it was a neighbor of a focus that
  // no longer exists, and every extra request is cost for nothing.
  if (vivo && !cancelar) {
    mantem = (pend[0][0] && !strcmp(emCurso, pend[0])) ||
             (pend[1][0] && !strcmp(emCurso, pend[1]));
    if (!mantem) cancelar = 1;
  }
  pthread_mutex_unlock(&trava);
  // A pending request with the main search busy waits for
  // fontecache_avancar, which addons_estado calls when it lets go.
  if (addons_ocupado() || player_carregando()) return;
  tentar();
}

void fontecache_engatilhar_vod(const char *id, const char *tipo) {
  if (!addons_n() || !id || !*id || !ehVod(tipo)) return;
  pthread_mutex_lock(&trava);
  if (vivo && !cancelar && !strcmp(emCurso, id)) { pthread_mutex_unlock(&trava); return; }
  snprintf(pendVod, sizeof pendVod, "%s", id);
  snprintf(pendVodTipo, sizeof pendVodTipo, "%s", tipo);
  pedidoEm = FC_AGORA();
  pthread_mutex_unlock(&trava);
}

void fontecache_avancar(void) {
  if (player_carregando()) return;
  tentar();
}

void fontecache_ceder(void) {
  pthread_mutex_lock(&trava);
  if (vivo) cancelar = 1;
  pthread_mutex_unlock(&trava);
}

void fontecache_encerrar(void) {
  int juntar, i;
  pthread_mutex_lock(&trava);
  cancelar = 1;
  juntar = criado;
  pend[0][0] = pend[1][0] = 0;
  pendVod[0] = 0;
  pthread_mutex_unlock(&trava);
  if (juntar) pthread_join(fio, NULL);
  pthread_mutex_lock(&trava);
  criado = vivo = 0;
  emCurso[0] = 0;
  for (i = 0; i < FONTECACHE_MAX; i++) soltar(&cache[i]);
  pthread_mutex_unlock(&trava);
}
