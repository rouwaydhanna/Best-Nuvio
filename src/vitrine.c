// Discover: rows and categories instead of a filter + grid.
//
// WHY (Roro, 2026-12-07): the old Explore tab was a grid with Type / Catalog /
// Genre filters over the same addon catalogs the Home already shows, with no
// hint of where anything came from, "so why would I use it?". Modern clients
// (Netflix, Apple TV, Google TV, Plex Discover) make Discover a page of rows:
// what's trending, what's new, what's on each streaming service, and genre
// shortcuts. This screen does that, and every row names its source.
//
// SOURCES. TMDB for the title rows (trending/popular/top rated/now playing/on
// the air, and /discover with genre or watch provider filters). Streaming
// availability on TMDB is JustWatch data, per region, so the services row and
// the service pages are per region; the region is detected from the system
// locale and can be changed from the last tile of the services row (saved in
// NUVIO_DADOS/vitrine-regiao.txt). Without a TMDB key the page shows the
// catalogs of the person's own addons instead.
//
// PAGES. Level 0 is the main page. A service or genre tile pushes level 1, a
// page of rows filtered by that service/genre. BACK pops it, keeping the
// focus where it was on the main page.
//
// THREADING. URLs are built on the UI thread. One worker downloads and parses
// rows, nearest to the focused row first, and hands the result over in
// `pend*`; the UI thread adopts it in vitrine_atualizar. Drawing never touches
// a buffer the worker writes.
//
// LOOK. Same rules as the Home (see ui-smoothness notes): focus is a spring,
// never a flag; a row shows its posters with one fade once the row is there
// (no per-card pop-in); text colours are fixed rasters crossfaded by alpha.
#include "esqueleto.h"
#include "vitrine.h"
#include "arteausente.h"
#include "ajustes.h"
#include "catalogo.h"
#include "descoberta.h"
#include "addons.h"
#include "rede.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include "dados.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "cartaorot.h"
#include "novoep.h"
#include "disponivel.h"
#include "trakt.h"
#include "imdbep.h"
#include "badges.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#ifndef VT_TMDB
#define VT_TMDB "https://api.themoviedb.org/3"
#endif
#ifndef VT_TMDB_IMG
#define VT_TMDB_IMG "https://image.tmdb.org/t/p/"
#endif

#define VT_ITENS     40    // two TMDB pages; watched titles are dropped
#define VT_TOP       10
#define VT_FIL_MAX   24
#define VT_X         NV_CONTENT_PAD
#define VT_LINHAS_Y  520.0f   // top of the focused row
#define VT_POSTER_W  176.0f
#define VT_POSTER_H  264.0f
#define VT_TILE_W    300.0f
#define VT_TILE_H    168.0f
#define VT_SERV_W    176.0f
#define VT_GAP       22.0f
#define VT_TITULO_H  52.0f
#define VT_ENTRE     40.0f

typedef struct {
  char id[40], tipo[8], titulo[128], poster[300], fundo[300], ano[8];
  char sinopse[480];
  int nota;      // x10; for a service: display priority
  long tmdb;
  char imdb[16]; // "tt..." resolved from TMDB (external_ids), "" = unknown
} VItem;

enum { FIL_POSTER, FIL_SERVICOS, FIL_GENEROS };
enum { MODO_TMDB, MODO_ADDON, MODO_PROVEDORES, MODO_ESCOLHAS, MODO_PORQUE };
enum { E_VAZIO, E_CARREGANDO, E_PRONTO, E_ERRO };

typedef struct {
  int tipo, modo;
  int paginas;          // TMDB pages to fetch (1 or 2)
  int top;              // Top 10: rank numerals, nothing filtered out
  int semente;          // MODO_PORQUE: 0 = latest movie, 1 = latest show
  char titulo[96], fonte[96], url[900], tipoPadrao[8];
  char pendTitulo[96];  // worker -> UI: a title known only after the fetch
  Uint32 dispPronto, dispConf;   // availability badges: row-level fade-in
  int estado;
  VItem *it; int n;
  VItem *pend; int pendN, pendPronto;   // worker -> UI handoff
  int col;
  float scrollX, velX, alfa;
  float foco[VT_ITENS + 24];
} VFil;

typedef struct {
  char sobrancelha[96];
  char titulo[96];         // level 1 only: "Netflix", "Comedy"
  VFil fil[VT_FIL_MAX];
  int n, linha;
  float scrollY, velY;
} VPag;

static VPag pag[2];
static int nivel;
static float nivelAlfa = 1.0f;   // fade-in when a page is pushed/popped
static int sair, pedido = -1, iniciado;
static unsigned geracao;                   // bumps when pages are rebuilt
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  sinal = PTHREAD_COND_INITIALIZER;
static int fioVivo;

// ---- region -----------------------------------------------------------------
static char regiao[3] = "US";
static const struct { const char *cod, *nome; } REGIOES[] = {
  {"US","Estados Unidos"}, {"GB","Reino Unido"}, {"CA","Canadá"},
  {"AU","Austrália"}, {"IE","Irlanda"}, {"SE","Suécia"}, {"NO","Noruega"},
  {"DK","Dinamarca"}, {"FI","Finlândia"}, {"DE","Alemanha"},
  {"NL","Holanda"}, {"BE","Bélgica"}, {"FR","França"}, {"ES","Espanha"},
  {"IT","Itália"}, {"PT","Portugal"}, {"BR","Brasil"}, {"MX","México"},
  {"IN","Índia"}, {"JP","Japão"},
};
#define N_REGIOES ((int)(sizeof REGIOES / sizeof REGIOES[0]))
static int listaRegiao, cursorRegiao;
static float listaAlfa;

void vitrine_regiao_de_locale(const char *loc, char out[3]) {
  out[0] = 'U'; out[1] = 'S'; out[2] = 0;
  if (!loc) return;
  // "sv_SE", "en-US", "pt_BR.UTF-8": the country is the two letters after
  // the first '_' or '-'.
  const char *p = loc;
  while (*p && *p != '_' && *p != '-') p++;
  if (!*p || !isalpha((unsigned char)p[1]) || !isalpha((unsigned char)p[2])) return;
  if (p[3] && isalpha((unsigned char)p[3])) return;   // "zh-Hans": script, not country
  out[0] = (char)toupper((unsigned char)p[1]);
  out[1] = (char)toupper((unsigned char)p[2]);
}

static const char *nomeRegiao(const char *cod) {
  for (int i = 0; i < N_REGIOES; i++)
    if (!strcmp(REGIOES[i].cod, cod)) return REGIOES[i].nome;
  return cod;
}

void vitrine_regiao_ler(char regiao[3]) {
  regiao[0] = 'U'; regiao[1] = 'S'; regiao[2] = 0;
  char *s = dados_ler("vitrine-regiao.txt");
  if (s && isalpha((unsigned char)s[0]) && isalpha((unsigned char)s[1])) {
    regiao[0] = (char)toupper((unsigned char)s[0]);
    regiao[1] = (char)toupper((unsigned char)s[1]);
    regiao[2] = 0;
    free(s);
    return;
  }
  free(s);
  // Override for testing: NV_REGIAO=SE.
  const char *env = getenv("NV_REGIAO");
  if (env && strlen(env) == 2) {
    regiao[0] = (char)toupper((unsigned char)env[0]);
    regiao[1] = (char)toupper((unsigned char)env[1]);
    return;
  }
#if SDL_VERSION_ATLEAST(2, 0, 14)
  SDL_Locale *l = SDL_GetPreferredLocales();
  if (l) {
    for (SDL_Locale *q = l; q->language; q++)
      if (q->country && strlen(q->country) == 2) {
        regiao[0] = (char)toupper((unsigned char)q->country[0]);
        regiao[1] = (char)toupper((unsigned char)q->country[1]);
        regiao[2] = 0;
        SDL_free(l);
        return;
      }
    SDL_free(l);
  }
#endif
  vitrine_regiao_de_locale(getenv("LANG"), regiao);
}

static void lerRegiao(void) { vitrine_regiao_ler(regiao); }

// ---- static categories -------------------------------------------------------
// Movie genre id, TV genre id (0 = TMDB has no TV genre for it), colour.
static const struct { const char *nome; int filme, serie; float r, g, b; } GENEROS[] = {
  {"Ação",              28, 10759, .78f, .22f, .18f},
  {"Comédia",           35,    35, .93f, .62f, .16f},
  {"Drama",             18,    18, .36f, .27f, .62f},
  {"Ficção científica", 878, 10765, .16f, .48f, .80f},
  {"Terror",            27,     0, .45f, .08f, .10f},
  {"Suspense",          53,     0, .24f, .30f, .36f},
  {"Crime",             80,    80, .30f, .30f, .30f},
  {"Animação",          16,    16, .12f, .68f, .62f},
  {"Família",        10751, 10751, .36f, .66f, .28f},
  {"Documentário",      99,    99, .52f, .44f, .30f},
  {"Romance",        10749,     0, .82f, .30f, .48f},
  {"Mistério",        9648,  9648, .20f, .22f, .44f},
  {"Fantasia",          14, 10765, .55f, .30f, .70f},
  {"Aventura",          12, 10759, .14f, .56f, .40f},
  {"Guerra",         10752, 10768, .40f, .42f, .26f},
  {"Faroeste",          37,    37, .66f, .40f, .20f},
};
#define N_GENEROS ((int)(sizeof GENEROS / sizeof GENEROS[0]))

