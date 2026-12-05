// Simkl as a source for resume and a destination for the "+". See simkl.h: the
// routes are there (all checked in the official documentation), what was left out and the
// thread model.
#include "simkl.h"
#include "simklauth.h"
#include "nuvem.h"
#include "rede.h"
#include "js.h"
#include "idioma.h"
#include "trakt.h"
#include "artemetahub.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define SMK_API "https://api.simkl.com"
// Resume: the same cap as the row (CONT_MAX in descoberta.c) with slack for the
// "up next" to compete for a place with the paused ones.
#define SMK_PLAY_MAX 64
// Known Plan to Watch, for the "-" guard. 400 ids x 24 B = ~10 KB; a real
// person's "want to watch" list fits with room to spare.
#define SMK_PTW_MAX 400

int simkl_ativo(void) { return simklauth_token()[0] != 0; }

const char *simkl_aviso_sem_vinculo(int querSimkl) {
  return (querSimkl && !simkl_ativo()) ? SIMKL_VINCULE : NULL;
}

// ------------------------------------------------------------ JSON por nivel

// Value of key `chave` at DEPTH 1 of the first object in [ini,fim).
// js_texto stops at the first "imdb" of the whole span; in a series playback item the
// "episode" block may come before the "show", and in an all-items item the
// "show" is a sibling of fields like "last_watched". Reading by level is what guarantees
// that the title and the imdb are THE WORK'S. *vi/*vf delimit the raw value.
static int valorRaiz(const char *ini, const char *fim, const char *chave,
                     const char **vi, const char **vf) {
  const char *p = ini;
  size_t n = strlen(chave);
  int prof = 0;
  if (!p) return 0;
  if (!fim) fim = p + strlen(p);
  while (p < fim && *p != '{') p++;
  for (; p < fim && *p; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < fim && *q && *q != '"') q += (*q == '\\' && q[1]) ? 2 : 1;
      if (prof == 1 && (size_t)(q - a) == n && !strncmp(a, chave, n)) {
        const char *v = q + 1;
        while (v < fim && (unsigned char)*v <= ' ') v++;
        if (v < fim && *v == ':') {
          for (v++; v < fim && (unsigned char)*v <= ' '; v++) ;
          *vi = v;
          if (*v == '{' || *v == '[') *vf = js_fim(v);
          else if (*v == '"') {
            const char *r = v + 1;
            while (r < fim && *r && *r != '"') r += (*r == '\\' && r[1]) ? 2 : 1;
            *vf = r < fim ? r + 1 : fim;
          } else {
            const char *r = v;
            while (r < fim && *r != ',' && *r != '}' && *r != ']') r++;
            *vf = r;
          }
          return *vf > *vi;
        }
      }
      if (q >= fim || !*q) break;
      p = q;
      continue;
    }
    if (*p == '{' || *p == '[') prof++;
    else if ((*p == '}' || *p == ']') && --prof == 0) break;
  }
  return 0;
}

// The `chave` object at the root ("show", "movie", "episode"). 0 when missing or
// null — all-items sends "next_to_watch": null and playback may have no
// "episode".
static int objetoRaiz(const char *ini, const char *fim, const char *chave,
                      const char **oi, const char **of) {
  return valorRaiz(ini, fim, chave, oi, of) && **oi == '{';
}

// Title, year and ids.imdb of a work object (show/movie/anime). 0 without imdb.
static int lerObra(const char *oi, const char *of, CatItem *d, char *imdb,
                   size_t nImdb) {
  const char *ii, *ifim;
  imdb[0] = 0;
  js_texto_raiz_em(oi, of, "title", d->titulo, sizeof d->titulo);
  if (objetoRaiz(oi, of, "ids", &ii, &ifim))
    js_texto(ii, ifim, "imdb", imdb, nImdb);
  // An id that is not "tt..." is of no use to anyone here: metahub, Cinemeta and the
  // addons index by IMDb. Refusing at read time avoids a card without art.
  if (imdb[0] != 't' || imdb[1] != 't') { imdb[0] = 0; return 0; }
  { int ano = (int)js_num(oi, of, "year", 0.0);
    if (ano > 1800) snprintf(d->meta, sizeof d->meta, "%d", ano); }
  return 1;
}

