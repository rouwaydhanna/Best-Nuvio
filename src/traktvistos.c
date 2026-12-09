#include "traktvistos.h"
#include "trakt.h"
#include "vistoep.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

// How often /sync/last_activities is asked (a few hundred bytes). The big
// lists are only downloaded when it says they changed.
#define TV_INTERVALO 300

// ------------------------------------------------------------------ parsers

// Counts of the last shows read (all shows, unique episodes), for Settings.
static int ultSeries, ultEpisodios;

static int cmpTitulo(const void *a, const void *b) {
  return strcmp(((const TvTitulo *)a)->id, ((const TvTitulo *)b)->id);
}
static int cmpEp(const void *a, const void *b) {
  const TvEpisodio *x = a, *y = b;
  int c = strcmp(x->id, y->id);
  if (c) return c;
  if (x->temp != y->temp) return x->temp - y->temp;
  return x->ep - y->ep;
}
// Sorted and without repeats, so the diff below is a binary search.
static int ordenarTitulos(TvTitulo *v, int n) {
  int k = 0;
  if (n <= 0) return 0;
  qsort(v, (size_t)n, sizeof *v, cmpTitulo);
  for (int i = 1; i < n; i++) if (strcmp(v[i].id, v[k].id)) v[++k] = v[i];
  return k + 1;
}
static int ordenarEps(TvEpisodio *v, int n) {
  int k = 0;
  if (n <= 0) return 0;
  qsort(v, (size_t)n, sizeof *v, cmpEp);
  for (int i = 1; i < n; i++) if (cmpEp(&v[i], &v[k])) v[++k] = v[i];
  return k + 1;
}

// Ids of the object named `nome` ("movie"/"show") inside [p, f): the IMDb id
// into dst (empty when Trakt has none) and the TMDB one into *tmdb. 1 when
// there is at least one of them.
static int idsDe(const char *p, const char *f, const char *nome, char *dst, size_t tam,
                 long *tmdb, const char **objIni, const char **objFim) {
  char chave[16];
  snprintf(chave, sizeof chave, "\"%s\"", nome);
  const char *o = strstr(p, chave);
  dst[0] = 0; *tmdb = 0;
  if (!o || o >= f) return 0;
  o = strchr(o, '{');
  if (!o || o >= f) return 0;
  const char *of = js_fim(o);
  if (!of) return 0;
  const char *ids = strstr(o, "\"ids\"");
  if (!ids || ids >= of) return 0;
  const char *io = strchr(ids, '{');
  if (!io || io >= of) return 0;
  const char *iff = js_fim(io);
  js_texto(io, iff, "imdb", dst, tam);
  if (strncmp(dst, "tt", 2)) dst[0] = 0;
  *tmdb = (long)js_num(io, iff, "tmdb", 0);
  if (*tmdb < 0) *tmdb = 0;
  if (objIni) *objIni = o;
  if (objFim) *objFim = of;
  return dst[0] || *tmdb > 0;
}
// The title's key: the IMDb id, else "tmdb:<n>".
static void chaveDe(char *dst, size_t tam, const char *imdb, long tmdb) {
  if (imdb[0]) snprintf(dst, tam, "%s", imdb);
  else snprintf(dst, tam, "tmdb:%ld", tmdb);
}

TvTitulo *traktvistos_ler_filmes(const char *json, int *n) {
  int cap = 0, k = 0;
  *n = 0;
  if (!json) return NULL;
  for (const char *p = js_raiz_array(json); p; p = js_prox(js_fim(p))) cap++;
  TvTitulo *v = calloc(cap ? (size_t)cap : 1, sizeof *v);
  if (!v) return NULL;
  for (const char *p = js_raiz_array(json); p && k < cap; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    if (!f) break;
    char imdb[24];
    long tmdb;
    if (!idsDe(p, f, "movie", imdb, sizeof imdb, &tmdb, NULL, NULL)) continue;
    chaveDe(v[k].id, sizeof v[k].id, imdb, tmdb);
    v[k++].tmdb = tmdb;
  }
  *n = ordenarTitulos(v, k);
  return v;
}