// Subscription services we show (TMDB watch provider ids). The order and
// which ones appear come from TMDB's per-region list; this is the filter
// that leaves out rent/buy stores. Names are only the fallback when the list
// can't be fetched.
static const struct { int id; const char *nome; float r, g, b; } SERVICOS_CONHECIDOS[] = {
  {8, "Netflix", .70f, .04f, .08f}, {9, "Prime Video", .00f, .45f, .80f},
  {119, "Prime Video", .00f, .45f, .80f}, {337, "Disney+", .05f, .20f, .55f},
  {1899, "Max", .00f, .18f, .85f}, {350, "Apple TV+", .12f, .12f, .12f},
  {15, "Hulu", .10f, .70f, .40f}, {531, "Paramount+", .00f, .38f, .95f},
  {386, "Peacock", .15f, .15f, .15f}, {76, "Viaplay", .20f, .10f, .45f},
  {1773, "SkyShowtime", .10f, .10f, .40f}, {283, "Crunchyroll", .95f, .45f, .05f},
  {2303, "Paramount+", .00f, .38f, .95f}, {39, "NOW", .12f, .12f, .12f},
  {29, "Sky Go", .10f, .25f, .60f}, {381, "Canal+", .10f, .10f, .10f},
  {167, "Claro video", .80f, .10f, .10f}, {307, "Globoplay", .90f, .30f, .10f},
  {122, "Hotstar", .05f, .10f, .30f}, {84, "U-NEXT", .10f, .10f, .10f},
};
#define N_SERV_CONHECIDOS ((int)(sizeof SERVICOS_CONHECIDOS / sizeof SERVICOS_CONHECIDOS[0]))
static int servicoConhecido(int id) {
  for (int i = 0; i < N_SERV_CONHECIDOS; i++)
    if (SERVICOS_CONHECIDOS[i].id == id) return i;
  return -1;
}

// ---- my services -----------------------------------------------------------
// The services Roro actually pays for (Roro, 2026-12-09: "New on your
// services"). Marked by HOLDING OK on a tile of the services row; saved as
// TMDB provider ids in NUVIO_DADOS/vitrine-meus-servicos.txt. With none
// marked the "new on your services" rows don't exist, so they are opt-in.
//
// LEAVING SOON was asked too and is left out on purpose: TMDB's provider data
// (JustWatch) says where a title IS, never until when, and JustWatch has no
// public API for expiry dates. A row built on a guess would be wrong.
#define VT_MEUS_MAX 16
#define VT_MEUS_ARQ "vitrine-meus-servicos.txt"
static long meus[VT_MEUS_MAX];
static int nMeus, meusLidos;
static int filNovosF = -1, filNovosS = -1;   // rows on the main page
static Uint32 okDesde;                      // OK held on a service tile
static int okConsumido;

static void lerMeus(void) {
  if (meusLidos) return;
  meusLidos = 1;
  char *t = dados_ler(VT_MEUS_ARQ), *p = t;
  while (p && *p && nMeus < VT_MEUS_MAX) {
    long id = strtol(p, &p, 10);
    if (id > 0) meus[nMeus++] = id;
    while (*p && (*p < '0' || *p > '9')) p++;
  }
  free(t);
}
static void gravarMeus(void) {
  char t[VT_MEUS_MAX * 12 + 4] = "";
  size_t k = 0;
  for (int i = 0; i < nMeus; i++)
    k += (size_t)snprintf(t + k, sizeof t - k, "%s%ld", i ? "," : "", meus[i]);
  if (nMeus) dados_gravar(VT_MEUS_ARQ, t); else dados_apagar(VT_MEUS_ARQ);
}
static int ehMeu(long id) {
  for (int i = 0; i < nMeus; i++) if (meus[i] == id) return 1;
  return 0;
}

// ---- parsing -----------------------------------------------------------------
static int deTmdb(const char *p, const char *f, const char *tipoPadrao, VItem *d) {
  char v[400], mt[12] = "";
  memset(d, 0, sizeof *d);
  js_texto(p, f, "media_type", mt, sizeof mt);
  if (mt[0] && strcmp(mt, "movie") && strcmp(mt, "tv")) return 0;   // people
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_texto(p, f, "title", d->titulo, sizeof d->titulo) &&
      !js_texto(p, f, "name", d->titulo, sizeof d->titulo)) return 0;
  if (!js_texto(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, VT_TMDB_IMG "w342%s", v);
  if (js_texto(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->fundo, sizeof d->fundo, VT_TMDB_IMG "w1280%s", v);
  snprintf(d->tipo, sizeof d->tipo, "%s",
           !strcmp(mt, "tv") ? "series" : !strcmp(mt, "movie") ? "movie" : tipoPadrao);
  d->tmdb = id;
  snprintf(d->id, sizeof d->id, "tmdb:%ld", id);
  char dt[16] = "";
  if (!js_texto(p, f, "release_date", dt, sizeof dt))
    js_texto(p, f, "first_air_date", dt, sizeof dt);
  snprintf(d->ano, sizeof d->ano, "%.4s", dt);
  d->nota = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_texto(p, f, "overview", d->sinopse, sizeof d->sinopse);
  return 1;
}

static int deAddon(const char *p, const char *f, const char *tipoPadrao, VItem *d) {
  char v[32] = "";
  memset(d, 0, sizeof *d);
  if (!js_texto(p, f, "id", d->id, sizeof d->id) || !d->id[0]) return 0;
  if (!js_texto(p, f, "name", d->titulo, sizeof d->titulo)) return 0;
  js_texto(p, f, "poster", d->poster, sizeof d->poster);
  if (!d->poster[0]) return 0;
  js_texto(p, f, "background", d->fundo, sizeof d->fundo);
  if (!js_texto(p, f, "type", d->tipo, sizeof d->tipo))
    snprintf(d->tipo, sizeof d->tipo, "%s", tipoPadrao);
  js_texto(p, f, "releaseInfo", d->ano, sizeof d->ano);
  js_texto(p, f, "description", d->sinopse, sizeof d->sinopse);
  if (js_texto(p, f, "imdbRating", v, sizeof v)) d->nota = (int)(atof(v) * 10 + .5);
  return 1;
}

static int deProvedor(const char *p, const char *f, VItem *d) {
  char v[300] = "";
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "provider_id", 0.0);
  if (id <= 0 || servicoConhecido((int)id) < 0) return 0;
  d->tmdb = id;
  js_texto(p, f, "provider_name", d->titulo, sizeof d->titulo);
  if (js_texto(p, f, "logo_path", v, sizeof v) && v[0] == '/')
    snprintf(d->poster, sizeof d->poster, VT_TMDB_IMG "w300%s", v);
  d->nota = (int)js_num(p, f, "display_priority", 999.0);
  return 1;
}

static int porPrioridade(const void *a, const void *b) {
  return ((const VItem *)a)->nota - ((const VItem *)b)->nota;
}

// Parses a body, appending to v[n..max); returns the new count. Titles already
// in the array (same TMDB id, or same addon id) are skipped: page 2 of a TMDB
// list can repeat page 1's tail.
static int analisarEm(int modo, const char *tipoPadrao, const char *corpo,
                      VItem *v, int n, int max) {
  if (!corpo) return n;
  const char *p = js_array(corpo, NULL, modo == MODO_ADDON ? "metas" : "results");
  for (; p && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    int ok = modo == MODO_ADDON ? deAddon(p, f, tipoPadrao, &v[n])
           : modo == MODO_PROVEDORES ? deProvedor(p, f, &v[n])
           : deTmdb(p, f, tipoPadrao, &v[n]);
    if (!ok) continue;
    int dup = 0;
    for (int j = 0; j < n && !dup; j++)
      dup = modo == MODO_PROVEDORES ? !strcmp(v[j].titulo, v[n].titulo)   // Prime: ids 9 and 119
          : modo == MODO_ADDON ? !strcmp(v[j].id, v[n].id)
          : (v[j].tmdb == v[n].tmdb && !strcmp(v[j].tipo, v[n].tipo));
    if (dup) continue;
    n++;
  }
  return n;
}

// Parses a body into a new array; returns the count (0 = nothing usable).
static int analisar(int modo, const char *tipoPadrao, const char *corpo, VItem **out) {
  *out = NULL;
  if (!corpo) return 0;
  VItem *v = calloc(VT_ITENS, sizeof *v);
  if (!v) return 0;
  int n = analisarEm(modo, tipoPadrao, corpo, v, 0, VT_ITENS);
  if (modo == MODO_PROVEDORES && n > 1) qsort(v, (size_t)n, sizeof *v, porPrioridade);
  if (modo == MODO_PROVEDORES && n > 10) n = 10;
  if (!n) { free(v); return 0; }
  *out = v;
  return n;
}

// ---- TMDB -> IMDb ids -----------------------------------------------------------
// WHY (Roro, 2026-12-11: "the labels and score don't work well, not like they
// do on the home screen"). TMDB lists carry only TMDB ids, so every Discover
// card was "tmdb:<n>". The Home's labels all key on the IMDb id: the source
// addons are asked "tt123" (most answer nothing for "tmdb:<n>", so the
// availability pill was missing or wrong), the IMDb rating comes from the
// dataset by "tt", and the new-episode tag follows "tt" too. So each title's
// IMDb id is looked up once (/movie|tv/<id>/external_ids), in parallel, before
// its row is shown, and kept on disk for good (ids never change).
typedef struct { long tmdb; char serie; char imdb[13]; } MapaId;   // imdb "-" = none
static MapaId *mapa;
static int nMapa, capMapa, mapaLido, mapaSujo;
static pthread_mutex_t mapaTrava = PTHREAD_MUTEX_INITIALIZER;
#define VT_MAPA_ARQ "vitrine-imdb.txt"

static MapaId *mapaAchar(long tmdb, int serie) {
  for (int i = nMapa - 1; i >= 0; i--)
    if (mapa[i].tmdb == tmdb && mapa[i].serie == serie) return &mapa[i];
  return NULL;
}
static void mapaPor(long tmdb, int serie, const char *imdb) {
  MapaId *m = mapaAchar(tmdb, serie);
  if (!m) {
    if (nMapa >= capMapa) {
      int cap = capMapa ? capMapa * 2 : 1024;
      MapaId *nv = realloc(mapa, (size_t)cap * sizeof *nv);
      if (!nv) return;
      mapa = nv; capMapa = cap;
    }
    m = &mapa[nMapa++];
    m->tmdb = tmdb; m->serie = (char)serie;
  }
  snprintf(m->imdb, sizeof m->imdb, "%s", imdb && imdb[0] ? imdb : "-");
  mapaSujo = 1;
}
// Under mapaTrava.
static void mapaLer(void) {
  if (mapaLido) return;
  mapaLido = 1;
  char *t = dados_ler(VT_MAPA_ARQ);
  if (!t) return;
  for (char *l = t; l && *l;) {
    char *fim = strchr(l, '\n');
    if (fim) *fim = 0;
    char tp = 0, id[16] = ""; long tm = 0;
    if (sscanf(l, "%c %ld %15s", &tp, &tm, id) == 3 && tm > 0)
      mapaPor(tm, tp == 's', id);
    l = fim ? fim + 1 : NULL;
  }
  free(t);
  mapaSujo = 0;
}
static void mapaGravar(void) {
  if (!mapaSujo) return;
  size_t cap = (size_t)nMapa * 32 + 16, k = 0;
  char *t = malloc(cap);
  if (!t) return;
  for (int i = 0; i < nMapa; i++)
    k += (size_t)snprintf(t + k, cap - k, "%c %ld %s\n", mapa[i].serie ? 's' : 'm',
                          mapa[i].tmdb, mapa[i].imdb);
  t[k] = 0;
  dados_gravar_leve(VT_MAPA_ARQ, t);
  free(t);
  mapaSujo = 0;
}

