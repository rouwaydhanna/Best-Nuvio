#include "imdbep.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

// 4 pages of 50: enough for any normal season and for long anime seasons that
// IMDb keeps as one (One Piece-sized ones stop at 200, which is fine).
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

// ---- parsing ---------------------------------------------------------------

// strstr bounded by `fim`.
static const char *acharEm(const char *p, const char *fim, const char *agulha) {
  size_t n = strlen(agulha);
  for (; p && p + n <= fim; p++)
    if (*p == *agulha && !memcmp(p, agulha, n)) return p;
  return NULL;
}

int imdbep_ler(const char *json, int *notaTitulo, int *num, int *nota, int max,
               char *cursor, unsigned tamCursor) {
  const char *fim, *eps, *p;
  int n = 0;
  if (cursor && tamCursor) cursor[0] = 0;
  if (!json) return 0;
  fim = json + strlen(json);
  // The title's own rating comes BEFORE the episodes block (GraphQL keeps the
  // query's field order), so it is read only up to there — otherwise the first
  // episode's rating would be taken for the series'.
  eps = acharEm(json, fim, "\"episodes\"");
  { double v = js_num(json, eps ? eps : fim, "aggregateRating", 0.0);
    if (v > 0.0 && notaTitulo) *notaTitulo = (int)(v * 10.0 + 0.5); }
  if (!eps) return 0;
  for (p = js_array(eps, fim, "edges"); p && n < max; p = js_prox(js_fim(p))) {
    const char *pe = js_fim(p);
    const char *en;
    double v = js_num(p, pe, "aggregateRating", 0.0);
    int ep = 0;
    // series.displayableEpisodeNumber.episodeNumber.displayableProperty.value.plainText
    en = acharEm(p, pe, "\"episodeNumber\"");
    if (en) ep = (int)js_num(en, pe, "plainText", 0.0);
    // Minimal query shape: series.episodeNumber.episodeNumber (a number). js_num
    // skips the first key, whose value is an object.
    if (en && ep <= 0) ep = (int)js_num(en, pe, "episodeNumber", 0.0);
    // Sorted EPISODE_THEN_RELEASE ascending: the position is the fallback.
    if (ep <= 0) ep = n + 1;
    num[n] = ep;
    nota[n] = v > 0.0 ? (int)(v * 10.0 + 0.5) : 0;
    n++;
  }
  if (cursor && acharEm(eps, fim, "\"hasNextPage\":true"))
    js_texto(eps, fim, "endCursor", cursor, tamCursor);
  return n;
}

// Percent-encodes a GraphQL query for the URL.
static void codificar(const char *s, char *dst, size_t tam) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  dst[k] = 0;
}

typedef struct { char imdb[16]; int temporada; } Pedido;

// THE REQUEST HAS FALLBACKS (1.5.51). 1.5.48 sent one GET form and Roro saw no
// rating anywhere; the cloud sandbox cannot reach IMDb, so which part IMDb
// refused is unknown. Now each page tries, in order:
//   0. POST of {"query": ...} — the exact form of a public script known to work
//      (api.graphql.imdb.com + JSON body), with the web client's headers;
//   1. GET with the query in the URL and the Referer — the form trailerimdb.c
//      already uses successfully on the TV;
// and each with two query shapes: the full one (sort + pageInfo + the
// displayable episode number) and a minimal one (episodeNumber{episodeNumber}).
// The first combination that returns data is remembered for the session.
// Every failure logs "[imdbep] ... HTTP <code>: <start of body>".
static int metodoBom = -1, formaBoa = -1;

static void montarConsulta(char *q, size_t tam, const Pedido *p, int forma,
                           const char *cursor) {
  char depois[300] = "";
  if (p->temporada <= 0) {
    snprintf(q, tam, "{title(id:\"%s\"){ratingsSummary{aggregateRating voteCount}}}", p->imdb);
    return;
  }
  if (cursor && cursor[0]) snprintf(depois, sizeof depois, ",after:\"%s\"", cursor);
  if (forma == 0)
    snprintf(q, tam,
      "{title(id:\"%s\"){ratingsSummary{aggregateRating voteCount} "
      "episodes{episodes(first:%d%s,filter:{includeSeasons:[\"%d\"]},"
      "sort:{by:EPISODE_THEN_RELEASE,order:ASC}){"
      "pageInfo{hasNextPage endCursor} "
      "edges{node{id ratingsSummary{aggregateRating voteCount} "
      "series{displayableEpisodeNumber{episodeNumber{displayableProperty{value{plainText}}}}}}}}}}}",
      p->imdb, IE_PAGINA, depois, p->temporada);
  else
    snprintf(q, tam,
      "{title(id:\"%s\"){ratingsSummary{aggregateRating} "
      "episodes{episodes(first:%d%s,filter:{includeSeasons:[\"%d\"]}){"
      "pageInfo{hasNextPage endCursor} "
      "edges{node{id ratingsSummary{aggregateRating} "
      "series{episodeNumber{episodeNumber seasonNumber}}}}}}}}",
      p->imdb, IE_PAGINA, depois, p->temporada);
}