// ------------------------------------------------------------ leitores puros

int simkl_ler_playback(const char *json, CatItem *dst, long long *ids, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_raiz_array(json); p && *p == '{' && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of, *ei = NULL, *ef = NULL, *vi, *vf;
    CatItem *d = &dst[n];
    char imdb[24], quando[40] = "";
    int serie = 0, anime = 0;
    memset(d, 0, sizeof *d);
    if (objetoRaiz(p, f, "movie", &oi, &of)) serie = 0;
    else if (objetoRaiz(p, f, "show", &oi, &of)) serie = 1;
    else if (objetoRaiz(p, f, "anime", &oi, &of)) serie = anime = 1;
    else continue;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) continue;
    if (serie) {
      int t = 0, e = 0;
      if (!objetoRaiz(p, f, "episode", &ei, &ef)) continue;
      // ANIME ONLY WITH TVDB NUMBERING. The doc: "Anime episodes return both
      // AniDB episode numbers (season, number) and TVDB numbers (tvdb_season,
      // tvdb_number)". The rest of the app speaks TVDB; AniDB would put the card on the
      // wrong episode — worse than not showing it.
      t = (int)js_num(ei, ef, "tvdb_season", 0.0);
      e = (int)js_num(ei, ef, "tvdb_number", 0.0);
      if (!anime && (t <= 0 || e <= 0)) {
        t = (int)js_num(ei, ef, "season", 0.0);
        e = (int)js_num(ei, ef, "episode", 0.0);
        if (e <= 0) e = (int)js_num(ei, ef, "number", 0.0);
      }
      if (t <= 0 || e <= 0) continue;
      d->temporada = t;
      d->episodio = e;
      js_texto_raiz_em(ei, ef, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
      snprintf(d->tipo, sizeof d->tipo, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
      snprintf(d->tipo, sizeof d->tipo, "movie");
    }
    // `progress` is a percentage as a float (0-100, "45.5"). The limits of 1% to
    // 90% are applied in montarContinuar, the same for the three sources.
    if (valorRaiz(p, f, "progress", &vi, &vf)) d->progresso = (int)atof(vi);
    if (js_texto_raiz_em(p, f, "paused_at", quando, sizeof quando))
      d->retomadoMs = js_ms_iso(quando);
    if (ids) {
      // The ROOT's "id" is the playback record's — what DELETE
      // /sync/playback/{id} asks for. "64bit integer" in the doc: atof stores integers
      // exactly up to 2^53, and Simkl's id is far from that.
      ids[n] = valorRaiz(p, f, "id", &vi, &vf) ? (long long)atof(vi) : 0;
    }
    n++;
  }
  return n;
}

int simkl_ler_assistindo(const char *json, CatItem *dst, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  // With nothing in "watching" Simkl responds `null` or `{}` — js_array returns
  // NULL and the loop doesn't even start.
  for (p = js_array(json, NULL, "shows"); p && *p == '{' && n < max;
       p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of;
    CatItem *d = &dst[n];
    char imdb[24], prox[16] = "", quando[40] = "";
    int t = 0, e = 0;
    memset(d, 0, sizeof *d);
    // "S01E05". When caught up with what has aired it comes null, and then there is nothing to follow.
    if (!js_texto_raiz_em(p, f, "next_to_watch", prox, sizeof prox)) continue;
    if (sscanf(prox, "S%dE%d", &t, &e) != 2 || t <= 0 || e <= 0) continue;
    if (!objetoRaiz(p, f, "show", &oi, &of)) continue;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) continue;
    d->temporada = t;
    d->episodio = e;
    d->progresso = 0;
    snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, t, e);
    snprintf(d->tipo, sizeof d->tipo, "series");
    // The "up next" instant is that of the LAST EPISODE WATCHED, as on Trakt
    // (ult[].quandoMs): it is what says when the person touched this series.
    if (js_texto_raiz_em(p, f, "last_watched_at", quando, sizeof quando))
      d->retomadoMs = js_ms_iso(quando);
    n++;
  }
  return n;
}