// "completed": false inside [ep, fe)?
static int completoFalso(const char *ep, const char *fe) {
  const char *c = strstr(ep, "\"completed\"");
  if (!c || c >= fe) return 0;
  c += 11;
  while (c < fe && (*c == ' ' || *c == ':' || *c == '\t')) c++;
  return c < fe && !strncmp(c, "false", 5);
}

TvTitulo *traktvistos_ler_series(const char *json, int *n, TvEpisodio **eps, int *nEps) {
  int cap = 0, k = 0, capE = 0, ke = 0, nShows = 0, epsUnicos = 0;
  *n = 0; *eps = NULL; *nEps = 0;
  if (!json) return NULL;
  for (const char *p = js_raiz_array(json); p; p = js_prox(js_fim(p))) cap++;
  // Episodes: a generous first guess, grown on demand.
  capE = cap * 64 + 64;
  TvTitulo *v = calloc(cap ? (size_t)cap : 1, sizeof *v);
  TvEpisodio *e = malloc((size_t)capE * sizeof *e);
  if (!v || !e) { free(v); free(e); return NULL; }
  for (const char *p = js_raiz_array(json); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *so = NULL, *sf = NULL;
    char imdb[24], id[16], idTmdb[16] = "", reset[40] = "";
    long tmdb;
    if (!f) break;
    if (!idsDe(p, f, "show", imdb, sizeof imdb, &tmdb, &so, &sf)) continue;
    chaveDe(id, sizeof id, imdb, tmdb);
    if (imdb[0] && tmdb > 0) snprintf(idTmdb, sizeof idTmdb, "tmdb:%ld", tmdb);
    nShows++;
    int aired = (int)js_num(so, sf, "aired_episodes", 0);
    // reset_at: the person started a rewatch on Trakt. Trakt's progress only
    // counts plays after it, so do we. It sits at the item's top level, before
    // "show"; a null value leaves `reset` empty.
    { const char *r = strstr(p, "\"reset_at\"");
      if (r && r < so) js_texto(p, so, "reset_at", reset, sizeof reset); }
    long long resetMs = reset[0] ? js_ms_iso(reset) : 0;
    int vistosAired = 0, vistosTodos = 0, airedTemps = 0;
    const char *temps = js_array(sf, f, "seasons");
    for (; temps && temps < f && *temps == '{'; temps = js_prox(js_fim(temps))) {
      const char *ft = js_fim(temps);
      if (!ft) break;
      int nt = (int)js_num(temps, ft, "number", -1);
      if (nt > 0) airedTemps += (int)js_num(temps, ft, "aired", 0);
      const char *ep = js_array(temps, ft, "episodes");
      for (; nt >= 0 && ep && ep < ft && *ep == '{'; ep = js_prox(js_fim(ep))) {
        const char *fe = js_fim(ep);
        if (!fe) break;
        int ne = (int)js_num(ep, fe, "number", -1);
        // extended=progress lists EVERY aired episode, each with "completed":
        // true/false. Only the watched ones count; an object without the key
        // (the old seasons format) lists watched episodes only.
        if (ne >= 1 && completoFalso(ep, fe)) { if (fe >= ft) break; continue; }
        if (ne >= 1) {
          if (resetMs) {
            char q[40] = "";
            js_texto(ep, fe, "last_watched_at", q, sizeof q);
            if (q[0] && js_ms_iso(q) <= resetMs) { if (fe >= ft) break; continue; }
          }
          if (ke + 2 > capE) {
            int nc = capE * 2;
            TvEpisodio *x = realloc(e, (size_t)nc * sizeof *x);
            if (!x) break;
            e = x; capE = nc;
          }
          snprintf(e[ke].id, sizeof e[ke].id, "%s", id);
          e[ke].temp = (short)nt; e[ke].ep = (short)ne;
          ke++;
          if (idTmdb[0]) {
            snprintf(e[ke].id, sizeof e[ke].id, "%s", idTmdb);
            e[ke].temp = (short)nt; e[ke].ep = (short)ne;
            ke++;
          }
          if (nt > 0) vistosAired++;
          vistosTodos++;
          epsUnicos++;
        }
        if (fe >= ft) break;
      }
      if (ft >= f) break;
    }
    // CAUGHT UP = every aired episode watched, whether the show has ended or
    // is still airing (Roro, 2026-12-09: Breaking Bad had no check on 1.5.99).
    // Trakt's aired_episodes leaves specials out, so season 0 is left out of
    // the count; the second test covers a show whose total does count them.
    // No aired_episodes on the show: the seasons' own "aired" (progress).
    if (aired <= 0) aired = airedTemps;
    if (aired > 0 && (vistosAired >= aired || vistosTodos >= aired) && k < cap) {
      snprintf(v[k].id, sizeof v[0].id, "%s", id);
      v[k++].tmdb = tmdb;
    }
  }
  ultSeries = nShows;
  ultEpisodios = epsUnicos;
  *n = ordenarTitulos(v, k);
  *eps = e;
  *nEps = ordenarEps(e, ke);
  return v;
}