typedef struct { VItem *v; int n; int prox; pthread_mutex_t *tr; } LoteIds;
static void *fioIds(void *u) {
  LoteIds *l = u;
  for (;;) {
    pthread_mutex_lock(l->tr);
    int i = l->prox++;
    pthread_mutex_unlock(l->tr);
    if (i >= l->n) return NULL;
    VItem *v = &l->v[i];
    if (v->imdb[0] || v->tmdb <= 0) continue;
    char url[300], id[24] = "";
    snprintf(url, sizeof url, VT_TMDB "/%s/%ld/external_ids?api_key=%s",
             strcmp(v->tipo, "series") ? "movie" : "tv", v->tmdb, desc_chave_tmdb());
    char *c = rede_baixar(url, 10);
    if (!c) continue;                    // network: ask again next time
    js_texto(c, NULL, "imdb_id", id, sizeof id);
    free(c);
    pthread_mutex_lock(&mapaTrava);
    mapaPor(v->tmdb, !strcmp(v->tipo, "series"), id[0] == 't' ? id : "-");
    pthread_mutex_unlock(&mapaTrava);
    if (id[0] == 't') snprintf(v->imdb, sizeof v->imdb, "%s", id);
  }
}

// Fills v[].imdb from the map, then asks TMDB for the rest, 8 at a time.
static void resolverImdb(VItem *v, int n) {
  int falta = 0;
  pthread_mutex_lock(&mapaTrava);
  mapaLer();
  for (int i = 0; i < n; i++) {
    if (v[i].tmdb <= 0 || !strncmp(v[i].id, "tt", 2)) {
      if (!strncmp(v[i].id, "tt", 2)) snprintf(v[i].imdb, sizeof v[i].imdb, "%s", v[i].id);
      continue;
    }
    MapaId *m = mapaAchar(v[i].tmdb, !strcmp(v[i].tipo, "series"));
    if (m) { if (m->imdb[0] == 't') snprintf(v[i].imdb, sizeof v[i].imdb, "%s", m->imdb); }
    else falta++;
  }
  pthread_mutex_unlock(&mapaTrava);
  if (falta && desc_chave_tmdb() && desc_chave_tmdb()[0]) {
    pthread_mutex_t tr = PTHREAD_MUTEX_INITIALIZER;
    LoteIds l = { v, n, 0, &tr };
    pthread_t t[8]; int nt = 0;
    for (int k = 0; k < 8 && k < falta; k++)
      if (pthread_create(&t[nt], NULL, fioIds, &l) == 0) nt++;
    if (!nt) fioIds(&l);
    for (int k = 0; k < nt; k++) pthread_join(t[k], NULL);
    pthread_mutex_lock(&mapaTrava);
    mapaGravar();
    pthread_mutex_unlock(&mapaTrava);
  }
}

// ---- personal rows -----------------------------------------------------------------
// WHY (Roro, 2026-12-11: "I don't find myself using it ... I want nice and
// relevant content there"). Netflix, Prime and Plex all open discovery with
// rows built from what you watched ("Top picks for you", "Because you watched
// X"); a page of the same global charts for everyone is what nobody opens.
// Seeds = the latest distinct titles in the person's Trakt history
// (/sync/history, the account's own token). TMDB's /recommendations of each
// seed then make the rows: "Because you watched <movie>", "Because you watched
// <show>", and "Top picks for you", the titles recommended by several of the
// recent seeds at once, ranked by how many and how high. No Trakt link = the
// rows stay hidden.
#define VT_SEMENTES 8
typedef struct { long tmdb; int serie; char titulo[96]; } Semente;
static Semente sementes[VT_SEMENTES];
static int nSementes = -1;          // -1 = not read yet (worker thread only)
static time_t sementesQuando;

static void lerSementes(void) {
  if (nSementes >= 0 && time(NULL) - sementesQuando < 30 * 60) return;
  const char *cab[4];
  char aut[600], chave[160];
  nSementes = 0;
  sementesQuando = time(NULL);
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) return;
  char *corpo = rede_baixar_com("https://api.trakt.tv/sync/history?limit=80", 12, cab);
  if (!corpo) { sementesQuando = time(NULL) - 29 * 60; return; }   // retry in a minute
  for (const char *p = js_raiz_array(corpo); p && nSementes < VT_SEMENTES; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    char tp[12] = "";
    js_texto(p, f, "type", tp, sizeof tp);
    int serie = !strcmp(tp, "episode");
    const char *o = strstr(p, serie ? "\"show\"" : "\"movie\"");
    if (!o || o > f || !(o = strchr(o, '{')) || o > f) continue;
    const char *of = js_fim(o);
    Semente s; memset(&s, 0, sizeof s);
    s.serie = serie;
    s.tmdb = (long)js_num(o, of, "tmdb", 0.0);
    js_texto(o, of, "title", s.titulo, sizeof s.titulo);
    if (s.tmdb <= 0 || !s.titulo[0]) continue;
    int dup = 0;
    for (int j = 0; j < nSementes; j++)
      if (sementes[j].tmdb == s.tmdb && sementes[j].serie == s.serie) dup = 1;
    if (!dup) sementes[nSementes++] = s;
  }
  free(corpo);
}

static int recomendacoes(const Semente *s, VItem *v, int max) {
  char url[400];
  snprintf(url, sizeof url, VT_TMDB "/%s/%ld/recommendations?api_key=%s&language=%s",
           s->serie ? "tv" : "movie", s->tmdb, desc_chave_tmdb(), desc_tmdb_idioma());
  char *c = rede_baixar(url, 12);
  int n = analisarEm(MODO_TMDB, s->serie ? "series" : "movie", c, v, 0, max);
  free(c);
  return n;
}

// "Because you watched": the latest movie (semente 0) or show (1).
static int porque(int qual, VItem **out, char *titulo, size_t nt) {
  *out = NULL;
  lerSementes();
  const Semente *s = NULL;
  for (int i = 0; i < nSementes && !s; i++)
    if (sementes[i].serie == qual) s = &sementes[i];
  if (!s) return 0;
  VItem *v = calloc(VT_ITENS, sizeof *v);
  if (!v) return 0;
  int n = recomendacoes(s, v, VT_ITENS);
  if (!n) { free(v); return 0; }
  snprintf(titulo, nt, i18n("Porque você assistiu %s"), s->titulo);
  *out = v;
  return n;
}

// "Top picks for you": recommendations of up to 6 recent seeds, merged. A
// title scores (21 - its rank) per seed that recommends it, so one that comes
// up for several of the things you watched lately wins.
static int escolhas(VItem **out) {
  *out = NULL;
  lerSementes();
  if (nSementes <= 0) return 0;
  int cap = 6 * 20;
  VItem *todos = calloc((size_t)cap, sizeof *todos), *um = calloc(20, sizeof *um);
  int *pts = calloc((size_t)cap, sizeof *pts), n = 0;
  if (!todos || !um || !pts) { free(todos); free(um); free(pts); return 0; }
  for (int s = 0; s < nSementes && s < 6; s++) {
    int k = recomendacoes(&sementes[s], um, 20);
    for (int i = 0; i < k; i++) {
      int j = 0;
      while (j < n && !(todos[j].tmdb == um[i].tmdb && !strcmp(todos[j].tipo, um[i].tipo))) j++;
      int seed = 0;   // never recommend a seed back
      for (int q = 0; q < nSementes; q++)
        if (sementes[q].tmdb == um[i].tmdb && sementes[q].serie == !strcmp(um[i].tipo, "series")) seed = 1;
      if (seed) continue;
      if (j == n) { if (n >= cap) continue; todos[n] = um[i]; pts[n] = 0; n++; }
      pts[j] += 21 - i;
    }
  }
  free(um);
  // Highest score first; ties keep the order they came in (the earlier seed).
  VItem *saida = calloc(VT_ITENS, sizeof *saida);
  int m = 0;
  while (saida && m < VT_ITENS) {
    int best = -1;
    for (int i = 0; i < n; i++)
      if (pts[i] > 0 && (best < 0 || pts[i] > pts[best])) best = i;
    if (best < 0) break;
    saida[m++] = todos[best];
    pts[best] = 0;
  }
  free(todos); free(pts);
  if (!m) { free(saida); return 0; }
  *out = saida;
  return m;
}