int simkl_ler_plantowatch(const char *json, int serie, CatItem *dst, int max) {
  const char *p;
  int n = 0;
  if (!json || !dst) return 0;
  for (p = js_array(json, NULL, serie ? "shows" : "movies"); p && *p == '{' && n < max;
       p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *oi, *of;
    CatItem *d = &dst[n];
    char imdb[24];
    memset(d, 0, sizeof *d);
    if (!objetoRaiz(p, f, serie ? "show" : "movie", &oi, &of)) continue;
    if (!lerObra(oi, of, d, imdb, sizeof imdb)) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
    d->naLista = 1;
    // The same finish as trakt_lista: deterministic art by IMDb, without
    // a GET per item, and the usual genre for the poster's caption.
    arte_metahub_preencher(d);
    snprintf(d->genero, sizeof d->genero, "%s",
             i18n(serie ? "Programa de TV" : "Filme"));
    snprintf(d->classificacao, sizeof d->classificacao, "14");
    n++;
  }
  return n;
}

static int imdbValido(const char *s) {
  int i;
  if (!s || s[0] != 't' || s[1] != 't' || !s[2]) return 0;
  for (i = 2; s[i] && s[i] != ':'; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return i < 20;
}

int simkl_corpo_lista(char *dst, size_t tam, const char *imdb,
                      const char *tipo, int adicionar) {
  char id[24];
  const char *dp;
  size_t k;
  int w;
  if (!dst || !tam || !imdbValido(imdb)) return 0;
  dp = strchr(imdb, ':');
  k = dp ? (size_t)(dp - imdb) : strlen(imdb);
  if (k >= sizeof id) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  // Movie and series in separate vectors, as on Trakt: an IMDb id resolved
  // in the wrong scope matches another title, or none. Anime goes in "shows" — the
  // doc for add-to-list and history/remove accepts both there.
  w = snprintf(dst, tam,
               adicionar ? "{\"%s\":[{\"to\":\"plantowatch\",\"ids\":{\"imdb\":\"%s\"}}]}"
                         : "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
               (tipo && !strcmp(tipo, "series")) ? "shows" : "movies", id);
  return w > 0 && (size_t)w < tam;
}

const char *simkl_rota_lista(int adicionar) {
  return adicionar ? "/sync/add-to-list" : "/sync/history/remove";
}

// ------------------------------------------------------------ history (watched)
//
// Bodies of /sync/history and /sync/history/remove. See simkl.h for the routes and the
// source; here only the assembly, pure, so the test can check text against text.

// Appends with snprintf and says whether it fit. `*u` advances; if it overflowed, the whole body is
// refused (0) instead of coming out cut off — half a JSON the server reads as
// 400, or worse, as another title.
static int anexar(char *dst, size_t tam, size_t *u, const char *fmt, int a, int b) {
  int w;
  if (*u >= tam) return 0;
  w = snprintf(dst + *u, tam - *u, fmt, a, b);
  if (w < 0 || (size_t)w >= tam - *u) return 0;
  *u += (size_t)w;
  return 1;
}

static int baseImdb(const char *imdb, char *id, size_t tam) {
  size_t k;
  if (!imdbValido(imdb)) return 0;
  k = strcspn(imdb, ":");
  if (k >= tam) return 0;
  memcpy(id, imdb, k); id[k] = 0;
  return 1;
}

int simkl_corpo_historico_eps(char *dst, size_t tam, const char *imdb,
                              const VistoPar *pares, int qtd) {
  char id[24], feita[SMK_LOTE_MAX];
  size_t u = 0;
  int i, j, prim = 1;
  if (!dst || !tam || !pares || qtd < 1 || !baseImdb(imdb, id, sizeof id)) return 0;
  if (qtd > SMK_LOTE_MAX) qtd = SMK_LOTE_MAX;
  memset(feita, 0, sizeof feita);
  { int w = snprintf(dst, tam, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= tam) return 0;
    u = (size_t)w; }
  // GROUPS BY SEASON without assuming order, like trakt_episodios_marcar: the
  // "up to here" batch crosses seasons and each one has to appear ONCE.
  // Without watched_at: the doc says the server uses the request's time.
  for (i = 0; i < qtd; i++) {
    int primEp = 1;
    if (feita[i]) continue;
    if (!anexar(dst, tam, &u, prim ? "{\"number\":%d,\"episodes\":[" : ",{\"number\":%d,\"episodes\":[",
                pares[i].temporada, 0)) return 0;
    prim = 0;
    for (j = i; j < qtd; j++) {
      if (feita[j] || pares[j].temporada != pares[i].temporada) continue;
      feita[j] = 1;
      if (!anexar(dst, tam, &u, primEp ? "{\"number\":%d}" : ",{\"number\":%d}",
                  pares[j].episodio, 0)) return 0;
      primEp = 0;
    }
    if (!anexar(dst, tam, &u, "]}", 0, 0)) return 0;
  }
  return anexar(dst, tam, &u, "]}]}", 0, 0);
}

int simkl_corpo_historico_titulo(char *dst, size_t tam, const char *imdb,
                                 const char *tipo, const int *temporadas,
                                 int nt, int visto) {
  char id[24];
  size_t u = 0;
  int i, serie = tipo && !strcmp(tipo, "series");
  if (!dst || !tam || !baseImdb(imdb, id, sizeof id)) return 0;
  if (!serie || visto) {
    // Movie (both directions) and marked series: the object with ids only. For
    // a series, the mark-as-watched guide: "Drop both seasons and episodes" marks
    // every episode.
    int w = snprintf(dst, tam, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
                     serie ? "shows" : "movies", id);
    return w > 0 && (size_t)w < tam;
  }
  // UNMARKING A SERIES WITHOUT SEASONS DELETES THE SERIES FROM SIMKL'S LIBRARY (warning
  // on the remove-from-history page). With the list of seasons, each entry without
  // `episodes` is expanded by the server and the series stays in the library. Without a
  // known season there is no safe body: 0, and nothing is sent.
  if (!temporadas || nt < 1) return 0;
  { int w = snprintf(dst, tam, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[", id);
    if (w < 0 || (size_t)w >= tam) return 0;
    u = (size_t)w; }
  for (i = 0; i < nt; i++)
    if (!anexar(dst, tam, &u, i ? ",{\"number\":%d}" : "{\"number\":%d}", temporadas[i], 0))
      return 0;
  return anexar(dst, tam, &u, "]}]}", 0, 0);
}

const char *simkl_rota_historico(int visto) {
  return visto ? "/sync/history" : "/sync/history/remove";
}

// ------------------------------------------------------------ transporte

// A request to the api. `consulta` goes AFTER the three mandatory parameters.
// `metodo`: 'G' GET, 'P' POST, 'D' DELETE. The token goes only in the header, and
// nothing here prints the URL — the client_id is not a secret, but the app's habit is
// to log only the path (see rede_url_publica).
static char *pedir(char metodo, const char *caminho, const char *consulta,
                   const char *corpo, int *st) {
  char url[640], cid[200], nome[120], aut[400];
  const char *cab[4];
  char *r;
  *st = 0;
  if (!simkl_ativo() || !nuvem_simkl_cliente()[0]) return NULL;
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  nuvem_url_escapar(nuvem_simkl_app()[0] ? nuvem_simkl_app() : "nuvio", nome, sizeof nome);
  snprintf(url, sizeof url, "%s%s?client_id=%s&app-name=%s&app-version=1.0.1%s%s",
           SMK_API, caminho, cid, nome, consulta ? "&" : "", consulta ? consulta : "");
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", simklauth_token());
  cab[0] = aut;
  cab[1] = "Accept: application/json";
  cab[2] = "User-Agent: BetterNuvio/1.0";
  cab[3] = NULL;
  if (metodo == 'P')      r = rede_postar_st(url, 20, cab, corpo ? corpo : "", st);
  else if (metodo == 'D') r = rede_apagar(url, 20, cab, st);
  else                    r = rede_baixar_st(url, 25, cab, st);
  memset(aut, 0, sizeof aut);
  return r;
}

static char *pegar(const char *caminho, const char *consulta, int *st) {
  char *r = pedir('G', caminho, consulta, NULL, st);
  if (r && (*st < 200 || *st >= 300)) {
    printf("[simkl] %s -> HTTP %d\n", caminho, *st);
    fflush(stdout);
    free(r);
    return NULL;
  }
  return r;
}

// Cheap signature of a body (FNV-1a). 0 = no body.
static unsigned long assinar(const char *s) {
  unsigned long h = 1469598103UL;
  if (!s || !*s) return 0;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619UL;
  return h ? h : 1;
}

// ------------------------------------------------------------ estado

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Playback records from the last read (composite key -> id), for the
// DELETE, and the "tt:S:E" ids that are "up next". Side tables for the same
// reason as trakt.c: sizeof(CatItem) is the header of the on-disk cache.
static struct { char chave[28]; long long id; } play[SMK_PLAY_MAX];
static int nPlay;
static char proxIds[SMK_PLAY_MAX][28];
static int nProx;
// Known Plan to Watch: what the last read brought and what the "+" here
// put in after it. It is only the "-" guard (see simkl.h).
static char ptw[SMK_PTW_MAX][24];
static int nPtw;

// CACHE BY /sync/activities. The doc is explicit: "For continuous sync, do NOT
// call /sync/all-items on a timer", and threatens to suspend the client_id. The rule
// here is the simplest one that complies: the activities body is kept by
// signature; equal to the last read's = nothing changed in any list, and the
// stored bodies are valid. Activities cost one small GET per cycle, which is
// what the doc calls "the cheapest call in the API". It doesn't use date_from: the
// lists read here (watching, plantowatch) are small, and incremental would
// require storing and merging state across startups.
static unsigned long assCw, assPtw;
static char *corpoPlay, *corpoAssist, *corpoPtwFilmes, *corpoPtwSeries;

static void trocar(char **dst, char *novo) { free(*dst); *dst = novo; }

void simkl_esquecer(void) {
  pthread_mutex_lock(&trava);
  nPlay = nProx = nPtw = 0;
  assCw = assPtw = 0;
  trocar(&corpoPlay, NULL); trocar(&corpoAssist, NULL);
  trocar(&corpoPtwFilmes, NULL); trocar(&corpoPtwSeries, NULL);
  pthread_mutex_unlock(&trava);
}

static unsigned long atividades(void) {
  int st = 0;
  char *r = pegar("/sync/activities", NULL, &st);
  unsigned long h = assinar(r);
  free(r);
  return h;
}

int simkl_e_a_seguir(const char *id) {
  int i, sim = 0;
  if (!id) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nProx && !sim; i++) sim = !strcmp(proxIds[i], id);
  pthread_mutex_unlock(&trava);
  return sim;
}

static int mesmaSerie(const char *a, const char *b) {
  size_t la = strcspn(a, ":"), lb = strcspn(b, ":");
  return la == lb && !strncmp(a, b, la);
}

int simkl_continuar(CatItem *saida, int max) {
  CatItem *prox;
  long long ids[SMK_PLAY_MAX];
  unsigned long h;
  char *cPlay = NULL, *cAssist = NULL;
  int n, nP, i, k;
  if (!saida || max <= 0) return 0;
  if (!simkl_ativo()) {
    pthread_mutex_lock(&trava); nPlay = nProx = 0; pthread_mutex_unlock(&trava);
    return 0;
  }
  if (max > SMK_PLAY_MAX) max = SMK_PLAY_MAX;

  h = atividades();
  pthread_mutex_lock(&trava);
  if (h && h == assCw && corpoPlay && corpoAssist) {
    cPlay = strdup(corpoPlay);
    cAssist = strdup(corpoAssist);
  }
  pthread_mutex_unlock(&trava);
  if (!cPlay || !cAssist) {
    int st = 0;
    free(cPlay); free(cAssist);
    cPlay = pegar("/sync/playback", NULL, &st);
    cAssist = pegar("/sync/all-items/shows/watching", NULL, &st);
    pthread_mutex_lock(&trava);
    // Only stores the whole pair: half a response counting as "nothing changed" until the
    // next activity would be a depleted row for hours.
    if (h && cPlay && cAssist) {
      trocar(&corpoPlay, strdup(cPlay));
      trocar(&corpoAssist, strdup(cAssist));
      assCw = h;
    } else assCw = 0;
    pthread_mutex_unlock(&trava);
    printf("[simkl] retomada: baixada (%s)\n", h ? "atividade nova" : "sem atividades");
  } else {
    printf("[simkl] retomada: atividades iguais, corpos guardados\n");
  }

  n = simkl_ler_playback(cPlay, saida, ids, max);
  pthread_mutex_lock(&trava);
  nPlay = 0;
  for (i = 0; i < n; i++)
    if (ids[i] > 0 && nPlay < SMK_PLAY_MAX) {
      snprintf(play[nPlay].chave, sizeof play[nPlay].chave, "%s", saida[i].imdb);
      play[nPlay].id = ids[i];
      nPlay++;
    }
  nProx = 0;
  pthread_mutex_unlock(&trava);

  // "UP NEXT" competes for a place as on Trakt: a series already paused doesn't come in again;
  // with the list full, it takes the place of the oldest item if it is newer.
  // On the heap and only during assembly: 64 CatItem are ~1 MB, and this runs once
  // per discovery cycle.
  prox = (CatItem *)malloc(sizeof(CatItem) * SMK_PLAY_MAX);
  nP = prox ? simkl_ler_assistindo(cAssist, prox, SMK_PLAY_MAX) : 0;
  for (k = 0; k < nP; k++) {
    int ja = 0, alvo;
    for (i = 0; i < n && !ja; i++) ja = mesmaSerie(saida[i].imdb, prox[k].imdb);
    if (ja) continue;
    if (n < max) alvo = n++;
    else {
      int vel = 0;
      for (i = 1; i < n; i++) if (saida[i].retomadoMs < saida[vel].retomadoMs) vel = i;
      if (saida[vel].retomadoMs >= prox[k].retomadoMs) continue;
      alvo = vel;
    }
    saida[alvo] = prox[k];
    pthread_mutex_lock(&trava);
    if (nProx < SMK_PLAY_MAX)
      snprintf(proxIds[nProx++], sizeof proxIds[0], "%s", prox[k].imdb);
    pthread_mutex_unlock(&trava);
  }
  free(prox);
  free(cPlay);
  free(cAssist);

  // Most recent first: it is the order in which the row cuts.
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = saida[a];
      for (b = a - 1; b >= 0 && saida[b].retomadoMs < t.retomadoMs; b--) saida[b + 1] = saida[b];
      saida[b + 1] = t;
    } }
  printf("[simkl] retomada: %d pausado(s) + %d a seguir candidato(s) -> %d\n",
         nPlay, nP, n);
  fflush(stdout);
  // The resume metadata is resolved by the profile's addon in
  // montarContinuar. Don't request Cinemeta nor show its provisional translation.
  return n;
}