// ------------------------------------------------------------------ state

// What the worker read and the UI thread has not applied yet. Each list is
// handed over only when it was downloaded (a NULL list = unchanged).
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static int fioVivo, pedido = 1;
static time_t ultimaVez;
static char credUsada[220];              // the Authorization line of the last read
static char marcaFilmes[40], marcaEps[40], marcaLista[40];  // last_activities of the last good read
static TvEstado estado;                  // what Settings shows (traktvistos_estado)
static struct {
  int filmesNovos, seriesNovas;
  TvTitulo *filmes; int nFilmes;
  TvTitulo *series; int nSeries;
  TvEpisodio *eps; int nEps;
} pronto;

// Applied (UI thread only): what is marked now because Trakt said so.
static TvTitulo *aFilmes, *aSeries;
static TvEpisodio *aEps;
static int naFilmes, naSeries, naEps;

typedef struct { const char *cab[4]; char aut[220], chave[140]; } TvCab;

// `campo` of the object `grupo` in /sync/last_activities.
static void atividade(const char *corpo, const char *grupo, const char *campo,
                      char *dst, size_t tam) {
  char chave[24];
  dst[0] = 0;
  snprintf(chave, sizeof chave, "\"%s\"", grupo);
  const char *g = strstr(corpo, chave);
  if (!g) return;
  g = strchr(g, '{');
  if (!g) return;
  js_texto(g, js_fim(g), campo, dst, tam);
}

static int contarItens(const char *json) {
  int n = 0;
  for (const char *p = js_raiz_array(json); p; p = js_prox(js_fim(p))) n++;
  return n;
}

