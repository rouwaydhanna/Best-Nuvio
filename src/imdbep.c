#include "imdbep.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "trakt.h"
#include "imdbds.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

// Since 1.6.11 no call goes to IMDb's private GraphQL API (Roro's choice after
// it started answering 403): ratings come from IMDb's daily dataset (imdbds.c),
// episode ids from Trakt. Up to 200 episodes per season.
#define IE_PAGINA   50
#define IE_PAGINAS  4
#define IE_EP_MAX   (IE_PAGINA * IE_PAGINAS)
#define IE_TAB      64
#define IE_VOO_MAX  3
#define IE_VALIDO   (3L * 86400L)   // ratings move slowly; three days is fresh enough
#define IE_FALHA    600L            // no response: try again in ten minutes

typedef struct {
  char  imdb[16];
  int   temporada;       // 0 = only the title rating (movies)
  int   notaTitulo;
  int   n;
  short num[IE_EP_MAX];
  unsigned char nota[IE_EP_MAX];
  long  quando;          // epoch of the answer; 0 = never answered
  int   ok;              // 1 = the answer had data (else retry sooner)
  int   emVoo;
  Uint32 uso;            // last read, for eviction
} Entrada;

static Entrada tab[IE_TAB];
static int nTab, nVoo;
static SDL_mutex *mtx;

static void trancar(void)    { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destrancar(void) { SDL_UnlockMutex(mtx); }

// "tt0903747:1:2" -> "tt0903747". 0 when it is not an IMDb id.
static int soImdb(const char *s, char *dst, unsigned tam) {
  unsigned k = 0;
  if (!s || strncmp(s, "tt", 2)) return 0;
  while (s[k] && s[k] != ':' && k + 1 < tam) {
    char c = s[k];
    if (!((c >= '0' && c <= '9') || c == 't')) return 0;
    dst[k] = c; k++;
  }
  dst[k] = 0;
  return k > 2;
}

static Entrada *achar(const char *imdb, int temp) {
  int i;
  for (i = 0; i < nTab; i++)
    if (tab[i].temporada == temp && !strcmp(tab[i].imdb, imdb)) return &tab[i];
  return NULL;
}

static Entrada *reservar(const char *imdb, int temp) {
  Entrada *e = achar(imdb, temp);
  int i, velho = -1;
  if (e) return e;
  if (nTab < IE_TAB) e = &tab[nTab++];
  else {
    // Evict the least recently read entry that is not in flight.
    for (i = 0; i < IE_TAB; i++)
      if (!tab[i].emVoo && (velho < 0 || tab[i].uso < tab[velho].uso)) velho = i;
    if (velho < 0) return NULL;
    e = &tab[velho];
  }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  e->temporada = temp;
  return e;
}

// ---- disk cache ------------------------------------------------------------
// Line 1: "<epoch> <titleRating>"; then one "<episode> <rating>" per line.

static void caminhoDisco(const char *imdb, int temp, char *dst, unsigned tam) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "imdbep")) return;
  mkdir(pasta, 0755);
  snprintf(dst, tam, "%s/%s-s%d", pasta, imdb, temp);
}

static int lerDisco(Entrada *e) {
  char c[600], linha[64];
  FILE *f;
  long q = 0; int nt = 0;
  caminhoDisco(e->imdb, e->temporada, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(linha, sizeof linha, f) || sscanf(linha, "%ld %d", &q, &nt) != 2) {
    fclose(f); return 0;
  }
  e->quando = q; e->notaTitulo = nt; e->ok = 1; e->n = 0;
  while (e->n < IE_EP_MAX && fgets(linha, sizeof linha, f)) {
    int ep, nota;
    if (sscanf(linha, "%d %d", &ep, &nota) != 2) continue;
    e->num[e->n] = (short)ep;
    e->nota[e->n] = (unsigned char)(nota < 0 ? 0 : nota > 100 ? 100 : nota);
    e->n++;
  }
  fclose(f);
  return 1;
}