int simkl_plantowatch(CatItem *saida, int max) {
  unsigned long h;
  char *cF = NULL, *cS = NULL;
  int n = 0, i;
  if (!saida || max <= 0 || !simkl_ativo()) return 0;
  h = atividades();
  pthread_mutex_lock(&trava);
  if (h && h == assPtw && corpoPtwFilmes && corpoPtwSeries) {
    cF = strdup(corpoPtwFilmes);
    cS = strdup(corpoPtwSeries);
  }
  pthread_mutex_unlock(&trava);
  if (!cF || !cS) {
    int st = 0;
    free(cF); free(cS);
    cF = pegar("/sync/all-items/movies/plantowatch", NULL, &st);
    cS = pegar("/sync/all-items/shows/plantowatch", NULL, &st);
    pthread_mutex_lock(&trava);
    if (h && cF && cS) {
      trocar(&corpoPtwFilmes, strdup(cF));
      trocar(&corpoPtwSeries, strdup(cS));
      assPtw = h;
    } else assPtw = 0;
    pthread_mutex_unlock(&trava);
  }
  n = simkl_ler_plantowatch(cF, 0, saida, max);
  n += simkl_ler_plantowatch(cS, 1, saida + n, max - n);
  // ONLY REPLACES THE TABLE WITH BOTH RESPONSES IN HAND. Without network, the old
  // table remains valid: emptying it would make the "-" refuse a title that is
  // really there.
  if (cF && cS) {
    pthread_mutex_lock(&trava);
    nPtw = 0;
    for (i = 0; i < n && nPtw < SMK_PTW_MAX; i++)
      snprintf(ptw[nPtw++], sizeof ptw[0], "%s", saida[i].imdb);
    pthread_mutex_unlock(&trava);
  }
  free(cF); free(cS);
  printf("[simkl] plantowatch: %d\n", n);
  fflush(stdout);
  return n;
}