// ---- worker ------------------------------------------------------------------
static void *fio(void *u) {
  (void)u;
  pthread_mutex_lock(&trava);
  for (;;) {
    // Nearest unloaded row of the page on screen.
    VPag *pg = &pag[nivel];
    int melhor = -1, dist = 1 << 30;
    for (int i = 0; i < pg->n; i++) {
      VFil *fl = &pg->fil[i];
      if (fl->estado != E_VAZIO || (!fl->url[0] && fl->modo != MODO_ESCOLHAS &&
                                    fl->modo != MODO_PORQUE)) continue;
      int d = i - pg->linha; if (d < 0) d = -d * 2;  // rows below first
      if (d < dist) { dist = d; melhor = i; }
    }
    if (melhor < 0) { pthread_cond_wait(&sinal, &trava); continue; }
    VFil *fl = &pg->fil[melhor];
    fl->estado = E_CARREGANDO;
    char url[900], tipoPadrao[8], titulo[96] = "";
    int modo = fl->modo, niv = nivel, paginas = fl->paginas, semente = fl->semente;
    unsigned ger = geracao;
    snprintf(url, sizeof url, "%s", fl->url);
    snprintf(tipoPadrao, sizeof tipoPadrao, "%s", fl->tipoPadrao);
    pthread_mutex_unlock(&trava);

    VItem *v = NULL;
    int n = 0;
    if (modo == MODO_ESCOLHAS) n = escolhas(&v);
    else if (modo == MODO_PORQUE) n = porque(semente, &v, titulo, sizeof titulo);
    else {
      char *corpo = rede_baixar(url, 12);
      n = analisar(modo, tipoPadrao, corpo, &v);
      free(corpo);
      if (v && modo == MODO_TMDB && paginas > 1 && n >= 15) {
        // Page 2: room for the titles you've already watched to drop out.
        char u2[920];
        snprintf(u2, sizeof u2, "%s&page=2", url);
        corpo = rede_baixar(u2, 12);
        n = analisarEm(modo, tipoPadrao, corpo, v, n, VT_ITENS);
        free(corpo);
      }
    }
    if (v && modo != MODO_PROVEDORES) resolverImdb(v, n);

    pthread_mutex_lock(&trava);
    if (ger == geracao && niv == nivel && melhor < pag[niv].n &&
        pag[niv].fil[melhor].estado == E_CARREGANDO) {
      VFil *alvo = &pag[niv].fil[melhor];
      alvo->pend = v; alvo->pendN = n; alvo->pendPronto = 1;
      snprintf(alvo->pendTitulo, sizeof alvo->pendTitulo, "%s", titulo);
    } else free(v);
  }
  return NULL;
}

static void acordar(void) {
  if (!fioVivo) {
    pthread_t t;
    if (pthread_create(&t, NULL, fio, NULL) == 0) { pthread_detach(t); fioVivo = 1; }
  }
  pthread_cond_signal(&sinal);
}

// ---- page building (UI thread, under the lock) ---------------------------------
static void limparPagina(VPag *pg) {
  for (int i = 0; i < pg->n; i++) {
    free(pg->fil[i].it); free(pg->fil[i].pend);
  }
  memset(pg, 0, sizeof *pg);
}

static VFil *novaFila(VPag *pg, int tipo, const char *titulo, const char *fonte) {
  if (pg->n >= VT_FIL_MAX) return NULL;
  VFil *f = &pg->fil[pg->n++];
  memset(f, 0, sizeof *f);
  f->tipo = tipo;
  snprintf(f->titulo, sizeof f->titulo, "%s", titulo);
  snprintf(f->fonte, sizeof f->fonte, "%s", fonte);
  if (tipo != FIL_POSTER) f->estado = tipo == FIL_GENEROS ? E_PRONTO : E_VAZIO;
  return f;
}

static void filaTmdb(VPag *pg, const char *titulo, const char *tipo,
                     const char *caminho, const char *extra) {
  const char *chave = desc_chave_tmdb();
  VFil *f = novaFila(pg, FIL_POSTER, titulo, "TMDB");
  if (!f) return;
  f->modo = MODO_TMDB;
  f->paginas = 2;
  snprintf(f->tipoPadrao, sizeof f->tipoPadrao, "%s", tipo);
  snprintf(f->url, sizeof f->url, VT_TMDB "%s?api_key=%s&language=%s%s",
           caminho, chave, desc_tmdb_idioma(), extra ? extra : "");
}