static void gravarDisco(const Entrada *e) {
  char c[600];
  FILE *f;
  int i;
  caminhoDisco(e->imdb, e->temporada, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  fprintf(f, "%ld %d\n", e->quando, e->notaTitulo);
  for (i = 0; i < e->n; i++) fprintf(f, "%d %d\n", e->num[i], e->nota[i]);
  fclose(f);
  dados_marcar_sujo(1);
}

// strstr bounded by `fim`.
static const char *acharEm(const char *p, const char *fim, const char *agulha) {
  size_t n = strlen(agulha);
  for (; p && p + n <= fim; p++)
    if (*p == *agulha && !memcmp(p, agulha, n)) return p;
  return NULL;
}

typedef struct { char imdb[16]; int temporada; } Pedido;

// THE DATASET ROUTE (1.6.10). Episode ids come from Trakt (one public request
// per season: /shows/<tt>/seasons/<s> lists each episode with ids.imdb), the
// ratings from IMDb's daily ratings file (imdbds.c). Same numbers IMDb shows,
// at most a day old.
static int porDataset(const Pedido *p, int *notaT, int *num, int *nota, int max) {
  const char *cab[4];
  char chave[160], url[256];
  char *corpo = NULL;
  int n = 0;
  if (!imdbds_garantir()) {
    printf("[imdbep] %s s%d: arquivo de notas do IMDb indisponivel\n", p->imdb, p->temporada);
    fflush(stdout);
    return 0;
  }
  *notaT = imdbds_nota(p->imdb);
  if (p->temporada <= 0) return 0;
  if (trakt_cabecalhos_publicos(cab, chave, sizeof chave)) {
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/seasons/%d", p->imdb, p->temporada);
    corpo = rede_baixar_com(url, 15, cab);
  }
  if (corpo) {
    const char *q = strchr(corpo, '[');
    q = q ? q + 1 : NULL;
    while (q && *q && *q != ']' && n < max) {
      const char *qf = js_fim(q);
      int en = (int)js_num(q, qf, "number", -1.0);
      char tt[24] = "";
      const char *ids = acharEm(q, qf, "\"ids\"");
      if (ids) js_texto(ids, qf, "imdb", tt, sizeof tt);
      if (en > 0) {
        num[n] = en;
        nota[n] = tt[0] ? imdbds_nota(tt) : 0;
        n++;
      }
      q = js_prox(qf);
    }
    free(corpo);
  }
  printf("[imdbep] %s s%d: arquivo do IMDb, nota %d, %d episodios\n", p->imdb,
         p->temporada, *notaT, n);
  fflush(stdout);
  return n;
}

static void *buscar(void *arg) {
  Pedido ped = *(Pedido *)arg;
  int num[IE_EP_MAX], nota[IE_EP_MAX], n = 0, notaT = 0, i, temNota = 0;
  Entrada *e;
  free(arg);
  n = porDataset(&ped, &notaT, num, nota, IE_EP_MAX);
  for (i = 0; i < n; i++) temNota |= nota[i] > 0;
  if (!temNota && !notaT) n = 0;
  trancar();
  nVoo--;
  e = reservar(ped.imdb, ped.temporada);
  if (e) {
    e->emVoo = 0;
    e->quando = (long)time(NULL);
    e->ok = (notaT > 0 || n > 0);
    if (e->ok || !e->n) {
      int i;
      e->notaTitulo = notaT;
      e->n = n;
      for (i = 0; i < n; i++) { e->num[i] = (short)num[i]; e->nota[i] = (unsigned char)nota[i]; }
    }
    if (e->ok) gravarDisco(e);
  }
  destrancar();
  return NULL;
}

// Returns the entry for the key (locked by the caller), starting its request
// when it is missing or stale.
static Entrada *obter(const char *imdb, int temp) {
  Entrada *e = achar(imdb, temp);
  long agora = (long)time(NULL);
  if (!e) {
    e = reservar(imdb, temp);
    if (!e) return NULL;
    lerDisco(e);
  }
  e->uso = SDL_GetTicks();
  if (!e->emVoo && nVoo < IE_VOO_MAX &&
      agora - e->quando > (e->ok ? IE_VALIDO : IE_FALHA)) {
    Pedido *p = malloc(sizeof *p);
    pthread_t f;
    if (p) {
      snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
      p->temporada = temp;
      e->emVoo = 1; nVoo++;
      if (pthread_create(&f, NULL, buscar, p) == 0) pthread_detach(f);
      else { free(p); e->emVoo = 0; nVoo--; e->quando = agora; }
    }
  }
  return e;
}

int imdbep_nota(const char *serie, int temporada, int episodio) {
  char id[16];
  Entrada *e;
  int r = 0, i;
  if (temporada <= 0 || episodio <= 0 || !soImdb(serie, id, sizeof id)) return 0;
  trancar();
  e = obter(id, temporada);
  if (e) for (i = 0; i < e->n; i++) if (e->num[i] == episodio) { r = e->nota[i]; break; }
  destrancar();
  return r;
}

int imdbep_carregando(const char *serie, int temporada) {
  char id[16];
  Entrada *e;
  int r = 0;
  if (temporada < 0 || !soImdb(serie, id, sizeof id)) return 0;
  trancar();
  e = achar(id, temporada);
  r = !e || e->emVoo || !e->quando;
  destrancar();
  return r;
}

int imdbep_nota_titulo(const char *imdb) {
  char id[16];
  Entrada *e;
  int r = 0, i;
  if (!soImdb(imdb, id, sizeof id)) return 0;
  trancar();
  // A series already fetched for some season has the title rating for free.
  for (i = 0; i < nTab; i++)
    if (!strcmp(tab[i].imdb, id) && tab[i].notaTitulo > 0) {
      r = tab[i].notaTitulo; tab[i].uso = SDL_GetTicks(); break;
    }
  if (!r) { e = obter(id, 0); if (e) r = e->notaTitulo; }
  destrancar();
  return r;
}