int simkl_na_plantowatch(const char *imdb) {
  int i, sim = 0;
  size_t L;
  if (!imdb || !imdb[0]) return 0;
  L = strcspn(imdb, ":");
  pthread_mutex_lock(&trava);
  for (i = 0; i < nPtw && !sim; i++)
    sim = strlen(ptw[i]) == L && !strncmp(ptw[i], imdb, L);
  pthread_mutex_unlock(&trava);
  return sim;
}

// ------------------------------------------------------------ escritas

static volatile int listaEstado;
static int listaFioVivo;
static char alvoId[24], alvoTipo[8];
static int alvoAdicionar;

static void ptwMarcar(const char *id, int dentro) {
  int i;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nPtw; i++) if (!strcmp(ptw[i], id)) break;
  if (dentro && i == nPtw && nPtw < SMK_PTW_MAX)
    snprintf(ptw[nPtw++], sizeof ptw[0], "%s", id);
  if (!dentro && i < nPtw) { memmove(ptw[i], ptw[i + 1], sizeof ptw[0] * (size_t)(nPtw - i - 1)); nPtw--; }
  // The list changed by our hand: the next cycle has to re-read, even if the
  // activities arrive at the same body due to some server delay.
  assPtw = 0;
  pthread_mutex_unlock(&trava);
}