static void *fio(void *arg) {
  TvCab *c = arg;
  char mf[40] = "", me[40] = "", ml[40] = "";
  int st = 0;
  pthread_mutex_lock(&trava);
  estado.estado = TV_RODANDO;
  pthread_mutex_unlock(&trava);
  char *ativ = rede_baixar_st("https://api.trakt.tv/sync/last_activities", 15, c->cab, &st);
  int ativOk = ativ && st >= 200 && st < 300;
  if (ativOk) {
    atividade(ativ, "movies", "watched_at", mf, sizeof mf);
    atividade(ativ, "episodes", "watched_at", me, sizeof me);
    atividade(ativ, "watchlist", "updated_at", ml, sizeof ml);
  }
  free(ativ);
  if (!ativOk) {
    // Trakt refused or did not answer: nothing else is asked this round.
    pthread_mutex_lock(&trava);
    estado.estado = TV_ERRO;
    estado.erroHttp = st;
    fioVivo = 0;
    pthread_mutex_unlock(&trava);
    printf("[traktvistos] last_activities falhou (HTTP %d)\n", st);
    fflush(stdout);
    free(c);
    return NULL;
  }
  pthread_mutex_lock(&trava);
  int querFilmes = !mf[0] || strcmp(mf, marcaFilmes);
  int querEps = !me[0] || strcmp(me, marcaEps);
  int querLista = !ml[0] || strcmp(ml, marcaLista);
  pthread_mutex_unlock(&trava);

  TvTitulo *filmes = NULL, *series = NULL; TvEpisodio *eps = NULL;
  int nf = 0, ns = 0, ne = 0, okF = 0, okS = 0, okL = 0, nl = 0, falhou = 0;
  if (querFilmes) {
    // Paginated since July 2026 (trakt.c trakt_baixar_paginas): one plain
    // request only brought the 100 most recent.
    char *b = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/movies", 250, c->cab);
    if (b) { filmes = traktvistos_ler_filmes(b, &nf); okF = filmes != NULL; free(b); }
    if (!okF) falhou = 1;
  }
  if (querEps) {
    // Seasons and episodes only come with extended=progress now (100 per
    // page); the plain list has just title, ids and aired_episodes.
    char *b = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/shows?extended=progress", 100, c->cab);
    if (!b) b = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/shows?extended=full,progress", 100, c->cab);
    if (b) { series = traktvistos_ler_series(b, &ns, &eps, &ne); okS = series != NULL; free(b); }
    if (!okS) falhou = 1;
  }
  if (querLista) {
    // Only for the Settings count (the watchlist rows read it themselves).
    char *b = trakt_baixar_paginas("https://api.trakt.tv/sync/watchlist", 250, c->cab);
    if (b) { nl = contarItens(b); okL = 1; free(b); }
    else falhou = 1;
  }
  pthread_mutex_lock(&trava);
  if (okF) {
    free(pronto.filmes); pronto.filmes = filmes; pronto.nFilmes = nf; pronto.filmesNovos = 1;
    snprintf(marcaFilmes, sizeof marcaFilmes, "%s", mf);
    estado.filmes = nf;
  } else free(filmes);
  if (okS) {
    free(pronto.series); free(pronto.eps);
    pronto.series = series; pronto.nSeries = ns; pronto.eps = eps; pronto.nEps = ne; pronto.seriesNovas = 1;
    snprintf(marcaEps, sizeof marcaEps, "%s", me);
    estado.series = ultSeries;
    estado.concluidas = ns;
    estado.episodios = ultEpisodios;
  } else { free(series); free(eps); }
  if (okL) {
    snprintf(marcaLista, sizeof marcaLista, "%s", ml);
    estado.lista = nl;
  }
  estado.estado = falhou ? TV_ERRO : TV_OK;
  estado.erroHttp = falhou ? -1 : 0;
  if (!falhou) estado.quando = time(NULL);
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  if (okF || okS) {
    printf("[traktvistos] %s%s: %d filmes, %d series concluidas, %d episodios\n",
           okF ? "filmes" : "", okS ? (okF ? "+series" : "series") : "", nf, ns, ne);
    fflush(stdout);
  }
  free(c);
  return NULL;
}

void traktvistos_estado(TvEstado *out) {
  pthread_mutex_lock(&trava);
  *out = estado;
  pthread_mutex_unlock(&trava);
}

void traktvistos_sincronizar_agora(void) {
  pthread_mutex_lock(&trava);
  // Forget what was read, so every list is downloaded again whatever
  // /sync/last_activities says; the diff on apply still unmarks what is gone.
  marcaFilmes[0] = marcaEps[0] = marcaLista[0] = 0;
  pedido = 1;
  if (!fioVivo) estado.estado = TV_RODANDO;   // the row says so at once
  pthread_mutex_unlock(&trava);
}