// JSON string escape of the query for the POST body.
static void corpoJson(const char *q, char *dst, size_t tam) {
  size_t k = 0;
  k += (size_t)snprintf(dst, tam, "{\"query\":\"");
  for (; *q && k + 4 < tam; q++) {
    if (*q == '"' || *q == '\\') dst[k++] = '\\';
    dst[k++] = *q;
  }
  if (k + 3 < tam) { dst[k++] = '"'; dst[k++] = '}'; }
  dst[k] = 0;
}

// One attempt. Returns the body only when it carries data (a "data" with a
// title), else NULL; *respondeu = 1 when the server answered at all.
static char *tentar(const Pedido *p, int metodo, int forma, const char *cursor,
                    int *respondeu) {
  static const char *const cabsGet[] = {
    "Accept: application/json",
    "Content-Type: application/json",
    "Referer: https://www.imdb.com/",
    NULL };
  static const char *const cabsPost[] = {
    "Accept: application/graphql+json, application/json",
    "Origin: https://www.imdb.com",
    "Referer: https://www.imdb.com/",
    "x-imdb-client-name: imdb-web-next",
    "x-imdb-user-language: en-US",
    "x-imdb-user-country: US",
    NULL };
  char q[1200], url[4096];
  char *corpo = NULL;
  int st = 0;
  montarConsulta(q, sizeof q, p, forma, cursor);
#ifdef __EMSCRIPTEN__
  // Samsung: the browser drops the Referer (see trailerimdb.h). No source there.
  (void)cabsGet; (void)cabsPost; (void)url; (void)metodo; (void)st;
  *respondeu = 0;
  return NULL;
#else
  if (metodo == 0) {
    char json[1600];
    corpoJson(q, json, sizeof json);
    corpo = rede_postar_st("https://api.graphql.imdb.com/", 15, cabsPost, json, &st);
  } else {
    char cod[3600];
    codificar(q, cod, sizeof cod);
    snprintf(url, sizeof url, "https://api.graphql.imdb.com/?query=%s", cod);
    corpo = rede_baixar_st(url, 15, cabsGet, &st);
  }
  if (corpo) *respondeu = 1;
  if (corpo && st >= 200 && st < 300 && strstr(corpo, "\"title\":{")) return corpo;
  printf("[imdbep] %s s%d %s forma %d: HTTP %d: %.300s\n", p->imdb, p->temporada,
         metodo == 0 ? "POST" : "GET", forma, st, corpo ? corpo : "(sem resposta)");
  fflush(stdout);
  free(corpo);
  return NULL;
#endif
}

static void *buscar(void *arg) {
  Pedido ped = *(Pedido *)arg;
  int num[IE_EP_MAX], nota[IE_EP_MAX], n = 0, notaT = 0, pag, respondeu = 0;
  char cursor[256] = "";
  Entrada *e;
  free(arg);
  for (pag = 0; pag < (ped.temporada > 0 ? IE_PAGINAS : 1); pag++) {
    char *corpo = NULL;
    int lidos, m, f;
    // The combination that worked before goes first; then the rest.
    if (metodoBom >= 0) corpo = tentar(&ped, metodoBom, formaBoa, cursor, &respondeu);
    for (m = 0; !corpo && m < 2; m++)
      for (f = 0; !corpo && f < 2; f++) {
        if (m == metodoBom && f == formaBoa) continue;
        corpo = tentar(&ped, m, f, cursor, &respondeu);
        if (corpo) { metodoBom = m; formaBoa = f;
          printf("[imdbep] usando %s forma %d\n", m == 0 ? "POST" : "GET", f); }
      }
    if (!corpo) break;
    lidos = imdbep_ler(corpo, &notaT, num + n, nota + n, IE_EP_MAX - n,
                       cursor, sizeof cursor);
    free(corpo);
    n += lidos;
    if (!cursor[0] || n >= IE_EP_MAX) break;
  }
  printf("[imdbep] %s s%d: %s nota %d, %d episodios\n", ped.imdb, ped.temporada,
         respondeu ? "respondeu" : "sem resposta", notaT, n);
  fflush(stdout);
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