static void *fioLista(void *u) {
  char corpo[200], id[24], tipo[8];
  char *r;
  int adicionar, st = 0, ok;
  (void)u;
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", alvoId);
  snprintf(tipo, sizeof tipo, "%s", alvoTipo);
  adicionar = alvoAdicionar;
  pthread_mutex_unlock(&trava);
  ok = simkl_corpo_lista(corpo, sizeof corpo, id, tipo, adicionar);
  r = ok ? pedir('P', simkl_rota_lista(adicionar), NULL, corpo, &st) : NULL;
  // 2xx is the only proof. The add-to-list responds 201 with "not_found" when
  // it didn't find the id — that is also transport success, and the log counts it.
  ok = st >= 200 && st < 300;
  if (ok) ptwMarcar(id, adicionar);
  { const char *nf = r ? strstr(r, "\"not_found\"") : NULL;
    printf("[simkl] plantowatch %s %s (%s) -> %s (HTTP %d)%s\n",
           adicionar ? "add" : "del", id, tipo, ok ? "confirmado" : "falhou", st,
           nf && strstr(nf, id) ? " [nao encontrado no Simkl]" : ""); }
  fflush(stdout);
  free(r);
  listaEstado = ok ? SMK_OP_CONFIRMADA : SMK_OP_FALHA;
  pthread_mutex_lock(&trava); listaFioVivo = 0; pthread_mutex_unlock(&trava);
  return NULL;
}