// Marks `novo` and unmarks what was in `velho` and is gone. Both sorted.
static void marcarTitulo(const TvTitulo *t, const char *tipo, int visto) {
  cat_historico_definir_id(t->id, tipo, visto);
  if (t->tmdb > 0 && strncmp(t->id, "tmdb:", 5)) {
    char alt[24];
    snprintf(alt, sizeof alt, "tmdb:%ld", t->tmdb);
    cat_historico_definir_id(alt, tipo, visto);
  }
}
static void aplicarTitulos(const TvTitulo *velho, int nv, const TvTitulo *novo, int nn,
                           const char *tipo) {
  for (int i = 0; i < nn; i++) marcarTitulo(&novo[i], tipo, 1);
  for (int i = 0; i < nv; i++)
    if (!bsearch(&velho[i], novo, (size_t)nn, sizeof *novo, cmpTitulo))
      marcarTitulo(&velho[i], tipo, 0);
}

static void esquecerAplicado(void) {
  // Unmark what this module marked: a different Trakt account (profile switch)
  // or no account must not keep the previous one's marks.
  for (int i = 0; i < naFilmes; i++) marcarTitulo(&aFilmes[i], "movie", 0);
  for (int i = 0; i < naSeries; i++) marcarTitulo(&aSeries[i], "series", 0);
  for (int i = 0; i < naEps; i++) vistoep_definir(aEps[i].id, aEps[i].temp, aEps[i].ep, 0);
  free(aFilmes); free(aSeries); free(aEps);
  aFilmes = aSeries = NULL; aEps = NULL;
  naFilmes = naSeries = naEps = 0;
}

void traktvistos_pump(void) {
  TvCab cab;
  int ligado = trakt_cabecalhos(cab.cab, cab.aut, sizeof cab.aut, cab.chave, sizeof cab.chave);
  pthread_mutex_lock(&trava);
  // 1. Apply what the worker brought.
  if (pronto.filmesNovos) {
    aplicarTitulos(aFilmes, naFilmes, pronto.filmes, pronto.nFilmes, "movie");
    free(aFilmes); aFilmes = pronto.filmes; naFilmes = pronto.nFilmes;
    pronto.filmes = NULL; pronto.filmesNovos = 0;
  }
  if (pronto.seriesNovas) {
    aplicarTitulos(aSeries, naSeries, pronto.series, pronto.nSeries, "series");
    free(aSeries); aSeries = pronto.series; naSeries = pronto.nSeries;
    for (int i = 0; i < pronto.nEps; i++)
      vistoep_definir(pronto.eps[i].id, pronto.eps[i].temp, pronto.eps[i].ep, 1);
    for (int i = 0; i < naEps; i++)
      if (!bsearch(&aEps[i], pronto.eps, (size_t)pronto.nEps, sizeof *aEps, cmpEp))
        vistoep_definir(aEps[i].id, aEps[i].temp, aEps[i].ep, 0);
    free(aEps); aEps = pronto.eps; naEps = pronto.nEps;
    pronto.series = NULL; pronto.eps = NULL; pronto.seriesNovas = 0;
  }
  // 2. A different account (or none): forget, and read again from scratch.
  const char *cred = ligado ? cab.aut : "";
  if (strcmp(cred, credUsada)) {
    if (fioVivo) { pthread_mutex_unlock(&trava); return; }   // let the old read land first
    if (credUsada[0]) esquecerAplicado();
    free(pronto.filmes); free(pronto.series); free(pronto.eps);
    memset(&pronto, 0, sizeof pronto);
    marcaFilmes[0] = marcaEps[0] = marcaLista[0] = 0;
    memset(&estado, 0, sizeof estado);
    snprintf(credUsada, sizeof credUsada, "%s", cred);
    pedido = 1;
  }
  // 3. Start a read when due.
  time_t agora = time(NULL);
  if (ligado && !fioVivo && (pedido || agora - ultimaVez >= TV_INTERVALO)) {
    TvCab *c = malloc(sizeof *c);
    if (c) {
      *c = cab;
      c->cab[0] = c->aut; c->cab[2] = c->chave;   // point into the copy
      pthread_t t;
      if (pthread_create(&t, NULL, fio, c) == 0) {
        pthread_detach(t);
        fioVivo = 1; pedido = 0; ultimaVez = agora;
      } else {
        free(c); ultimaVez = agora;
      }
    }
  }
  pthread_mutex_unlock(&trava);
}