static void hoje(char *dst, size_t n) {
  time_t t = time(NULL); struct tm tmv;
  if (localtime_r(&t, &tmv))
    snprintf(dst, n, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  else snprintf(dst, n, "2099-12-31");
}

static int temChave(void) {
  const char *c = desc_chave_tmdb();
  return c && c[0];
}

// Points the two "new on your services" rows at the marked services (or hides
// them when none is marked). Under the lock.
static void apontarNovos(void) {
  VPag *pg = &pag[0];
  char ids[VT_MEUS_MAX * 12 + 4] = "", d[16], ini[24], ini7[24];
  size_t k = 0;
  for (int i = 0; i < nMeus; i++)
    k += (size_t)snprintf(ids + k, sizeof ids - k, "%s%ld", i ? "%7C" : "", meus[i]);
  hoje(d, sizeof d);
  { time_t t = time(NULL) - 90 * 86400; struct tm tmv;
    localtime_r(&t, &tmv);
    snprintf(ini, sizeof ini, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    t = time(NULL) - 7 * 86400;
    localtime_r(&t, &tmv);
    snprintf(ini7, sizeof ini7, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
  for (int q = 0; q < 2; q++) {
    int i = q ? filNovosS : filNovosF;
    if (i < 0 || i >= pg->n) continue;
    VFil *f = &pg->fil[i];
    free(f->it); f->it = NULL; f->n = 0;
    free(f->pend); f->pend = NULL; f->pendN = 0; f->pendPronto = 0;
    f->col = 0; f->scrollX = 0; f->alfa = 0;
    if (!nMeus) { f->url[0] = 0; f->estado = E_PRONTO; continue; }
    snprintf(f->fonte, sizeof f->fonte, "JustWatch via TMDB · %s", regiao);
    if (!q)
      // Digital release (type 4, any country) in the last 90 days AND on one
      // of my services in my region now: what just arrived for streaming.
      snprintf(f->url, sizeof f->url, VT_TMDB "/discover/movie?api_key=%s&language=%s"
               "&watch_region=%s&with_watch_providers=%s&with_watch_monetization_types=flatrate"
               "&with_release_type=4&release_date.gte=%s&release_date.lte=%s"
               "&sort_by=popularity.desc",
               desc_chave_tmdb(), desc_tmdb_idioma(), regiao, ids, ini, d);
    else
      // Shows with an episode out in the last week on one of my services.
      snprintf(f->url, sizeof f->url, VT_TMDB "/discover/tv?api_key=%s&language=%s"
               "&watch_region=%s&with_watch_providers=%s&with_watch_monetization_types=flatrate"
               "&air_date.gte=%s&air_date.lte=%s&sort_by=popularity.desc",
               desc_chave_tmdb(), desc_tmdb_idioma(), regiao, ids, ini7, d);
    f->estado = E_VAZIO;
  }
}

static void montarPrincipal(void) {
  VPag *pg = &pag[0];
  limparPagina(pg);
  filNovosF = filNovosS = -1;
  char reg[48];
  snprintf(reg, sizeof reg, "&region=%s", regiao);
  if (temChave()) {
    snprintf(pg->sobrancelha, sizeof pg->sobrancelha, "%s", "DESCOBRIR");
    // Top 10 today, ranked like the Home's Top 10 row (big numerals).
    filaTmdb(pg, "Top 10 hoje", "movie", "/trending/all/day", NULL);
    if (pg->n) { pg->fil[pg->n - 1].paginas = 1; pg->fil[pg->n - 1].top = 1; }
    // Personal rows from the Trakt history (hidden without a Trakt link).
    { VFil *e = novaFila(pg, FIL_POSTER, "Escolhas para você", "Trakt + TMDB");
      if (e) { e->modo = MODO_ESCOLHAS; snprintf(e->tipoPadrao, sizeof e->tipoPadrao, "movie"); } }
    VFil *s = novaFila(pg, FIL_SERVICOS, "Serviços de streaming", "JustWatch via TMDB");
    if (s) {
      s->modo = MODO_PROVEDORES;
      snprintf(s->url, sizeof s->url,
               VT_TMDB "/watch/providers/movie?api_key=%s&language=%s&watch_region=%s",
               desc_chave_tmdb(), desc_tmdb_idioma(), regiao);
    }
    lerMeus();
    filNovosF = pg->n;
    filaTmdb(pg, "Filmes novos nos seus serviços", "movie", "/discover/movie", NULL);
    filNovosS = pg->n;
    filaTmdb(pg, "Episódios novos nos seus serviços", "series", "/discover/tv", NULL);
    apontarNovos();
    for (int q = 0; q < 2; q++) {
      VFil *b = novaFila(pg, FIL_POSTER, q ? "Porque você assistiu uma série" : "Porque você assistiu um filme",
                         "Trakt + TMDB");
      if (b) { b->modo = MODO_PORQUE; b->semente = q;
               snprintf(b->tipoPadrao, sizeof b->tipoPadrao, "%s", q ? "series" : "movie"); }
    }
    filaTmdb(pg, "Filmes populares", "movie", "/movie/popular", reg);
    filaTmdb(pg, "Séries populares", "series", "/tv/popular", NULL);
    filaTmdb(pg, "Nos cinemas agora", "movie", "/movie/now_playing", reg);
    filaTmdb(pg, "Séries no ar", "series", "/tv/on_the_air", NULL);
    novaFila(pg, FIL_GENEROS, "Gêneros", "TMDB");
    filaTmdb(pg, "Filmes mais bem avaliados", "movie", "/movie/top_rated", reg);
    filaTmdb(pg, "Séries mais bem avaliadas", "series", "/tv/top_rated", NULL);
    filaTmdb(pg, "Em breve nos cinemas", "movie", "/movie/upcoming", reg);
    // Hidden gems: well rated, few votes, recent.
    char extra[200], d[16];
    hoje(d, sizeof d);
    snprintf(extra, sizeof extra,
             "&sort_by=vote_average.desc&vote_count.gte=150&vote_count.lte=1500"
             "&primary_release_date.gte=2015-01-01&primary_release_date.lte=%s", d);
    filaTmdb(pg, "Joias escondidas", "movie", "/discover/movie", extra);
  } else {
    // No TMDB key: the person's own addon catalogs, named by addon.
    snprintf(pg->sobrancelha, sizeof pg->sobrancelha, "%s", "DESCOBRIR");
    const char *tipos[2] = {"movie", "series"};
    for (int k = 0; k < 2; k++)
      for (int i = 0; i < desc_discover_n(tipos[k]) && pg->n < VT_FIL_MAX; i++) {
        DescCatalogo c;
        if (!desc_discover_item(tipos[k], i, &c)) continue;
        const char *base = addons_base(c.addon);
        if (!base || !base[0]) continue;
        VFil *f = novaFila(pg, FIL_POSTER, c.nome, c.nomeAddon);
        if (!f) break;
        f->modo = MODO_ADDON;
        snprintf(f->tipoPadrao, sizeof f->tipoPadrao, "%s", tipos[k]);
        snprintf(f->url, sizeof f->url, "%s/catalog/%s/%s.json", base, tipos[k], c.id);
      }
  }
}

// Level 1 page for a streaming service or a genre.
static void montarServico(const VItem *s) {
  VPag *pg = &pag[1];
  limparPagina(pg);
  snprintf(pg->titulo, sizeof pg->titulo, "%s", s->titulo);
  snprintf(pg->sobrancelha, sizeof pg->sobrancelha, "%s", "SERVIÇO DE STREAMING");
  char base[160], extra[400], d[16];
  hoje(d, sizeof d);
  snprintf(base, sizeof base, "&watch_region=%s&with_watch_providers=%ld"
           "&with_watch_monetization_types=flatrate", regiao, s->tmdb);
  snprintf(extra, sizeof extra, "%s&sort_by=popularity.desc", base);
  filaTmdb(pg, "Filmes populares", "movie", "/discover/movie", extra);
  filaTmdb(pg, "Séries populares", "series", "/discover/tv", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=primary_release_date.desc"
           "&vote_count.gte=20&primary_release_date.lte=%s", base, d);
  filaTmdb(pg, "Filmes recentes", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=first_air_date.desc"
           "&vote_count.gte=10&first_air_date.lte=%s", base, d);
  filaTmdb(pg, "Séries recentes", "series", "/discover/tv", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=vote_average.desc&vote_count.gte=500", base);
  filaTmdb(pg, "Filmes mais bem avaliados", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "%s&sort_by=vote_average.desc&vote_count.gte=200", base);
  filaTmdb(pg, "Séries mais bem avaliadas", "series", "/discover/tv", extra);
  for (int i = 0; i < pg->n; i++)
    snprintf(pg->fil[i].fonte, sizeof pg->fil[i].fonte, "TMDB · %s · %s", s->titulo, regiao);
}

static void montarGenero(int g) {
  VPag *pg = &pag[1];
  limparPagina(pg);
  snprintf(pg->titulo, sizeof pg->titulo, "%s", GENEROS[g].nome);
  snprintf(pg->sobrancelha, sizeof pg->sobrancelha, "%s", "GÊNERO");
  char extra[300], d[16];
  hoje(d, sizeof d);
  int f = GENEROS[g].filme, s = GENEROS[g].serie;
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=popularity.desc", f);
  filaTmdb(pg, "Filmes populares", "movie", "/discover/movie", extra);
  if (s) {
    snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=popularity.desc", s);
    filaTmdb(pg, "Séries populares", "series", "/discover/tv", extra);
  }
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=primary_release_date.desc"
           "&vote_count.gte=50&primary_release_date.lte=%s", f, d);
  filaTmdb(pg, "Filmes recentes", "movie", "/discover/movie", extra);
  snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=vote_average.desc&vote_count.gte=1000", f);
  filaTmdb(pg, "Filmes mais bem avaliados", "movie", "/discover/movie", extra);
  if (s) {
    snprintf(extra, sizeof extra, "&with_genres=%d&sort_by=vote_average.desc&vote_count.gte=300", s);
    filaTmdb(pg, "Séries mais bem avaliadas", "series", "/discover/tv", extra);
  }
}

// ---- row helpers ---------------------------------------------------------------
// Rows that failed or came back empty disappear from the page.
static int filVisivel(const VFil *f) {
  if (f->tipo == FIL_GENEROS) return 1;
  if (f->estado == E_ERRO) return 0;
  if (f->estado == E_PRONTO && f->n == 0 && f->tipo != FIL_SERVICOS) return 0;
  return 1;
}
static int nServicos(const VFil *f) { return f->n + 1; }   // + region tile
static int filN(const VFil *f) {
  return f->tipo == FIL_GENEROS ? N_GENEROS
       : f->tipo == FIL_SERVICOS ? nServicos(f) : f->n;
}
static float cardW(const VFil *f) {
  return f->tipo == FIL_GENEROS ? VT_TILE_W : f->tipo == FIL_SERVICOS ? VT_SERV_W : VT_POSTER_W;
}
static float cardH(const VFil *f) {
  return f->tipo == FIL_GENEROS ? VT_TILE_H : f->tipo == FIL_SERVICOS ? VT_SERV_W : VT_POSTER_H;
}
static float filAltura(const VFil *f) { return VT_TITULO_H + cardH(f) + VT_ENTRE; }

static void garantirLinhaVisivel(VPag *pg, int dir) {
  if (!pg->n) return;
  if (pg->linha >= pg->n) pg->linha = pg->n - 1;
  if (pg->linha < 0) pg->linha = 0;
  int l = pg->linha;
  while (l >= 0 && l < pg->n && !filVisivel(&pg->fil[l])) l += dir ? dir : 1;
  if (l < 0 || l >= pg->n) {
    l = pg->linha;
    while (l >= 0 && l < pg->n && !filVisivel(&pg->fil[l])) l -= dir ? dir : 1;
  }
  if (l >= 0 && l < pg->n) pg->linha = l;
}

// ---- public -------------------------------------------------------------------
void vitrine_iniciar(void) {
  sair = 0; pedido = -1;
  listaRegiao = 0;
  pthread_mutex_lock(&trava);
  if (!iniciado) {
    lerRegiao();
    geracao++;
    nivel = 0;
    montarPrincipal();
    iniciado = 1;
  } else if (pag[0].n == 0 || (!temChave() && pag[0].n < 2)) {
    // Addon catalogs may have arrived since the last visit.
    geracao++;
    nivel = 0;
    montarPrincipal();
  }
  // Coming back to the tab lands on the main page, where you left it.
  if (nivel == 1) { nivel = 0; geracao++; limparPagina(&pag[1]); }
  for (int i = 0; i < pag[0].n; i++)
    if (pag[0].fil[i].estado == E_CARREGANDO) pag[0].fil[i].estado = E_VAZIO;
  nivelAlfa = 0.0f;
  pthread_mutex_unlock(&trava);
  acordar();
}

int vitrine_quer_sair(void) { int v = sair; sair = 0; return v; }
int vitrine_pediu_abrir(int *indice) {
  if (pedido < 0) return 0;
  if (indice) *indice = pedido;
  pedido = -1;
  return 1;
}

static void abrirItem(const VItem *v) {
  CatItem c;
  memset(&c, 0, sizeof c);
  // The IMDb id when known: the title opens like a Home card (addons, Cinemeta
  // and the watched/rating lookups all key on it) instead of via tmdb:<n>.
  snprintf(c.imdb, sizeof c.imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c.tmdb = v->tmdb;
  snprintf(c.tipo, sizeof c.tipo, "%s", v->tipo);
  snprintf(c.titulo, sizeof c.titulo, "%s", v->titulo);
  snprintf(c.poster, sizeof c.poster, "%s", v->poster);
  snprintf(c.backdrop, sizeof c.backdrop, "%s", v->fundo[0] ? v->fundo : v->poster);
  if (v->fundo[0] && v->tmdb) snprintf(c.backdropTmdb, sizeof c.backdropTmdb, "%s", v->fundo);
  snprintf(c.meta, sizeof c.meta, "%s", v->ano);
  snprintf(c.sinopse, sizeof c.sinopse, "%s", v->sinopse);
  snprintf(c.genero, sizeof c.genero, "%s",
           i18n(!strcmp(v->tipo, "series") ? "Série" : "Filme"));
  c.nota = v->nota;
  int idx = cat_indice_por_imdb(c.imdb);
  if (idx < 0) idx = cat_acrescentar(&c);
  if (idx >= 0) pedido = idx;
}

static void trocarRegiao(int i) {
  if (i < 0 || i >= N_REGIOES) return;
  snprintf(regiao, sizeof regiao, "%s", REGIOES[i].cod);
  dados_gravar("vitrine-regiao.txt", regiao);
  pthread_mutex_lock(&trava);
  int linha = pag[0].linha, col[VT_FIL_MAX];
  for (int k = 0; k < VT_FIL_MAX; k++) col[k] = k < pag[0].n ? pag[0].fil[k].col : 0;
  geracao++;
  montarPrincipal();
  pag[0].linha = linha;
  for (int k = 0; k < pag[0].n; k++) pag[0].fil[k].col = col[k];
  pthread_mutex_unlock(&trava);
  acordar();
}

static void entrar(void) {
  VPag *pg = &pag[nivel];
  if (!pg->n) return;
  VFil *f = &pg->fil[pg->linha];
  int c = f->col;
  if (f->tipo == FIL_POSTER) {
    if (c < f->n) abrirItem(&f->it[c]);
    return;
  }
  if (nivel != 0) return;
  if (f->tipo == FIL_SERVICOS && c == f->n) {
    listaRegiao = 1;
    cursorRegiao = 0;
    for (int i = 0; i < N_REGIOES; i++) if (!strcmp(REGIOES[i].cod, regiao)) cursorRegiao = i;
    return;
  }
  pthread_mutex_lock(&trava);
  geracao++;
  if (f->tipo == FIL_SERVICOS && c < f->n) montarServico(&f->it[c]);
  else if (f->tipo == FIL_GENEROS) montarGenero(c);
  else { pthread_mutex_unlock(&trava); return; }
  nivel = 1;
  nivelAlfa = 0.0f;
  pthread_mutex_unlock(&trava);
  acordar();
}

static void voltar(void) {
  pthread_mutex_lock(&trava);
  geracao++;
  limparPagina(&pag[1]);
  nivel = 0;
  nivelAlfa = 0.0f;
  // Rows of the main page that were mid-download when we left get asked again.
  for (int i = 0; i < pag[0].n; i++)
    if (pag[0].fil[i].estado == E_CARREGANDO) pag[0].fil[i].estado = E_VAZIO;
  pthread_mutex_unlock(&trava);
  acordar();
}

static int focoEmServico(void) {
  if (nivel || listaRegiao || !pag[0].n) return 0;
  const VFil *f = &pag[0].fil[pag[0].linha];
  return f->tipo == FIL_SERVICOS && f->col < f->n;
}

static void alternarMeu(void) {
  const VFil *f = &pag[0].fil[pag[0].linha];
  long id = f->it[f->col].tmdb;
  int i;
  for (i = 0; i < nMeus && meus[i] != id; i++) {}
  if (i < nMeus) { memmove(&meus[i], &meus[i + 1], sizeof meus[0] * (size_t)(nMeus - i - 1)); nMeus--; }
  else if (nMeus < VT_MEUS_MAX) meus[nMeus++] = id;
  gravarMeus();
  pthread_mutex_lock(&trava);
  apontarNovos();
  pthread_mutex_unlock(&trava);
  acordar();
}

void vitrine_evento(const SDL_Event *e) {
  // OK on a service tile acts on RELEASE: a short press opens the service,
  // holding it (NV_HOLD_MS, checked in vitrine_atualizar) marks it as mine.
  if (e->type == SDL_KEYUP &&
      (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (okDesde) {
      int consumido = okConsumido;
      okDesde = 0; okConsumido = 0;
      if (!consumido && focoEmServico()) entrar();
    }
    return;
  }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER) { okDesde = 0; okConsumido = 0; }
  int back = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
             e->key.keysym.scancode == NV_SCANCODE_BACK;
  if (listaRegiao) {
    if (back) listaRegiao = 0;
    else if (k == SDLK_UP && cursorRegiao > 0) cursorRegiao--;
    else if (k == SDLK_DOWN && cursorRegiao + 1 < N_REGIOES) cursorRegiao++;
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      listaRegiao = 0;
      if (strcmp(REGIOES[cursorRegiao].cod, regiao)) trocarRegiao(cursorRegiao);
    }
    return;
  }
  VPag *pg = &pag[nivel];
  if (back) { if (nivel) voltar(); else sair = 1; return; }
  if (!pg->n) { if (k == SDLK_UP) sair = 1; return; }
  VFil *f = &pg->fil[pg->linha];
  if (k == SDLK_LEFT && f->col > 0) f->col--;
  else if (k == SDLK_RIGHT && f->col + 1 < filN(f)) f->col++;
  else if (k == SDLK_DOWN || k == SDLK_UP) {
    int d = k == SDLK_DOWN ? 1 : -1, l = pg->linha + d;
    while (l >= 0 && l < pg->n && !filVisivel(&pg->fil[l])) l += d;
    if (l >= 0 && l < pg->n) {
      pthread_mutex_lock(&trava);
      pg->linha = l;
      pthread_mutex_unlock(&trava);
      acordar();
    } else if (d < 0) sair = 1;   // UP on the first row: the top bar
  } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (focoEmServico()) {
      if (!okDesde) { okDesde = SDL_GetTicks(); if (!okDesde) okDesde = 1; okConsumido = 0; }
    } else if (!e->key.repeat) entrar();
  }
}

static void comoItem(const VItem *v, CatItem *c);
void vitrine_atualizar(float dt, Uint32 agora) {
  VPag *pg = &pag[nivel];
  if (okDesde && !okConsumido && agora - okDesde >= NV_HOLD_MS) {
    okConsumido = 1;
    if (focoEmServico()) alternarMeu();
  }
  // Adopt finished downloads.
  pthread_mutex_lock(&trava);
  for (int i = 0; i < pg->n; i++) {
    VFil *f = &pg->fil[i];
    if (!f->pendPronto) continue;
    free(f->it);
    f->it = f->pend; f->n = f->pendN;
    f->pend = NULL; f->pendN = 0; f->pendPronto = 0;
    if (f->pendTitulo[0]) snprintf(f->titulo, sizeof f->titulo, "%s", f->pendTitulo);
    f->dispPronto = f->dispConf = 0;
    if (f->tipo == FIL_POSTER && f->it && !f->top) {
      // Discovery is for what you haven't seen (Netflix, Reelgood, JustWatch
      // all drop or bury watched titles): fully watched ones leave the row.
      static CatItem ci;
      int m = 0;
      for (int c = 0; c < f->n; c++) {
        comoItem(&f->it[c], &ci);
        if (cat_item_visto(&ci)) continue;
        if (m != c) f->it[m] = f->it[c];
        m++;
      }
      f->n = m > VT_ITENS / 2 ? VT_ITENS / 2 : m;   // 20 cards a row, as before
      if (!f->n) { free(f->it); f->it = NULL; }
    } else if (f->top && f->n > VT_TOP) f->n = VT_TOP;
    f->estado = f->it || f->tipo == FIL_SERVICOS ? E_PRONTO : E_ERRO;
    if (f->col >= filN(f)) f->col = filN(f) ? filN(f) - 1 : 0;
  }
  pthread_mutex_unlock(&trava);
  // The focused row may just have vanished (no results).
  if (pg->n && !filVisivel(&pg->fil[pg->linha])) garantirLinhaVisivel(pg, 1);

  // Availability preload, as on the Home: every card of the focused row and
  // of the two rows below / one above, nearest to the focus first.
  if (pg->n && pg->linha < pg->n &&
      disp_quer_candidatos(agora, 800000 + nivel * 50000 + pg->linha * 500 + pg->fil[pg->linha].col)) {
    static CatItem ci;
    for (int i = pg->linha - 1; i <= pg->linha + 2; i++) {
      if (i < 0 || i >= pg->n) continue;
      VFil *f = &pg->fil[i];
      if (f->tipo != FIL_POSTER || f->estado != E_PRONTO || !f->it) continue;
      int dr = i > pg->linha ? i - pg->linha : (pg->linha - i) * 2;
      for (int c = 0; c < f->n; c++) {
        int dc = i == pg->linha ? (c > f->col ? c - f->col : f->col - c) : c;
        comoItem(&f->it[c], &ci);
        disp_candidato(&ci, dr * 100 + dc);
      }
    }
    disp_passo();
  }
  nivelAlfa = anim_mola(nivelAlfa, 1.0f, dt, 14.0f);
  listaAlfa = anim_mola(listaAlfa, listaRegiao ? 1.0f : 0.0f, dt, 24.0f);
  // Vertical: the focused row sits at VT_LINHAS_Y.
  float y = 0, alvoY = 0;
  for (int i = 0; i < pg->n; i++) {
    if (!filVisivel(&pg->fil[i])) continue;
    if (i == pg->linha) alvoY = y;
    y += filAltura(&pg->fil[i]);
  }
  pg->scrollY = anim_mola2(&pg->velY, pg->scrollY, alvoY, dt, NV_MOLA2_SCROLL);
  for (int i = 0; i < pg->n; i++) {
    VFil *f = &pg->fil[i];
    int n = filN(f);
    // Horizontal: Netflix-anchored, the focused card stays in the first slot
    // (same as Home rows) until the row runs out.
    float passo = cardW(f) + VT_GAP;
    float maxX = n * passo - VT_GAP - (NV_TELA_W - 2 * VT_X);
    if (maxX < 0) maxX = 0;
    float alvo = f->col * passo;
    if (alvo > maxX) alvo = maxX;
    f->scrollX = anim_mola2(&f->velX, f->scrollX, alvo, dt, NV_MOLA2_SCROLL);
    int pronta = f->estado == E_PRONTO;
    f->alfa = anim_mola(f->alfa, pronta ? 1.0f : 0.0f, dt, 10.0f);
    int nf = n < (int)(sizeof f->foco / sizeof f->foco[0]) ? n : (int)(sizeof f->foco / sizeof f->foco[0]);
    for (int c = 0; c < nf; c++) {
      int foc = i == pg->linha && c == f->col && !listaRegiao;
      f->foco[c] = anim_mola(f->foco[c], foc ? 1.0f : 0.0f, dt,
                             foc ? NV_MOLA_FOCO : 18.0f);
    }
  }
}

// ---- drawing ------------------------------------------------------------------
static void texto(TxtEstilo e, const char *s, float x, float y, float maxW,
                  int cor, float a) {
  if (!s || !s[0] || a <= .01f) return;
  TxtLinha t = txt_linha_corta(e, s, cor, cor, cor, 255, maxW);
  txt_desenhar_alpha(t, x, y, a);
}

// Big art behind the info block: the focused title's backdrop, crossfaded.
static char fundoAtual[300], fundoAnterior[300];
static float fundoMix = 1.0f;
static void desenharFundo(const char *url, float dt) {
  if (strcmp(url ? url : "", fundoAtual)) {
    snprintf(fundoAnterior, sizeof fundoAnterior, "%s", fundoAtual);
    snprintf(fundoAtual, sizeof fundoAtual, "%s", url ? url : "");
    fundoMix = 0.0f;
  }
  GLuint ta = fundoAtual[0] ? tex_obter_larg(fundoAtual, 1280) : 0;
  // No art to show (a service or genre tile): the old one fades out.
  if (ta || !fundoAtual[0]) fundoMix = anim_mola(fundoMix, 1.0f, dt, 7.0f);
  GfxRect r = {NV_TELA_W - 1280.0f, 0, 1280.0f, 720.0f};
  GLuint tb = fundoAnterior[0] ? tex_obter_larg(fundoAnterior, 1280) : 0;
  if (tb && fundoMix < .99f) gfx_rect(r, tb, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, 1.0f - fundoMix);
  if (ta) gfx_rect(r, ta, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, fundoMix);
  // Left and bottom fades into the page colour so text always sits on dark.
  gfx_rect((GfxRect){0, 0, NV_TELA_W, 760}, 0, GFX_VEU, 0, 0, 0, 0, .028f, .028f, .03f, .55f);
  gfx_rect((GfxRect){0, 380, NV_TELA_W, 360}, 0, GFX_VEU_BAIXO, 0, 0, 0, 0,
           .028f, .028f, .03f, 1);
  gfx_cor((GfxRect){0, 738, NV_TELA_W, NV_TELA_H - 738}, 0, .028f, .028f, .03f, 1);
}

static const char *rotuloTipo(const char *t) {
  return !strcmp(t, "series") ? "Série" : "Filme";
}

static void desenharInfo(const VPag *pg, float a) {
  float x = VT_X, y = 150;
  char sob[160];
  if (nivel) snprintf(sob, sizeof sob, "%s  ·  %s", i18n(pg->sobrancelha), i18n(pg->titulo));
  else snprintf(sob, sizeof sob, "%s", i18n(pg->sobrancelha));
  float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
  {
    TxtLinha t = txt_linha(TXT_CAPTION2, sob, 255, 255, 255, 255);
    gfx_cor((GfxRect){x, y + (t.h - 22) * .5f, 5, 22}, 0, ar, ag, ab, a);
    txt_desenhar_alpha(t, x + 16, y, a * .8f);
  }
  y += 44;
  if (!pg->n) return;
  const VFil *f = &pg->fil[pg->linha];
  char meta[200] = "", sinopse[520] = "", fonte[200] = "";
  const char *titulo = "";
  int notaImdb = 0;
  if (f->tipo == FIL_POSTER && f->col < f->n && f->it) {
    const VItem *v = &f->it[f->col];
    static CatItem ci;
    titulo = v->titulo;
    snprintf(meta, sizeof meta, "%s", i18n(rotuloTipo(v->tipo)));
    if (v->ano[0]) snprintf(meta + strlen(meta), sizeof meta - strlen(meta), "  ·  %s", v->ano);
    // The IMDb badge, from the same dataset as the Home hero (imdbep), once
    // the card's IMDb id is known. TMDB's own score only when IMDb has none.
    comoItem(v, &ci);
    if (f->modo == MODO_ADDON) ci.nota = v->nota;   // an addon's imdbRating
    if (badge_imdb_visivel() && !strncmp(ci.imdb, "tt", 2)) notaImdb = imdbep_nota_item(&ci);
    if (notaImdb <= 0 && v->nota > 0 && f->modo != MODO_ADDON)
      snprintf(meta + strlen(meta), sizeof meta - strlen(meta), "  ·  TMDB %.1f", v->nota / 10.0);
    snprintf(sinopse, sizeof sinopse, "%s", v->sinopse);
  } else if (f->tipo == FIL_SERVICOS) {
    if (f->col < f->n && f->it) {
      titulo = f->it[f->col].titulo;
      snprintf(meta, sizeof meta, i18n("Serviço de streaming  ·  %s"), i18n(nomeRegiao(regiao)));
      snprintf(sinopse, sizeof sinopse, i18n("Filmes e séries populares, recentes e mais bem avaliados incluídos na assinatura %s em %s."),
               titulo, i18n(nomeRegiao(regiao)));
    } else {
      titulo = i18n("Região");
      snprintf(meta, sizeof meta, "%s (%s)", i18n(nomeRegiao(regiao)), regiao);
      snprintf(sinopse, sizeof sinopse, "%s",
               i18n("Os serviços e o que eles têm mudam de país para país. OK para escolher outra região."));
    }
  } else if (f->tipo == FIL_GENEROS) {
    titulo = i18n(GENEROS[f->col].nome);
    snprintf(meta, sizeof meta, "%s", i18n(GENEROS[f->col].serie ? "Filmes e séries" : "Filmes"));
    snprintf(sinopse, sizeof sinopse, "%s", i18n("Populares, recentes e mais bem avaliados neste gênero."));
  } else if (f->estado != E_PRONTO) {
    titulo = i18n(f->titulo);
  }
  snprintf(fonte, sizeof fonte, i18n("Fonte: %s"), f->fonte);
  texto(TXT_TITULO2, titulo, x, y, 1000, 250, a);
  y += 74;
  if (meta[0] && a > .01f) {
    TxtLinha ml = txt_linha_corta(TXT_HERO_META, meta, 200, 200, 200, 255, 1000);
    txt_desenhar_alpha(ml, x, y, a);
    if (notaImdb > 0) badge_imdb(x + ml.w + 18, y + (ml.h - BADGE_H) * .5f, notaImdb, 0, a);
  }
  y += 40;
  if (sinopse[0])
    txt_bloco(TXT_DET_SIN, sinopse, 214, 216, 220, x, y, 820, 36, a * .92f, 3);
  // Source chip, bottom of the block.
  TxtLinha fl = txt_linha(TXT_CAPTION2, fonte, 255, 255, 255, 255);
  GfxRect chip = {x, 432, fl.w + 28, fl.h + 12};
  gfx_cor(chip, .5f, 1, 1, 1, .10f * a);
  txt_desenhar_alpha(fl, x + 14, 438, a * .78f);
}

// The card as a catalogue item, for the shared labels (watched check,
// availability badge, new episode): the same ids Home's TMDB rows use.
static void comoItem(const VItem *v, CatItem *c) {
  memset(c, 0, sizeof *c);
  snprintf(c->imdb, sizeof c->imdb, "%s", v->imdb[0] ? v->imdb : v->id);
  c->tmdb = v->tmdb;
  snprintf(c->tipo, sizeof c->tipo, "%s", v->tipo);
  snprintf(c->titulo, sizeof c->titulo, "%s", v->titulo);
  snprintf(c->meta, sizeof c->meta, "%s", v->ano);
}

// Availability badges show for a whole row at once, once every card of it has
// an answer, with one 320 ms fade (Home's linhaDispAlfa: no label pop-in).
static float filDispAlfa(VFil *f, Uint32 agora) {
  if (f->tipo != FIL_POSTER || f->estado != E_PRONTO || !f->it) return 0.0f;
  if (!f->dispPronto && (!f->dispConf || agora - f->dispConf >= 300u)) {
    static CatItem ci;
    int todos = f->n > 0;
    f->dispConf = agora | 1u;
    for (int c = 0; c < f->n && todos; c++) {
      comoItem(&f->it[c], &ci);
      todos = disp_respondido(&ci);
    }
    if (todos) f->dispPronto = agora | 1u;
  }
  if (!f->dispPronto) return 0.0f;
  float t = (float)(agora - f->dispPronto) / 320.0f;
  return t >= 1.0f ? 1.0f : t < 0.0f ? 0.0f : t * t * (3.0f - 2.0f * t);
}

static void desenharCartaz(const VFil *f, int c, GfxRect r, float alfa, float foco, float dispA) {
  const VItem *v = &f->it[c];
  static CatItem ci;   // big: not on the stack every card
  GLuint t = v->poster[0] ? tex_obter_larg(v->poster, r.w * 1.1f) : 0;
  if (t) {
    gfx_tex_aspect_atual = tex_aspecto(v->poster);
    gfx_rect(r, t, GFX_CARD, foco, 0, 0, .06f, 0, 0, 0, alfa);
    gfx_tex_aspect_atual = 0;
  } else if (v->poster[0] && !tex_falhou(v->poster)) {
    // Still on its way: the shimmering skeleton, not a "missing" tile.
    gfx_esqueleto(r, .06f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, alfa);
  } else if (ajustes_estilo16()) {
    arte_ausente_desenhar(r, .06f, v->titulo, 1, alfa);
  } else {
    gfx_cor(r, .06f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, alfa);
    txt_bloco(TXT_CAPTION, v->titulo, 230, 230, 232, r.x + 14, r.y + r.h - 70, r.w - 28, 28, alfa, 2);
  }
  // Same labels as the Home cards: watched check, availability (row fade),
  // new episode.
  comoItem(v, &ci);
  cartao_visto_desenhar(&ci, r.x, r.y, r.w, alfa);
  disp_desenhar(&ci, r.x, r.y, r.w, foco, alfa * dispA);
  novoep_desenhar(&ci, r.x, r.y, r.w, r.h, alfa);
  if (f->top) {   // Top 10: the Home's outlined rank numeral
    char rank[8];
    snprintf(rank, sizeof rank, "%d", c + 1);
    TxtLinha num = txt_linha(TXT_RANK, rank, 240, 241, 245, 255);
    TxtLinha ink = txt_linha(TXT_RANK, rank, 16, 17, 20, 255);
    float nx = r.x - 12, ny = r.y + r.h - num.h - 8;
    for (int dx = -2; dx <= 2; dx += 2)
      for (int dy = -2; dy <= 2; dy += 2) txt_desenhar_alpha(num, nx + dx, ny + dy, alfa);
    txt_desenhar_alpha(ink, nx, ny, alfa);
  }
}

static void desenharServico(const VFil *f, int c, GfxRect r, float alfa) {
  if (c >= f->n) {   // region tile
    gfx_cor(r, .12f, .16f, .16f, .18f, alfa);
    gfx_anel(r, .12f, 1.0f, 1, 1, 1, .14f * alfa);
    TxtLinha a = txt_linha(TXT_HEADLINE, regiao, 255, 255, 255, 255);
    txt_desenhar_alpha(a, r.x + (r.w - a.w) * .5f, r.y + r.h * .5f - a.h + 4, alfa);
    TxtLinha b = txt_linha(TXT_CAPTION2, "Região", 190, 192, 196, 255);
    txt_desenhar_alpha(b, r.x + (r.w - b.w) * .5f, r.y + r.h * .5f + 10, alfa);
    return;
  }
  const VItem *v = &f->it[c];
  GLuint t = v->poster[0] ? tex_obter_larg(v->poster, r.w) : 0;
  if (t) {
    gfx_tex_aspect_atual = 1.0f;
    gfx_rect(r, t, GFX_CARD, 0, 0, 0, .12f, 0, 0, 0, alfa);
    gfx_tex_aspect_atual = 0;
  } else {
    int k = servicoConhecido((int)v->tmdb);
    float cr = k >= 0 ? SERVICOS_CONHECIDOS[k].r : .2f;
    float cg = k >= 0 ? SERVICOS_CONHECIDOS[k].g : .2f;
    float cb = k >= 0 ? SERVICOS_CONHECIDOS[k].b : .2f;
    gfx_cor(r, .12f, cr, cg, cb, alfa);
    txt_bloco(TXT_BODY, v->titulo, 255, 255, 255, r.x + 16, r.y + r.h * .5f - 16,
              r.w - 32, 30, alfa, 2);
  }
  if (ehMeu(v->tmdb)) {   // one of my services: accent disc with a check
    float ar, ag, ab, d = 34.0f;
    ajustes_acento(&ar, &ag, &ab);
    GfxRect b = {r.x + r.w - d - 10, r.y + 10, d, d};
    gfx_cor(b, .5f, ar, ag, ab, alfa);
    gfx_icone((GfxRect){b.x + 5, b.y + 5, d - 10, d - 10}, "check", 1, 1, 1, alfa);
  }
}

static void desenharGenero(int g, GfxRect r, float alfa) {
  gfx_cor(r, .08f, GENEROS[g].r * .85f, GENEROS[g].g * .85f, GENEROS[g].b * .85f, alfa);
  // Soft dark ramp at the bottom so the label reads on any colour.
  gfx_rect(r, 0, GFX_VEU_BAIXO, 0, 0, 0, .08f, 0, 0, 0, .55f * alfa);
  TxtLinha t = txt_linha(TXT_HEADLINE, GENEROS[g].nome, 255, 255, 255, 255);
  txt_desenhar_alpha(t, r.x + 22, r.y + r.h - t.h - 18, alfa);
}

void vitrine_desenhar(Uint32 agora) {
  static Uint32 antes;
  float dt = antes ? (agora - antes) / 1000.0f : 0.016f;
  if (dt > .1f) dt = .1f;
  antes = agora;
  VPag *pg = &pag[nivel];
  gfx_cor((GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, 0, .028f, .028f, .03f, 1);

  // Backdrop of what's focused (titles only).
  const char *fundo = "";
  if (pg->n) {
    const VFil *f = &pg->fil[pg->linha];
    if (f->tipo == FIL_POSTER && f->col < f->n && f->it)
      fundo = f->it[f->col].fundo[0] ? f->it[f->col].fundo : "";
  }
  desenharFundo(fundo, dt);

  float a = nivelAlfa;
  desenharInfo(pg, a);

  if (!pg->n) {
    if (temChave() && ajustes_estilo16()) {
      esq_fileira(VT_X, VT_LINHAS_Y, 190.0f, 285.0f, 24.0f, 10, 12.0f, a * 0.9f);
      esq_fileira(VT_X, VT_LINHAS_Y + 400.0f, 190.0f, 285.0f, 24.0f, 10, 12.0f, a * 0.6f);
    } else
    texto(TXT_CALLOUT, temChave() ? "Carregando…" : "Aguardando os catálogos dos addons…",
          VT_X, VT_LINHAS_Y + 40, 1200, 190, a);
  }

  // Rows. Rows above the focused one slide up and fade out under the info.
  float y = VT_LINHAS_Y - pg->scrollY;
  gfx_recorte(0, VT_LINHAS_Y - 60, NV_TELA_W, NV_TELA_H - VT_LINHAS_Y + 60);
  int focoDepois = -1;
  GfxRect focoR = {0}; float focoF = 0;
  for (int i = 0; i < pg->n; i++) {
    VFil *f = &pg->fil[i];
    if (!filVisivel(f)) continue;
    float h = filAltura(f);
    if (y > NV_TELA_H) break;
    if (y + h < VT_LINHAS_Y - 80) { y += h; continue; }
    float rowA = a;
    if (y < VT_LINHAS_Y - 2) {
      float t = (VT_LINHAS_Y - y) / 120.0f;
      rowA *= t > 1 ? 0 : 1 - t;
    }
    if (rowA <= .01f) { y += h; continue; }
    int focada = i == pg->linha;
    // Row title + source tag.
    TxtLinha tt = txt_linha(TXT_ROW_TITULO, f->titulo, 255, 255, 255, 255);
    txt_desenhar_alpha(tt, VT_X, y, rowA * (focada ? 1.0f : .78f));
    TxtLinha ft = txt_linha(TXT_CAPTION2, f->fonte, 255, 255, 255, 255);
    txt_desenhar_alpha(ft, VT_X + tt.w + 18, y + tt.h - ft.h - 3, rowA * .45f);
    if (focada && f->tipo == FIL_SERVICOS && f->col < f->n && temChave()) {
      const char *dica = ehMeu(f->it[f->col].tmdb) ? "Segure OK para tirar dos seus serviços"
                                                   : "Segure OK para marcar como seu serviço";
      TxtLinha dt2 = txt_linha(TXT_CAPTION2, dica, 255, 255, 255, 255);
      txt_desenhar_alpha(dt2, VT_X + tt.w + 18 + ft.w + 28, y + tt.h - dt2.h - 3, rowA * .70f);
    }

    float cw = cardW(f), ch = cardH(f), cy = y + VT_TITULO_H;
    int n = filN(f);
    if (f->tipo == FIL_POSTER && f->estado != E_PRONTO) {
      // Skeleton while it loads; the row's posters then fade in together.
      for (int c = 0; c < 10; c++) {
        GfxRect r = {VT_X + c * (cw + VT_GAP), cy, cw, ch};
        gfx_cor(r, .06f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B,
                rowA * .55f);
      }
    } else if (f->tipo == FIL_SERVICOS && f->estado != E_PRONTO) {
      for (int c = 0; c < 8; c++) {
        GfxRect r = {VT_X + c * (cw + VT_GAP), cy, cw, ch};
        gfx_cor(r, .12f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B,
                rowA * .55f);
      }
    }
    if (f->estado == E_PRONTO || f->tipo == FIL_GENEROS) {
      float dispA = filDispAlfa(f, agora);
      float ca = rowA * (f->tipo == FIL_GENEROS ? 1.0f : f->alfa);
      int nf = (int)(sizeof f->foco / sizeof f->foco[0]);
      for (int c = 0; c < n; c++) {
        float x = VT_X + c * (cw + VT_GAP) - f->scrollX;
        if (x > NV_TELA_W || x + cw < -40) continue;
        float fo = c < nf ? f->foco[c] : 0;
        float esc = 1.0f + .06f * fo;
        GfxRect r = {x - cw * (esc - 1) * .5f, cy - ch * (esc - 1) * .5f, cw * esc, ch * esc};
        if (focada && c == f->col) { focoDepois = i; focoR = r; focoF = fo; continue; }
        float dim = focada ? 1.0f : .86f;
        // Cards scrolled past the left margin fade out instead of hanging
        // half-cut at the screen edge.
        if (x < VT_X - 4) {
          float t = (x - (VT_X - cw)) / cw;
          dim *= t < 0 ? 0 : t * t;
          if (dim <= .01f) continue;
        }
        if (f->tipo == FIL_POSTER) desenharCartaz(f, c, r, ca * dim, 0, dispA);
        else if (f->tipo == FIL_SERVICOS) desenharServico(f, c, r, ca * dim);
        else desenharGenero(c, r, ca * dim);
      }
    }
    y += h;
  }
  // The focused card last, so its ring and scale sit over the neighbours.
  if (focoDepois >= 0) {
    VFil *f = &pg->fil[focoDepois];
    float ca = a * (f->tipo == FIL_GENEROS ? 1.0f : f->alfa);
    float raio = f->tipo == FIL_POSTER ? .06f : f->tipo == FIL_SERVICOS ? .12f : .08f;
    if (focoF > .01f)
      gfx_rect((GfxRect){focoR.x - 18, focoR.y - 10, focoR.w + 36, focoR.h + 40}, 0,
               GFX_SOMBRA, .6f * focoF, 0, 0, .2f, 0, 0, 0, .7f * focoF * ca);
    if (f->tipo == FIL_POSTER) desenharCartaz(f, f->col, focoR, ca, focoF, filDispAlfa(f, agora));
    else if (f->tipo == FIL_SERVICOS) desenharServico(f, f->col, focoR, ca);
    else desenharGenero(f->col, focoR, ca);
    if (focoF > .01f)
      gfx_anel((GfxRect){focoR.x - 6, focoR.y - 6, focoR.w + 12, focoR.h + 12},
               raio, 4.0f, 1, 1, 1, focoF * ca);
  }
  gfx_sem_recorte();

  // Region picker.
  if (listaAlfa > .01f) {
    float la = listaAlfa;
    gfx_cor((GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, 0, 0, 0, 0, .55f * la);
    float w = 520, lh = 58, vis = 11;
    float h = vis * lh + 100, x = (NV_TELA_W - w) * .5f, y0 = (NV_TELA_H - h) * .5f;
    gfx_cor((GfxRect){x, y0, w, h}, .06f, .10f, .10f, .11f, .98f * la);
    gfx_anel((GfxRect){x, y0, w, h}, .06f, 1.0f, 1, 1, 1, .10f * la);
    texto(TXT_HEADLINE, "Região de streaming", x + 30, y0 + 24, w - 60, 245, la);
    int ini = cursorRegiao - 5; if (ini < 0) ini = 0;
    if (ini + (int)vis > N_REGIOES) ini = N_REGIOES - (int)vis;
    if (ini < 0) ini = 0;
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    for (int j = 0; j < (int)vis && ini + j < N_REGIOES; j++) {
      int i = ini + j;
      float ry = y0 + 84 + j * lh;
      int sel = i == cursorRegiao;
      if (sel) gfx_cor((GfxRect){x + 12, ry, w - 24, lh - 6}, .3f, 1, 1, 1, .95f * la);
      int cor = sel ? 20 : 232;
      char linha[96];
      snprintf(linha, sizeof linha, "%s", i18n(REGIOES[i].nome));
      TxtLinha t = txt_linha_corta(TXT_BODY, linha, cor, cor, cor, 255, w - 140);
      txt_desenhar_alpha(t, x + 34, ry + (lh - 6 - t.h) * .5f, la);
      TxtLinha c = txt_linha(TXT_CAPTION2, REGIOES[i].cod, sel ? 60 : 160, sel ? 60 : 160, sel ? 60 : 160, 255);
      txt_desenhar_alpha(c, x + w - 34 - c.w, ry + (lh - 6 - c.h) * .5f, la);
      if (!strcmp(REGIOES[i].cod, regiao))
        gfx_cor((GfxRect){x + 20, ry + 16, 4, lh - 38}, .5f, ar, ag, ab, la);
    }
  }
}