int simkl_lista_tipo(const char *imdb, const char *tipo, int adicionar) {
  pthread_t t;
  size_t k;
  if (!simkl_ativo() || !imdbValido(imdb)) { listaEstado = SMK_OP_FALHA; return 0; }
  if (!adicionar && !simkl_na_plantowatch(imdb)) {
    // See simkl.h: /sync/history/remove would delete the title's history.
    printf("[simkl] del %s: fora do Plan to Watch conhecido; nada mandado\n", imdb);
    fflush(stdout);
    listaEstado = SMK_OP_FALHA;
    return 0;
  }
  pthread_mutex_lock(&trava);
  if (listaFioVivo) { pthread_mutex_unlock(&trava); return 0; }
  k = strcspn(imdb, ":");
  if (k >= sizeof alvoId) k = sizeof alvoId - 1;
  memcpy(alvoId, imdb, k); alvoId[k] = 0;
  snprintf(alvoTipo, sizeof alvoTipo, "%s",
           (tipo && !strcmp(tipo, "series")) || strchr(imdb, ':') ? "series" : "movie");
  alvoAdicionar = adicionar;
  listaEstado = SMK_OP_PENDENTE;
  listaFioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&t, NULL, fioLista, NULL) != 0) {
    pthread_mutex_lock(&trava); listaFioVivo = 0; pthread_mutex_unlock(&trava);
    listaEstado = SMK_OP_FALHA;
    return 0;
  }
  pthread_detach(t);
  return 1;
}

int simkl_lista_estado(void) { return listaEstado; }

// History POST, SYNCHRONOUS (the caller is already on a thread: visto.c). 2xx
// alone proves nothing: the doc says to look at `not_found`, which comes back with the
// objects that the server didn't resolve. An `"ids"` inside it is a title that
// Simkl didn't find by imdb — it counts as a failure, and the log says so.
// `qtd` > 0: batch of episodes; 0: whole title (`serie` says which).
static int postarHistorico(const char *corpo, int visto, const char *id, int qtd, int serie) {
  char *r;
  int st = 0, ok;
  const char *nf;
  r = pedir('P', simkl_rota_historico(visto), NULL, corpo, &st);
  ok = st >= 200 && st < 300;
  nf = r ? strstr(r, "\"not_found\"") : NULL;
  if (ok && nf && strstr(nf, "\"ids\"")) ok = 0;
  if (qtd > 0) printf("[simkl] historico %s %d eps de %s", visto ? "add" : "del", qtd, id);
  else printf("[simkl] historico %s %s %s", visto ? "add" : "del", serie ? "serie" : "filme", id);
  printf(" -> %s (HTTP %d)%s\n", ok ? "ok" : "falhou", st,
         nf && strstr(nf, "\"ids\"") ? " [nao encontrado no Simkl]" : "");
  fflush(stdout);
  free(r);
  return ok;
}

int simkl_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  static char corpo[SMK_LOTE_MAX * 20 + 200];
  static pthread_mutex_t travaCorpo = PTHREAD_MUTEX_INITIALIZER;
  int ok;
  if (!simkl_ativo() || !imdb) return 0;
  pthread_mutex_lock(&travaCorpo);
  if (!simkl_corpo_historico_eps(corpo, sizeof corpo, imdb, pares, qtd)) {
    pthread_mutex_unlock(&travaCorpo);
    return 0;
  }
  ok = postarHistorico(corpo, visto, imdb, qtd > SMK_LOTE_MAX ? SMK_LOTE_MAX : qtd, 1);
  pthread_mutex_unlock(&travaCorpo);
  return ok;
}

int simkl_titulo_marcar(const char *imdb, const char *tipo, const int *temporadas,
                        int nt, int visto) {
  char corpo[1200];
  if (!simkl_ativo() || !imdb) return 0;
  if (!simkl_corpo_historico_titulo(corpo, sizeof corpo, imdb, tipo, temporadas, nt, visto)) {
    printf("[simkl] historico %s %s: sem corpo seguro (serie sem temporadas?); nada mandado\n",
           visto ? "add" : "del", imdb);
    fflush(stdout);
    return 0;
  }
  return postarHistorico(corpo, visto, imdb, 0, tipo && !strcmp(tipo, "series"));
}

static void *fioApagar(void *u) {
  long long id = *(long long *)u;
  char caminho[64], *r;
  int st = 0, ok;
  free(u);
  snprintf(caminho, sizeof caminho, "/sync/playback/%lld", id);
  r = pedir('D', caminho, NULL, NULL, &st);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[simkl] playback remover id %lld -> %s (HTTP %d)\n", id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  // ONLY FORGETS THE ID IF THE SERVER ACCEPTED, as in trakt_playback_remover: on a
  // 5xx the second attempt still finds the id.
  if (ok) {
    int i;
    pthread_mutex_lock(&trava);
    for (i = 0; i < nPlay; i++) if (play[i].id == id) { play[i].chave[0] = 0; break; }
    assCw = 0;
    pthread_mutex_unlock(&trava);
  }
  return NULL;
}

int simkl_playback_remover(const char *imdb) {
  long long *id;
  pthread_t t;
  int i;
  if (!simkl_ativo() || !imdb || !imdb[0]) return 0;
  id = (long long *)malloc(sizeof *id);
  if (!id) return 0;
  *id = 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nPlay; i++) if (!strcmp(play[i].chave, imdb)) { *id = play[i].id; break; }
  pthread_mutex_unlock(&trava);
  if (!*id) { free(id); return 0; }   // didn't come from Simkl: nothing to delete there
  if (pthread_create(&t, NULL, fioApagar, id) != 0) { free(id); return 0; }
  pthread_detach(t);
  return 1;
}
