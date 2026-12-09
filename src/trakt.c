#include "trakt.h"
#include "trakt_mapa.h"
#include "vistoep.h"
#include "ajustes.h"
#include "artemetahub.h"
#include "descoberta.h"
#include "jsw.h"
#include "idioma.h"
#include "rede.h"
#include "js.h"
#include "nuvem.h"
#include "cwordem.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

#define CINEMETA "https://v3-cinemeta.strem.io"

static char token[128], cliente[80];
static int  ligado;

// State of the last write started by the menu. A POST's body is not proof of
// success: Trakt also returns a body on 4xx. The consumer uses this state to
// only mirror the local intent after an HTTP 2xx.
enum { TK_OP_NENHUMA, TK_OP_PENDENTE, TK_OP_CONFIRMADA, TK_OP_FALHA };
enum { TK_OP_LISTA = 1, TK_OP_HISTORICO = 2 };
static volatile int listaEstado, historicoEstado;

// Keeps the old contract (IMDb only) without losing the type when the item is
// already in the catalog. The episode suffix remains a fallback for old calls
// made before the catalog was built.
extern const char *cat_tipo_por_imdb(const char *imdb);
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

static const char *tipo_item(const char *tipo, const char *imdb) {
  if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) return "series";
  if (tipo && !strcmp(tipo, "movie")) return "movie";
  return cat_tipo_por_imdb(imdb);
}
static pthread_mutex_t travaLista = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t travaHistorico = PTHREAD_MUTEX_INITIALIZER;

static void estadoEscrever(volatile int *estado, int valor) {
  __atomic_store_n(estado, valor, __ATOMIC_RELEASE);
}

static int estadoLer(const volatile int *estado) {
  return __atomic_load_n(estado, __ATOMIC_ACQUIRE);
}

// Small API internal to the port: the declaration stays in the consumer because
// the historical public contract of trakt_watchlist/trakt_assistido is still
// void.
int trakt_operacao_estado(int tipo) {
  if (tipo == TK_OP_LISTA) return estadoLer(&listaEstado);
  if (tipo == TK_OP_HISTORICO) return estadoLer(&historicoEstado);
  return TK_OP_NENHUMA;
}

int trakt_ativo(void) { return ligado; }

// Defined alongside trakt_social; declared here because trakt_definir calls it.
void trakt_social_reavaliar(void);

// THE CREDENTIAL WAS REFUSED (HTTP 401). The 401 only reached the log — the
// screen kept saying "connected" and the owner only noticed when "Continue
// watching" did not come. The one who warns is the network layer
// (rede_avisar_401), because the 401 can come from any call — continue,
// history, extras. traktauth_passo is the one that acts: it tries to renew
// through the stored refresh and, if the refresh died too, drops the state to
// invalid.
static volatile int credRecusada;
static void avisoHttp401(const char *url) {
  // /oauth/* answers 401 for a bad APPLICATION credential — it is a problem of the
  // package, not of the user's session.
  //
  // .../activities IS ALSO NO PROOF OF ANYTHING. MEASURED on the LG with this
  // TV's good token: friends/activities and following/activities ALWAYS answer
  // 401 (the aggregated feed requires a scope this account does not have), while
  // sync/playback, sync/history and the lists answer 200 with the SAME token.
  // Since this warning fired on them, EVERY startup marked "credential
  // refused", spent the refresh token (which Trakt rotates on every use) and
  // even asked for a rebuild of the home. The honest fallback already exists in
  // socialPorSeguidos.
  if (!strstr(url, "api.trakt.tv") || strstr(url, "/oauth/") ||
      strstr(url, "/activities")) return;
  if (ligado && !estadoLer(&credRecusada)) {
    estadoEscrever(&credRecusada, 1);
    printf("[trakt] HTTP 401: credencial recusada — renovacao pendente\n");
    fflush(stdout);
  }
}
int trakt_recusada(void) { return estadoLer(&credRecusada); }

// The tables of the last read (defined further below, next to whoever fills
// them). The counters are here because trakt_esquecer zeroes them.
static int nUlt, nProxIds, nPlay;

void trakt_esquecer(void) {
  token[0] = 0;
  cliente[0] = 0;
  ligado = 0;
  // AND IT IS WHAT THE LAST READ LEFT BEHIND. Forgetting also applies on a
  // PROFILE SWITCH (traktauth_trocar_perfil), and there the "up next" and the
  // previous profile's playback ids would keep answering
  // trakt_e_a_seguir/trakt_playback_remover for the new profile's cards.
  // Zeroing counters only shortens a sweep that the discovery thread may be
  // doing — it never makes it go past the end.
  nUlt = nProxIds = nPlay = 0;
  estadoEscrever(&credRecusada, 0);
  trakt_social_reavaliar();
  printf("[trakt] credencial esquecida\n");
}

int trakt_credencial_igual(const char *tk, const char *cli) {
  const char *c = (cli && *cli) ? cli : cliente;
  if (!ligado || !tk || !*tk || strlen(tk) >= sizeof token) return 0;
  return !strcmp(token, tk) && !strcmp(cliente, c);
}

int trakt_definir(const char *tk, const char *cli) {
  if (!tk || !*tk) return 0;
  snprintf(token, sizeof token, "%s", tk);
  if (cli && *cli) snprintf(cliente, sizeof cliente, "%s", cli);
  ligado = token[0] && cliente[0];
  // A NEW token clears the refusal mark — it is the same path through which the
  // renewal (traktauth) and the new pairing arrive.
  estadoEscrever(&credRecusada, 0);
  trakt_social_reavaliar();
  rede_avisar_401(avisoHttp401);
  printf("[trakt] credencial da conta: %s\n",
         ligado ? "ativa" : "sem client id do aplicativo (ver tools/env.sh)");
  return ligado;
}


int trakt_cabecalhos(const char **cab, char *aut, size_t nAut,
                     char *chave, size_t nChave) {
  if (!ligado) return 0;
  snprintf(aut, nAut, "Authorization: Bearer %s", token);
  snprintf(chave, nChave, "trakt-api-key: %s", cliente);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;
  return 1;
}

// The APPLICATION's key, wherever it comes from. Two sources and in this order:
// this module's `cliente` (this TV's link, or art/trakt.txt) and, in its
// absence, the key compiled into the package that nuvem.c keeps. The second is
// the one that matters here: it is the only one that exists in someone who never
// linked any account.
static const char *chaveApp(void) {
  if (cliente[0]) return cliente;
  return nuvem_trakt_cliente();
}

int trakt_cabecalhos_publicos(const char **cab, char *chave, size_t nChave) {
  const char *k = chaveApp();
  if (!k || !k[0]) return 0;
  snprintf(chave, nChave, "trakt-api-key: %s", k);
  cab[0] = "trakt-api-version: 2"; cab[1] = chave; cab[2] = NULL;
  return 1;
}

int trakt_carregar(const char *dirArte) {
  char caminho[600], linha[300], *tab;
  FILE *f;
  // A link made on THIS TV (traktauth_carregar, which runs earlier) beats the
  // package file. MEASURED: the development art/trakt.txt, with a token from
  // 08/31 already expired, overwrote the freshly authorized token on every
  // startup and everything Trakt went back to 401 — "I authorized and it still doesn't work".
  if (token[0]) { printf("[trakt] vinculo deste perfil mantido; arquivo do pacote ignorado\n"); return 1; }
  snprintf(caminho, sizeof caminho, "%s/trakt.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[trakt] sem %s\n", caminho); return 0; }
  if (fgets(linha, sizeof linha, f)) {
    char *fim;
    tab = strchr(linha, '\t');
    if (tab) {
      *tab = 0;
      snprintf(cliente, sizeof cliente, "%s", tab + 1);
      fim = cliente + strlen(cliente);
      while (fim > cliente && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    }
    snprintf(token, sizeof token, "%s", linha);
  }
  fclose(f);
  ligado = token[0] && cliente[0];
  // The 401 listener also applies to the PACKAGE credential: this path does
  // not go through trakt_definir, and without the registration the dead
  // session from the file stayed invisible — exactly the case the owner reported.
  rede_avisar_401(avisoHttp401);
  printf("[trakt] %s\n", ligado ? "credencial carregada" : "credencial incompleta");
  return ligado;
}


// THE FIRST URL OF AN IMAGE LIST from Trakt's "images" block.
//
// `?extended=full` already returns, inside each movie/show, an object like this:
//   "images":{"logo":["media.trakt.tv/.../x.png.webp"],"fanart":[...],
//             "poster":[...],"thumb":[],"banner":[],"clearart":[]}
// MEASURED on the LG: the 39 items of /sync/playback brought poster and fanart,
// 37 brought logo. Each of those artworks cost a GET to Cinemeta that now
// no longer needs to happen.
//
// js_texto won't do: the value is an ARRAY of strings, not a string. The URLs
// come WITHOUT a scheme ("media.trakt.tv/..."), so https:// is glued on here.
static int imagemTrakt(const char *bloco, const char *fim, const char *chave,
                       char *dst, size_t n) {
  char alvo[24];
  const char *img, *p, *ini;
  size_t L;
  if (!bloco || !dst || !n) return 0;
  img = strstr(bloco, "\"images\"");
  if (!img || (fim && img >= fim)) return 0;
  snprintf(alvo, sizeof alvo, "\"%s\"", chave);
  p = strstr(img, alvo);
  if (!p || (fim && p >= fim)) return 0;
  p = strchr(p + strlen(alvo), '[');
  if (!p) return 0;
  // An EMPTY list ("thumb":[]) is not artwork: don't invent one.
  while (*++p && (unsigned char)*p <= ' ') { }
  if (*p != '"') return 0;
  ini = ++p;
  while (*p && *p != '"') p++;
  L = (size_t)(p - ini);
  if (!L || L + 9 >= n) return 0;
  if (!strncmp(ini, "http", 4)) snprintf(dst, n, "%.*s", (int)L, ini);
  else                          snprintf(dst, n, "https://%.*s", (int)L, ini);
  return 1;
}

// WHAT TRAKT ITSELF ALREADY SENT, used instead of downgraded.
// Fills in artwork, synopsis and the caption (year/duration/minutes left) from
// the movie/show block of `?extended=full`. Whoever leaves here with poster,
// backdrop and synopsis doesn't go back to Cinemeta — see the guard in trakt_enfeitar_lote.
static void doBlocoTrakt(CatItem *d, const char *bloco, const char *fim,
                         const char *tipo) {
  int minutos, ano;
  if (!bloco) return;
  // The extended=full playback already brings the movie/show's ids.tmdb. Keeping
  // the id avoids an /find-by-IMDb lookup when the Home asks for the localized title.
  { const char *ids = strstr(bloco, "\"ids\"");
    if (ids && (!fim || ids < fim)) {
      const char *obj = strchr(ids, '{');
      if (obj && (!fim || obj < fim))
        d->tmdb = (long)js_num(obj, js_fim(obj), "tmdb", 0);
    } }
  imagemTrakt(bloco, fim, "poster", d->poster, sizeof d->poster);
  imagemTrakt(bloco, fim, "fanart", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  imagemTrakt(bloco, fim, "logo",   d->logo,     sizeof d->logo);
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->sinopse[0]) js_texto(bloco, fim, "overview", d->sinopse, sizeof d->sinopse);
  minutos = (int)js_num(bloco, fim, "runtime", 0.0);
  ano     = (int)js_num(bloco, fim, "year", 0.0);
  if (ano > 0 || minutos > 0) {
    char a[16] = "", r[16] = "";
    if (ano > 0)     snprintf(a, sizeof a, "%d", ano);
    if (minutos > 0) snprintf(r, sizeof r, "%d min", minutos);
    snprintf(d->meta, sizeof d->meta, "%s%s%s", a,
             (a[0] && r[0]) ? "  \xc2\xb7  " : "", r);
  }
  // Same logic as enfeitar: the percentage is from Trakt, the duration from here.
  if (minutos > 0) {
    if (d->progresso > 0 && d->progresso < 100)
      d->restanteMin = minutos - (minutos * d->progresso) / 100;
    else if (d->progresso == 0)
      d->restanteMin = minutos;
  }
  // THE TYPE LABEL GOES THROUGH THE TABLE. This field goes straight to the screen (the
  // "Programa de TV · 2025 · 51 min" line of the highlight), and once composed it never
  // matches a key — the same reason already written in contalib.c, which
  // fixed half of it. With the app in English the line came out in Portuguese.
  snprintf(d->genero, sizeof d->genero, "%s",
           i18n((tipo && !strcmp(tipo, "series")) ? "Programa de TV" : "Filme"));
  if (!d->classificacao[0]) snprintf(d->classificacao, sizeof d->classificacao, "14");
}

// Artwork and synopsis by IMDb id. Trakt only returns identifiers and
// progress; the one with images is Cinemeta, which is the same index the
// addons use — so what shows on screen is what can be requested from a source.
// THE LAST WATCHED EPISODE OF EACH SERIES, from the history (issue #66).
//
// /sync/playback only brings what is PAUSED midway. Someone who watches an
// episode to the end and stops there has no playback record — and the series
// vanished from "Continuar assistindo" until the next episode was started somewhere.
// That is the "missing shows" from the report. The history (/sync/history, which this cycle
// already downloads to mark watched) says which was the last episode watched of each
// series; the next one after it is the "up next". Side table rather than a field in
// CatItem, for the reason stated in `play[]`: sizeof(CatItem) is the disk
// cache header.
#define TK_ULT_MAX 64
typedef struct { char imdb[24]; int temporada, episodio; long long quandoMs; } TkUltimo;
static TkUltimo ult[TK_ULT_MAX];   // nUlt: ver trakt_esquecer
// The ids ("tt:S:E") of the "up next" items in this round, so enfeitar() knows
// it must CHECK that the episode exists before publishing.
static char proxIds[TK_ULT_MAX][32];   // nProxIds: ver trakt_esquecer
static int ehProximo(const char *id) {
  int i;
  for (i = 0; i < nProxIds; i++) if (!strcmp(proxIds[i], id)) return 1;
  return 0;
}
int trakt_e_a_seguir(const char *id) { return id && ehProximo(id); }

// MOVIES WATCHED TO THE END, from the same history read (most recent first).
// A paused movie that was later finished somewhere else can keep its
// /sync/playback record; the official app hides it (suppressKnownWatchedPlayback).
#define TK_FILMES_MAX 4000
static struct { char imdb[24]; long long quandoMs; } filmesVistos[TK_FILMES_MAX];
static int nFilmesVistos;
static long long filmeVistoEm(const char *imdb) {
  for (int i = 0; i < nFilmesVistos; i++)
    if (!strcmp(filmesVistos[i].imdb, imdb)) return filmesVistos[i].quandoMs;
  return 0;
}

// SHOWS DROPPED ON TRAKT (users/hidden/dropped): the official app keeps them
// out of Continue watching, paused episode or "up next".
#define TK_LARGADAS_MAX 512
static char largadas[TK_LARGADAS_MAX][24];
static int nLargadas;
static void carregarLargadas(const char *const *cab) {
  char *corpo = rede_baixar_com("https://api.trakt.tv/users/hidden/dropped?type=show&limit=1000", 15, cab);
  const char *p;
  nLargadas = 0;
  if (!corpo) return;
  p = strchr(corpo, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && nLargadas < TK_LARGADAS_MAX) {
    const char *f, *sh;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    sh = strstr(p, "\"show\"");
    if (sh && sh < f) {
      char id[24] = "";
      js_texto(sh, js_fim(strchr(sh, '{')), "imdb", id, sizeof id);
      if (id[0]) snprintf(largadas[nLargadas++], sizeof largadas[0], "%s", id);
    }
    p = js_prox(f);
  }
  free(corpo);
}
static int largada(const char *imdb) {
  for (int i = 0; i < nLargadas; i++) if (!strcmp(largadas[i], imdb)) return 1;
  return 0;
}
// Does the episode exist in Cinemeta's meta? The ids in videos[] are "tt:S:E".
static int episodioExiste(const char *corpo, const char *serie, int t, int e) {
  char chave[48];
  snprintf(chave, sizeof chave, "\"id\":\"%s:%d:%d\"", serie, t, e);
  return strstr(corpo, chave) != NULL;
}

static int enfeitar(CatItem *d, const char *tipo) {
  char url[300], *corpo;
  char serie[24];
  const char *dp;
  int precisaCinemeta;
  // Artwork FIRST, without network: same URL that trakt_lista already builds. Before, each
  // history/local item did a GET to Cinemeta just to read poster/logo —
  // measured 2.1 s on the Mac with parallelism, and worse: if Cinemeta failed the
  // item VANISHED from the row (compaction). Metahub is deterministic by tt.
  arte_metahub_preencher(d);
  snprintf(serie, sizeof serie, "%s", d->imdb);
  dp = strchr(serie, ':');
  if (dp) *(char *)dp = 0;
  // Cinemeta only for what metahub doesn't have: validate "up next", synopsis,
  // runtime/meta and rating. Artwork is already there; a failure here does NOT erase the item.
  precisaCinemeta = ehProximo(d->imdb) || !d->sinopse[0] ||
                    !d->meta[0] || d->nota <= 0;
  if (!precisaCinemeta)
    return d->poster[0] != 0;

  snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, tipo, serie);
  // 8 s and not 20: up to eight of these in parallel before the first row.
  // Measured on the Mac: 2.1 s in the good case; with one slow item it was 20 empty seconds.
  corpo = rede_baixar(url, 8);
  if (!corpo) {
    // "Up next" without meta: can't confirm the episode exists.
    if (ehProximo(d->imdb)) return 0;
    return d->poster[0] != 0;
  }
  // "UP NEXT" ONLY ENTERS IF THE EPISODE EXISTS. After the last one of the season the
  // next is the first of the following; after the last of the series there is no
  // next, and the series doesn't enter — it's not "continue", it's "finished".
  if (ehProximo(d->imdb)) {
    if (!episodioExiste(corpo, serie, d->temporada, d->episodio)) {
      if (episodioExiste(corpo, serie, d->temporada + 1, 1)) {
        d->temporada++; d->episodio = 1;
        snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", serie, d->temporada, d->episodio);
      } else { free(corpo); return 0; }
    }
    // The episode name, for the card caption.
    { char chave[48]; const char *v;
      snprintf(chave, sizeof chave, "\"id\":\"%s:%d:%d\"", serie, d->temporada, d->episodio);
      v = strstr(corpo, chave);
      if (v) { const char *ini = v; while (ini > corpo && *ini != '{') ini--;
               js_texto(ini, js_fim(ini), "name", d->nomeEpisodio, sizeof d->nomeEpisodio); } }
  }
  // THE AIR DATE OF THE "UP NEXT" EPISODE (issue #127), from the same videos[]
  // that just confirmed it exists. It separates what has already aired
  // from what is still to come — the Continue watching ordering (cwordem.h) puts
  // the future ones at the end or in a row of their own. It applies to Simkl too: its
  // batch passes through here (simkl_continuar -> trakt_enfeitar_lote). An episode without
  // `released` has no date, and no date counts as aired, as on the web.
  if (d->progresso == 0 && d->temporada > 0 && d->episodio > 0 && !strcmp(tipo, "series")) {
    char chave[48], quando[40] = "";
    const char *v;
    snprintf(chave, sizeof chave, "\"id\":\"%s:%d:%d\"", serie, d->temporada, d->episodio);
    v = strstr(corpo, chave);
    if (v) {
      const char *ini = v;
      long long ms;
      while (ini > corpo && *ini != '{') ini--;
      if (!js_texto(ini, js_fim(ini), "released", quando, sizeof quando))
        js_texto(ini, js_fim(ini), "firstAired", quando, sizeof quando);
      ms = js_ms_iso(quando);
      cwo_marcar_estreia(d->imdb, ms > 0 ? ms : CWO_SEM_DATA);
      if (ms <= 0)
        printf("[trakt] estreia: %s sem released/firstAired no Cinemeta (\"%s\")\n",
               d->imdb, quando);
    } else {
      printf("[trakt] estreia: %s fora do videos[] do Cinemeta; sem data\n", d->imdb);
    }
  }
  // Only fills gaps: don't swap metahub for empty if Cinemeta omits it.
  if (!d->poster[0])   js_texto(corpo, NULL, "poster", d->poster, sizeof d->poster);
  if (!d->backdrop[0]) js_texto(corpo, NULL, "background", d->backdrop, sizeof d->backdrop);
  if (!d->logo[0])     js_texto(corpo, NULL, "logo", d->logo, sizeof d->logo);
  // Continue watching WITHOUT artwork: ids without "tt" (or metahub without the title).
  // With `tmdb_enrich_continue_watching`, TMDB fills it in. With tt, metahub
  // already filled it; this block almost never runs anymore on the hot path.
  if (ajustes_tmdb_cw() && (!d->backdrop[0] || !d->poster[0])) {
    const char *chave = desc_chave_tmdb();
    if (chave[0]) {
      char *c2;
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", serie, chave);
      c2 = rede_baixar(url, 8);
      if (c2) {
        long idT = 0;
        const char *p = js_array(c2, NULL,
                      !strcmp(tipo, "series") ? "tv_results" : "movie_results");
        if (p) idT = (long)js_num(p, js_fim(p), "id", 0.0);
        free(c2);
        if (idT > 0) {
          snprintf(url, sizeof url,
                   "https://api.themoviedb.org/3/%s/%ld?api_key=%s&language=%s",
                   !strcmp(tipo, "series") ? "tv" : "movie", idT, chave,
                   desc_tmdb_idioma());
          c2 = rede_baixar(url, 8);
          if (c2) {
            char pp[160] = "";
            if (!d->backdrop[0] &&
                js_texto(c2, NULL, "backdrop_path", pp, sizeof pp) &&
                pp[0] == '/')
              // w1280 as in the rest of the app: w780 stretched to the hero of
              // 1421 (or 1920 in full screen) came out blurry — #54.
              snprintf(d->backdrop, sizeof d->backdrop,
                       "https://image.tmdb.org/t/p/w1280%s", pp);
            pp[0] = 0;
            if (!d->poster[0] &&
                js_texto(c2, NULL, "poster_path", pp, sizeof pp) &&
                pp[0] == '/')
              snprintf(d->poster, sizeof d->poster,
                       "https://image.tmdb.org/t/p/w342%s", pp);
            free(c2);
          }
        }
      }
    }
  }
  if (!d->titulo[0]) js_texto(corpo, NULL, "name", d->titulo, sizeof d->titulo);
  if (!d->sinopse[0]) js_texto(corpo, NULL, "description", d->sinopse, sizeof d->sinopse);
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->meta[0] || d->restanteMin <= 0) {
    char r[24] = "", ano[24] = "";
    js_texto(corpo, NULL, "runtime", r, sizeof r);
    js_texto(corpo, NULL, "releaseInfo", ano, sizeof ano);
    { char *tr = strstr(ano, "\xe2\x80\x93"); if (tr) *tr = 0; }
    if (!d->meta[0])
      snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", ano,
               (ano[0] && r[0]) ? "  \xc2\xb7  " : "", r);
    // Minutes left: Trakt gives the %, Cinemeta the duration.
    if (d->restanteMin <= 0) {
      if (d->progresso > 0 && d->progresso < 100) {
        int total = atoi(r);
        if (total > 0) d->restanteMin = total - (total * d->progresso) / 100;
      } else if (d->progresso == 0) {
        d->restanteMin = atoi(r);
      }
    }
  }
  if (!d->genero[0])
    snprintf(d->genero, sizeof d->genero, "%s",
             i18n(strcmp(tipo, "series") ? "Filme" : "Programa de TV"));
  // THE RATING COMES FROM THE ROOT: in a series the meta has videos[] below, but imdbRating
  // only exists on the outer object (same field as the catalog). x10, issue #87.
  if (d->nota <= 0) {
    double nota = js_num(corpo, NULL, "imdbRating", 0.0);
    if (nota > 0.0) {
      int n10 = (int)(nota * 10.0 + 0.5);
      if (n10 > 99) n10 /= 10;
      d->nota = n10;
    }
  }
  free(corpo);
  return d->poster[0] != 0;
}

// ENFEITAR IN PARALLEL.
//
// Artwork comes from metahub (no GET). Cinemeta only comes in when synopsis/
// runtime/rating is missing or to validate "up next". Up to 8 GETs in parallel in the
// worst case; whatever already came from Trakt `extended=full` skips everything.
//
// Each `enfeitar` only writes to its own CatItem and doesn't touch shared
// state, so the parallelization is straightforward. The history order is
// preserved because each thread writes to the position that was already its own.
#define TK_FIOS 3

typedef struct { CatItem *d; char tipo[8]; int ok; } TarefaEnf;
static TarefaEnf *enfTarefas;
static int enfN, enfProx;
static pthread_mutex_t enfTrava = PTHREAD_MUTEX_INITIALIZER;

static void *fioEnfeitar(void *u) {
  (void)u;
  for (;;) {
    int meu;
    pthread_mutex_lock(&enfTrava);
    if (enfProx >= enfN) { pthread_mutex_unlock(&enfTrava); return NULL; }
    meu = enfProx++;
    pthread_mutex_unlock(&enfTrava);
    { CatItem *d = enfTarefas[meu].d;
      // Ready = artwork + synopsis. Artwork only (metahub) may still want
      // Cinemeta for text; `ok` 1 survives compaction.
      if (d->poster[0] && d->backdrop[0] && d->sinopse[0]) enfTarefas[meu].ok = 1;
      else enfTarefas[meu].ok = enfeitar(d, enfTarefas[meu].tipo); }
  }
}

// ENFEITAR the n items in TK_FIOS threads, and only then compact. Compacts whoever
// is left without a poster (id without tt / without metahub) or an "up next" whose episode
// Cinemeta doesn't confirm — it NO LONGER compacts for a generic Cinemeta failure:
// the artwork already came from metahub.
//
// Public because the "Continuar assistindo" row built from LOCAL progress
// (descoberta.c, without Trakt) needs exactly the same decoration: it has imdb,
// type and percentage, and lacks artwork, synopsis and remaining minutes.
int trakt_enfeitar_lote(CatItem *saida, int n) {
  int jaFeitos = 0, q0;
  if (n <= 0) return 0;
  // WHOEVER ALREADY HAS EVERYTHING DOESN'T GO BACK TO THE NETWORK. The item coming from Trakt with
  // `?extended=full` arrives with artwork and synopsis (see doBlocoTrakt); the item from
  // LOCAL progress arrives zeroed — metahub covers the artwork without Cinemeta, and
  // Cinemeta is only tried for text. Guard by CONTENT, not by origin.
  for (q0 = 0; q0 < n; q0++)
    if (saida[q0].poster[0] && saida[q0].backdrop[0] && saida[q0].sinopse[0])
      jaFeitos++;
  if (jaFeitos) { printf("[trakt] enfeite: %d de %d ja vieram prontos\n", jaFeitos, n);
                  fflush(stdout); }
  if (jaFeitos == n) return n;
  enfTarefas = calloc((size_t)n, sizeof(TarefaEnf));
  if (enfTarefas) {
    pthread_t fios[TK_FIOS];
    int criados = 0, q, r, w;
    for (q = 0; q < n; q++) {
      enfTarefas[q].d = &saida[q];
      snprintf(enfTarefas[q].tipo, sizeof enfTarefas[q].tipo, "%s", saida[q].tipo);
    }
    enfN = n; enfProx = 0;
    for (q = 0; q < TK_FIOS; q++)
      if (pthread_create(&fios[criados], NULL, fioEnfeitar, NULL) == 0) criados++;
    if (!criados) fioEnfeitar(NULL);      // without threads: in a series, same result
    for (q = 0; q < criados; q++) pthread_join(fios[q], NULL);

    for (r = 0, w = 0; r < n; r++)
      if (enfTarefas[r].ok) { if (w != r) saida[w] = saida[r]; w++; }
    n = w;
    free(enfTarefas); enfTarefas = NULL; enfN = 0;
  } else {
    // No memory for the queue: in a series, on the thread itself.
    int r, w;
    for (r = 0, w = 0; r < n; r++)
      if ((saida[r].poster[0] && saida[r].backdrop[0] && saida[r].sinopse[0]) ||
          enfeitar(&saida[r], saida[r].tipo)) { if (w != r) saida[w] = saida[r]; w++; }
    n = w;
  }
  return n;
}

// THE IDS OF THE PLAYBACK RECORDS from the last read, so they can be DELETED.
// Filled in trakt_continuar; consumed by trakt_playback_remover. It holds the
// same amount the row shows, with room to spare.
#define TK_PLAY_MAX 64
static struct { char chave[28]; long long id; } play[TK_PLAY_MAX];   // nPlay: ver trakt_esquecer

// Removes the item from Trakt's resume bar. `imdb` is the COMPOSITE key, the
// same way trakt_continuar built it ("tt123:2:8" for a series, "tt123" for a
// movie) — which is exactly what CatItem.imdb carries in a row item.
//
// Returns 0 when there is nothing to delete: Trakt disabled, or unknown id
// because the row came from the ACCOUNT's progress and not from Trakt. It is not an error; the
// caller has its own removal to do anyway.
int trakt_playback_remover(const char *imdb) {
  const char *cab[4];
  char aut[200], chaveCab[140], url[96];
  char *r;
  int i, st = 0, ok;
  long long id = 0;
  if (!ligado || !imdb || !imdb[0]) return 0;
  for (i = 0; i < nPlay; i++)
    if (!strcmp(play[i].chave, imdb)) { id = play[i].id; break; }
  if (!id) {
    printf("[trakt] playback: sem id para %s (nao veio do Trakt)\n", imdb);
    fflush(stdout);
    return 0;
  }
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chaveCab, sizeof chaveCab, "trakt-api-key: %s", cliente);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = chaveCab;
  cab[3] = NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/playback/%lld", id);
  r = rede_apagar(url, 20, cab, &st);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[trakt] playback remover %s (id %lld) -> %s (HTTP %d)\n",
         imdb, id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  // ONLY FORGET THE ID IF THE SERVER ACCEPTED. Deleting the table row on a 5xx
  // would make the second attempt say "no id" and the person could never again
  // remove that item without reopening the app.
  if (ok)
    for (i = 0; i < nPlay; i++)
      if (!strcmp(play[i].chave, imdb)) { play[i].chave[0] = 0; break; }
  return ok;
}

// MARKS OR UNMARKS A BATCH OF EPISODES ON TRAKT.
//
// One POST, not one per episode: /sync/history and /sync/history/remove accept
// shows[{ids:{imdb}, seasons:[{number, episodes:[{number}]}]}], and it is this shape
// that makes "up to here" and "the whole season" a single request. Marking 20
// episodes one by one would be 20 round trips and 20 chances of ending halfway.
//
// SYNCHRONOUS, on the caller's thread. The screen already applied the local effect before
// getting here (vistoep_marcar_lote), so what is awaited here is the
// confirmation, not the drawing. Whoever calls from the drawing thread must hand it off to
// its own thread — today the only caller comes from episodios.c via app.c.
//
// The batch arrives ORDERED by season, but that isn't assumed: the loop groups
// by looking up each season once, which for the few episodes of one gesture
// costs less than sorting.
int trakt_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd,
                           int visto) {
  const char *cab[4];
  char aut[200], chaveCab[140], id[24], url[64];
  Jsw w;
  char *r;
  int i, j, st = 0, ok;
  // 256 and not 64: the season batch now comes from the catalog too (visto.c),
  // and an anime season exceeds 64 — with 64 the rest was silently cut off.
  char feita[256];
  if (!ligado || !imdb || imdb[0] != 't' || !pares || qtd < 1) return 0;
  if (qtd > (int)sizeof feita) qtd = (int)sizeof feita;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  if (!id[0]) return 0;
  memset(feita, 0, sizeof feita);
  // Episode screens use the addon's numbering; Trakt's may differ (anime).
  VistoPar mapeados[256];
  for (i = 0; i < qtd; i++) {
    mapeados[i] = pares[i];
    int ms, me;
    if (trakt_mapa_para_trakt(id, pares[i].temporada, pares[i].episodio, &ms, &me)) {
      mapeados[i].temporada = ms; mapeados[i].episodio = me;
    }
  }
  pares = mapeados;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_chave(&w, "shows");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_chave(&w, "ids");
  jsw_obj_ini(&w);
  jsw_cs(&w, "imdb", id);
  jsw_obj_fim(&w);
  jsw_chave(&w, "seasons");
  jsw_arr_ini(&w);
  for (i = 0; i < qtd; i++) {
    if (feita[i]) continue;
    jsw_obj_ini(&w);
    jsw_ci(&w, "number", pares[i].temporada);
    jsw_chave(&w, "episodes");
    jsw_arr_ini(&w);
    for (j = i; j < qtd; j++) {
      if (feita[j] || pares[j].temporada != pares[i].temporada) continue;
      feita[j] = 1;
      jsw_obj_ini(&w);
      jsw_ci(&w, "number", pares[j].episodio);
      jsw_obj_fim(&w);
    }
    jsw_arr_fim(&w);
    jsw_obj_fim(&w);
  }
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);

  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chaveCab, sizeof chaveCab, "trakt-api-key: %s", cliente);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = chaveCab;
  cab[3] = NULL;
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s",
           visto ? "" : "/remove");
  r = rede_postar_st(url, 20, cab, jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[trakt] %s %d episodios de %s -> %s (HTTP %d)\n",
         visto ? "marcar" : "desmarcar", qtd, id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  return ok;
}

// The resume bar comes from /sync/playback and doesn't say whether the title was
// marked as watched. We query the real history once in the same discovery
// cycle so the modal doesn't treat high progress as proof of having watched.
// For series, records with `episode` are deliberately ignored: having
// watched one episode doesn't mean the whole series was marked as watched.
static void carregarHistoricoReal(const char *const *cab) {
  // 300 entries without extended=full: only ids, season/number and watched_at
  // are read here, and the official app looks at up to 300 recent shows.
  char *corpo = rede_baixar_com("https://api.trakt.tv/sync/history?limit=300", 25, cab);
  const char *p;
  nUlt = 0;
  nFilmesVistos = 0;
  if (!corpo) return;
  p = strchr(corpo, '[');
  p = p ? p + 1 : NULL;
  while (p && *p) {
    const char *f, *obj;
    char id[24] = "";
    const char *tipo = NULL;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    { const char *ep = strstr(p, "\"episode\"");
      if (ep && ep < f) {
        // EPISODE: doesn't mark the series as watched (see above), but notes the
        // last watched of each series. The history comes from most recent to
        // oldest, so the first occurrence of each series is the last.
        const char *sh = strstr(p, "\"show\"");
        char id[24] = "";
        if (sh && sh < f) js_texto(sh, js_fim(strchr(sh, '{')), "imdb", id, sizeof id);
        if (id[0] && nUlt < TK_ULT_MAX) {
          int k, ja = 0;
          for (k = 0; k < nUlt; k++) if (!strcmp(ult[k].imdb, id)) { ja = 1; break; }
          if (!ja) {
            const char *fe = js_fim(strchr(ep, '{'));
            char quando[40] = "";
            snprintf(ult[nUlt].imdb, sizeof ult[nUlt].imdb, "%s", id);
            ult[nUlt].temporada = (int)js_num(ep, fe, "season", 0);
            ult[nUlt].episodio  = (int)js_num(ep, fe, "number", 0);
            js_texto(p, f, "watched_at", quando, sizeof quando);
            ult[nUlt].quandoMs = quando[0] ? js_ms_iso(quando) : 0;
            nUlt++;
          }
        }
        p = js_prox(f);
        continue;
      } }
    obj = strstr(p, "\"movie\"");
    if (obj && obj < f) tipo = "movie";
    else {
      obj = strstr(p, "\"show\"");
      if (obj && obj < f) tipo = "series";
    }
    if (obj && tipo) {
      const char *fo = js_fim(strchr(obj, '{'));
      js_texto(obj, fo, "imdb", id, sizeof id);
      if (id[0]) cat_historico_definir_id(id, tipo, 1);
      if (id[0] && !strcmp(tipo, "movie") && nFilmesVistos < TK_FILMES_MAX) {
        char quando[40] = "";
        js_texto(p, f, "watched_at", quando, sizeof quando);
        snprintf(filmesVistos[nFilmesVistos].imdb, sizeof filmesVistos[0].imdb, "%s", id);
        filmesVistos[nFilmesVistos].quandoMs = quando[0] ? js_ms_iso(quando) : 0;
        nFilmesVistos++;
      }
    }
    p = js_prox(f);
  }
  free(corpo);
}

// CONTINUE WATCHING FROM TRAKT, computed the way Trakt computes its own "Up next".
//
// Roro's report (06/12): the row showed The Sopranos S06E10 for a show marked
// watched to the end, and missed JoJo S06E02, Dan Da Dan S01E13, Re:Zero S01E51
// and Edgerunners S02E01. Three causes in the previous version:
// - "up next" came from /sync/history?limit=300. A binge (or "mark season as
//   watched", hundreds of entries with the same watched_at) fills 300 entries
//   in days, so older shows never became candidates, and for a show marked
//   watched in one go the "last" episode was whichever came first among equal
//   timestamps (S06E09 -> "next" S06E10);
// - the next episode was last + 1 checked against the addon's episode list,
//   whose numbering is not Trakt's for anime (Trakt has Re:Zero S01E51, the
//   addon has season 3), so those cards were dropped as "nonexistent";
// - a 60-day window, which Trakt's own Up next doesn't have.
// Now: /sync/watched/shows (one entry per show, all of them) gives the
// candidates by last_watched_at, and /shows/<id>/progress/watched gives, per
// show, Trakt's own next_episode, completion and per-episode state. A show with
// no next_episode is finished (or waiting for new episodes) and stays out;
// dropped shows (users/hidden/dropped) too. Paused records come from
// /sync/playback and are dropped when Trakt says that episode/movie was watched
// after the pause.
#define TK_CANDIDATAS 48        // progress lookups per refresh (cached below)
#define TK_PLAYBACK_DIAS 365    // a paused record older than this is abandoned

typedef struct {
  long long traktId, vistoMs;    // vistoMs = show's last_watched_at (cache key)
  char imdb[24];
  char *corpo;                   // /progress/watched body, NULL if it failed
} TkProgresso;
#define TK_PROG_CACHE 160
static TkProgresso progCache[TK_PROG_CACHE];
static int nProgCache;
static pthread_mutex_t progTrava = PTHREAD_MUTEX_INITIALIZER;

static const char *progressoEmCache(long long traktId, long long vistoMs) {
  const char *r = NULL;
  pthread_mutex_lock(&progTrava);
  for (int i = 0; i < nProgCache; i++)
    if (progCache[i].traktId == traktId && progCache[i].vistoMs == vistoMs) { r = progCache[i].corpo; break; }
  pthread_mutex_unlock(&progTrava);
  return r;
}
static const char *guardarProgresso(long long traktId, long long vistoMs, const char *imdb, char *corpo) {
  pthread_mutex_lock(&progTrava);
  int i;
  for (i = 0; i < nProgCache; i++) if (progCache[i].traktId == traktId) break;
  if (i == nProgCache) {
    if (nProgCache < TK_PROG_CACHE) nProgCache++;
    else { i = 0; for (int k = 1; k < nProgCache; k++) if (progCache[k].vistoMs < progCache[i].vistoMs) i = k; }
  }
  // The old body is not freed: another thread may still hold a pointer to it
  // from progressoEmCache. A few KB per replaced show per session.
  progCache[i].traktId = traktId; progCache[i].vistoMs = vistoMs;
  snprintf(progCache[i].imdb, sizeof progCache[i].imdb, "%s", imdb);
  progCache[i].corpo = corpo;
  pthread_mutex_unlock(&progTrava);
  return corpo;
}

typedef struct { char imdb[24]; long long traktId, vistoMs; const char *corpo; } TkCandidata;
typedef struct { TkCandidata *v; int n, prox; const char *const *cab; pthread_mutex_t mu; } TkLote;
static void *buscarProgressos(void *arg) {
  TkLote *l = arg;
  for (;;) {
    pthread_mutex_lock(&l->mu); int i = l->prox++; pthread_mutex_unlock(&l->mu);
    if (i >= l->n) break;
    TkCandidata *c = &l->v[i];
    c->corpo = progressoEmCache(c->traktId, c->vistoMs);
    if (c->corpo) continue;
    char url[200];
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/progress/watched?hidden=false&specials=false&count_specials=false", c->traktId);
    char *b = rede_baixar_com(url, 15, l->cab);
    if (b) c->corpo = guardarProgresso(c->traktId, c->vistoMs, c->imdb, b);
  }
  return NULL;
}

// When S<s>E<e> was last watched, per a /progress/watched body (0 = not
// completed). Per EPISODE, not the show's last_watched_at: on a rewatch the
// show was just watched (S5E20) while the paused S5E21 was completed years
// ago, and comparing with the show dropped the pause Trakt itself lists first.
static long long tkEpisodioVistoEm(const char *corpo, int s, int e) {
  const char *fim = js_fim(corpo);
  for (const char *sp = js_array(corpo, fim, "seasons"); sp; sp = js_prox(js_fim(sp))) {
    const char *sf = js_fim(sp);
    if ((int)js_num(sp, sf, "number", -1) != s) continue;
    for (const char *ep = js_array(sp, sf, "episodes"); ep; ep = js_prox(js_fim(ep))) {
      const char *ef = js_fim(ep);
      if ((int)js_num(ep, ef, "number", -1) != e) continue;
      char v[8] = "", q[40] = "";
      if (!js_bruto(ep, ef, "completed", v, sizeof v) || strcmp(v, "true")) return 0;
      js_texto(ep, ef, "last_watched_at", q, sizeof q);
      return q[0] ? js_ms_iso(q) : 1;
    }
  }
  return 0;
}
// Trakt's next_episode: 1 and S/E/title when there is one.
static int tkProximo(const char *corpo, int *s, int *e, char *titulo, size_t cap) {
  const char *fim = js_fim(corpo);
  char bruto[16] = "";
  const char *k = strstr(corpo, "\"next_episode\"");
  if (!k || k > fim) return 0;
  if (js_bruto(corpo, fim, "next_episode", bruto, sizeof bruto) && !strcmp(bruto, "null")) return 0;
  const char *o = strchr(k, '{');
  if (!o || o > fim) return 0;
  const char *of = js_fim(o);
  *s = (int)js_num(o, of, "season", -1);
  *e = (int)js_num(o, of, "number", -1);
  if (titulo && cap) { titulo[0] = 0; js_texto(o, of, "title", titulo, cap); }
  return *s >= 0 && *e > 0;
}

// EVERY PAGE OF A PAGINATED LIST, as one JSON array.
//
// Since July 2026 Trakt paginates /sync/watched/{movies,shows}: a request
// without `page` gets page 1 with at most 100 items (trakt-api discussion
// #775). Every read here was a single request, so only the 100 most recent
// titles ever arrived: Roro's Godfather, Pulp Fiction, Return of the King and
// Breaking Bad never got a watched check (2026-12-09).
//
// Stops on a short or empty page, and also when a page repeats the previous
// one: Trakt answers an out-of-range page with the same data, and a server
// that ignores `page` would loop forever. `limite` is the page size asked
// (Trakt caps it: 250, or 100 with extended=progress).
char *trakt_baixar_paginas(const char *base, int limite, const char *const *cab) {
  size_t cap = 1 << 16, n = 0;
  char *tudo = malloc(cap), primeiroAnt[160] = "";
  int pagina, ok = 0;
  if (!tudo) return NULL;
  tudo[n++] = '[';
  for (pagina = 1; pagina <= 400; pagina++) {
    char url[600];
    snprintf(url, sizeof url, "%s%spage=%d&limit=%d", base, strchr(base, '?') ? "&" : "?",
             pagina, limite);
    char *b = rede_baixar_com(url, 30, cab);
    if (!b) break;
    const char *p = js_raiz_array(b);
    if (!p) { ok = 1; free(b); break; }            // [] or not an array: done
    // The first element's text identifies the page (cheap repeat check).
    const char *f1 = js_fim(p);
    char primeiro[160] = "";
    if (f1) { size_t k = (size_t)(f1 - p);   /* js_fim points PAST the '}' */
              if (k >= sizeof primeiro) k = sizeof primeiro - 1;
              memcpy(primeiro, p, k); primeiro[k] = 0; }
    if (pagina > 1 && !strcmp(primeiro, primeiroAnt)) { ok = 1; free(b); break; }
    snprintf(primeiroAnt, sizeof primeiroAnt, "%s", primeiro);
    int itens = 0;
    const char *ultimo = p;
    for (const char *q = p; q; q = js_prox(js_fim(q))) { itens++; ultimo = q; }
    const char *fim = js_fim(ultimo);
    if (!fim) { free(b); break; }
    size_t len = (size_t)(fim - p);            // js_fim points past the last '}'
    if (n + len + 4 > cap) {
      while (n + len + 4 > cap) cap *= 2;
      char *x = realloc(tudo, cap);
      if (!x) { free(b); break; }
      tudo = x;
    }
    if (n > 1) tudo[n++] = ',';
    memcpy(tudo + n, p, len); n += len;
    free(b);
    ok = 1;
    if (itens < limite) break;                     // short page: the last one
  }
  if (!ok) { free(tudo); return NULL; }
  tudo[n++] = ']';
  tudo[n] = 0;
  return tudo;
}

// /sync/watched/shows: every watched show, one entry each.
static int tkCandidatas(const char *const *cab, TkCandidata *v, int max) {
  char *corpo = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/shows", 250, cab);
  int n = 0;
  if (!corpo) return -1;
  for (const char *p = js_raiz_array(corpo); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *sh = strstr(p, "\"show\"");
    char quando[40] = "";
    TkCandidata c; memset(&c, 0, sizeof c);
    if (!sh || sh > f) continue;
    const char *so = strchr(sh, '{'), *sf = so ? js_fim(so) : NULL;
    if (!so) continue;
    const char *ids = strstr(so, "\"ids\"");
    if (ids && ids < sf) {
      const char *io = strchr(ids, '{'), *iff = js_fim(io);
      c.traktId = (long long)js_num(io, iff, "trakt", 0);
      js_texto(io, iff, "imdb", c.imdb, sizeof c.imdb);
    }
    js_texto(p, f, "last_watched_at", quando, sizeof quando);
    c.vistoMs = quando[0] ? js_ms_iso(quando) : 0;
    if (c.traktId <= 0 || !c.imdb[0] || largada(c.imdb)) continue;
    // Keep the `max` most recent (insertion: the list is small).
    int at = n < max ? n++ : (c.vistoMs > v[max - 1].vistoMs ? max - 1 : -1);
    if (at < 0) continue;
    while (at > 0 && v[at - 1].vistoMs < c.vistoMs) { v[at] = v[at - 1]; at--; }
    v[at] = c;
  }
  free(corpo);
  return n;
}
static const TkCandidata *candidataDe(const TkCandidata *v, int n, const char *imdb) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i].imdb, imdb)) return &v[i];
  return NULL;
}
// /sync/watched/movies: last_watched_at per movie.
static void tkFilmesVistos(const char *const *cab) {
  char *corpo = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/movies", 250, cab);
  nFilmesVistos = 0;
  if (!corpo) return;
  for (const char *p = js_raiz_array(corpo); p && nFilmesVistos < TK_FILMES_MAX; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *mv = strstr(p, "\"movie\"");
    char quando[40] = "";
    if (!mv || mv > f) continue;
    const char *mo = strchr(mv, '{');
    js_texto(mo, js_fim(mo), "imdb", filmesVistos[nFilmesVistos].imdb, sizeof filmesVistos[0].imdb);
    if (!filmesVistos[nFilmesVistos].imdb[0]) continue;
    js_texto(p, f, "last_watched_at", quando, sizeof quando);
    filmesVistos[nFilmesVistos++].quandoMs = quando[0] ? js_ms_iso(quando) : 0;
  }
  free(corpo);
}

// Air date of S<s>E<e> (ms; 0 = unknown/TBA). Cached for the session: the
// same few upcoming episodes are asked on every refresh.
static struct { long long traktId, ms; int s, e; } estreias[64];
static int nEstreias;
static long long tkEstreia(const char *const *cab, long long traktId, int s, int e) {
  for (int i = 0; i < nEstreias; i++)
    if (estreias[i].traktId == traktId && estreias[i].s == s && estreias[i].e == e) return estreias[i].ms;
  char url[200], q[40] = "";
  long long ms = 0;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/seasons/%d/episodes/%d?extended=full", traktId, s, e);
  char *b = rede_baixar_com(url, 10, cab);
  if (!b) return 0;   // not cached: try again next refresh
  if (js_texto(b, js_fim(b), "first_aired", q, sizeof q) && q[0]) ms = js_ms_iso(q);
  free(b);
  int i = nEstreias < 64 ? nEstreias++ : (int)(traktId % 64);
  estreias[i].traktId = traktId; estreias[i].s = s; estreias[i].e = e; estreias[i].ms = ms;
  return ms;
}

int trakt_continuar(CatItem *saida, int max) {
  const char *cab[4];
  char aut[200], chave[140];
  char *corpo;
  const char *p;
  int n = 0, descartados = 0, nc;
  long long corte;
  static TkCandidata cand[TK_CANDIDATAS + 64];
  if (!ligado) return 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", cliente);
  cab[0] = aut;
  cab[1] = "trakt-api-version: 2";
  cab[2] = chave;
  cab[3] = NULL;
  nPlay = 0;
  nProxIds = 0;
  corte = (long long)time(NULL) * 1000 - (long long)TK_PLAYBACK_DIAS * 24 * 3600 * 1000;
  // History still feeds the "watched" marks elsewhere (cat_historico).
  carregarHistoricoReal(cab);
  carregarLargadas(cab);
  tkFilmesVistos(cab);
  nc = tkCandidatas(cab, cand, TK_CANDIDATAS);
  if (nc < 0) { printf("[trakt] watched/shows sem resposta\n"); nc = 0; }

  corpo = rede_baixar_com("https://api.trakt.tv/sync/playback?extended=full", 25, cab);
  if (!corpo) { printf("[trakt] sem resposta\n"); return 0; }
  // Shows with a paused episode also need their progress (to drop the record
  // when that episode was watched after the pause).
  for (p = js_raiz_array(corpo); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *sh = strstr(p, "\"show\"");
    if (!sh || sh > f || nc >= (int)(sizeof cand / sizeof *cand)) continue;
    const char *so = strchr(sh, '{'), *sf = js_fim(so), *ids = strstr(so, "\"ids\"");
    if (!ids || ids > sf) continue;
    const char *io = strchr(ids, '{'), *iff = js_fim(io);
    TkCandidata c; memset(&c, 0, sizeof c);
    c.traktId = (long long)js_num(io, iff, "trakt", 0);
    js_texto(io, iff, "imdb", c.imdb, sizeof c.imdb);
    if (c.traktId <= 0 || !c.imdb[0] || candidataDe(cand, nc, c.imdb)) continue;
    c.vistoMs = -1;   // not a watched show: cached under its own key
    cand[nc++] = c;
  }
  { TkLote lote = { cand, nc, 0, cab, PTHREAD_MUTEX_INITIALIZER };
    pthread_t fios[6]; int nf = 0;
    for (int i = 0; i < 6 && i < nc; i++) if (!pthread_create(&fios[nf], NULL, buscarProgressos, &lote)) nf++;
    buscarProgressos(&lote);
    for (int i = 0; i < nf; i++) pthread_join(fios[i], NULL);
    pthread_mutex_destroy(&lote.mu); }

  for (p = js_raiz_array(corpo); p && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    CatItem *d = &saida[n];
    const char *ep = strstr(p, "\"episode\"");
    int serie = ep && ep < f, s = 0, e = 0;
    char imdb[24] = "";
    memset(d, 0, sizeof *d);
    // Trakt sends a float percentage; anything above zero counts as 1%.
    { double pr = js_num(p, f, "progress", 0.0);
      d->progresso = pr <= 0.0 ? 0 : pr < 1.0 ? 1 : (int)(pr + 0.5); }
    { char quando[40];
      if (js_texto(p, f, "paused_at", quando, sizeof quando)) d->retomadoMs = js_ms_iso(quando); }
    { const char *bloco = strstr(p, serie ? "\"show\"" : "\"movie\"");
      if (bloco && bloco < f) js_texto(bloco, js_fim(strchr(bloco, '{')), "imdb", imdb, sizeof imdb); }
    if (!imdb[0]) continue;
    if (serie) {
      const char *fe = js_fim(strchr(ep, '{'));
      s = (int)js_num(ep, fe, "season", 0);
      e = (int)js_num(ep, fe, "number", 0);
    }
    { int fora = d->retomadoMs > 0 && d->retomadoMs < corte;
      if (!fora && serie && largada(imdb)) fora = 1;
      if (!fora && !serie) { long long v = filmeVistoEm(imdb); fora = v > 0 && v > d->retomadoMs; }
      if (!fora && serie) {
        const TkCandidata *c = candidataDe(cand, nc, imdb);
        if (c && c->corpo && tkEpisodioVistoEm(c->corpo, s, e) > d->retomadoMs) fora = 1;
        // Paused BEFORE a later episode was watched: the show moved on.
        if (!fora && c && c->corpo) {
          const char *fim = js_fim(c->corpo), *k = strstr(c->corpo, "\"last_episode\"");
          char q[40] = "";
          js_texto(c->corpo, fim, "last_watched_at", q, sizeof q);
          if (k && k < fim && q[0] && js_ms_iso(q) > d->retomadoMs) {
            const char *o = strchr(k, '{');
            if (o && o < fim && o < k + 20) {
              const char *of = js_fim(o);
              int ls = (int)js_num(o, of, "season", -1), le = (int)js_num(o, of, "number", -1);
              if (ls > s || (ls == s && le > e)) fora = 1;
            }
          }
        }
      }
      if (fora) { descartados++; continue; } }
    if (serie) {
      d->temporada = s; d->episodio = e;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, s ? s : 1, e ? e : 1);
      snprintf(d->tipo, sizeof d->tipo, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
      snprintf(d->tipo, sizeof d->tipo, "movie");
    }
    if (nPlay < TK_PLAY_MAX) {
      double pid = js_num(p, f, "id", 0.0);
      if (pid > 0.0) {
        snprintf(play[nPlay].chave, sizeof play[nPlay].chave, "%s", d->imdb);
        play[nPlay].id = (long long)pid;
        nPlay++;
      }
    }
    n++;
  }
  free(corpo);
  if (descartados) printf("[trakt] %d pausado(s) antigo(s), largado(s) ou ja assistido(s)\n", descartados);

  // UP NEXT: Trakt's own next_episode for each recently watched show that has
  // no paused episode in the row.
  { int proximos = 0, terminadas = 0, futuras = 0;
    for (int i = 0; i < nc; i++) {
      const TkCandidata *c = &cand[i];
      int s, e, k, ja = 0, alvo;
      char titulo[120];
      size_t L = strlen(c->imdb);
      if (c->vistoMs < 0 || !c->corpo) continue;
      if (!tkProximo(c->corpo, &s, &e, titulo, sizeof titulo)) { terminadas++; continue; }
      // NOT AIRED YET: Trakt's next_episode can be an announced episode
      // (Invincible S5E1 in months, A Knight of the Seven Kingdoms S2E1 with
      // no date). When every aired episode is watched, the next one is
      // upcoming: ask its air date and keep it only when it airs within a
      // week (it then shows with its date); no date (TBA) stays out.
      { const char *fim = js_fim(c->corpo);
        int aired = (int)js_num(c->corpo, fim, "aired", 0), feitos = (int)js_num(c->corpo, fim, "completed", 0);
        if (feitos >= aired) {
          long long estreia = tkEstreia(cab, c->traktId, s, e), agora = (long long)time(NULL) * 1000;
          char id[48];
          if (estreia <= 0 || estreia > agora + 7LL * 24 * 3600 * 1000) { futuras++; continue; }
          snprintf(id, sizeof id, "%s:%d:%d", c->imdb, s, e);
          cwo_marcar_estreia(id, estreia);
        } }
      for (k = 0; k < n; k++)
        if (!strncmp(saida[k].imdb, c->imdb, L) && (saida[k].imdb[L] == 0 || saida[k].imdb[L] == ':')) { ja = 1; break; }
      // A PAUSE OLDER THAN THE SHOW'S LAST WATCH is stale: Blue Planet III
      // S1E1 paused a month ago kept the card on Episode 1 while Trakt's next
      // episode, after watching up to E5, is E6. The more recent of the two
      // wins, as in the official app (per show, the latest activity).
      if (ja && saida[k].retomadoMs >= c->vistoMs) continue;
      if (ja) { alvo = k; descartados++; }
      else if (n < max) alvo = n++;
      else {
        int vel = 0;
        for (k = 1; k < n; k++) if (saida[k].retomadoMs < saida[vel].retomadoMs) vel = k;
        if (saida[vel].retomadoMs >= c->vistoMs) continue;
        alvo = vel;
      }
      CatItem *d = &saida[alvo];
      memset(d, 0, sizeof *d);
      d->temporada = s; d->episodio = e;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", c->imdb, s, e);
      snprintf(d->tipo, sizeof d->tipo, "series");
      snprintf(d->nomeEpisodio, sizeof d->nomeEpisodio, "%s", titulo);
      d->retomadoMs = c->vistoMs;
      if (nProxIds < TK_ULT_MAX) snprintf(proxIds[nProxIds++], sizeof proxIds[0], "%s", d->imdb);
      proximos++;
      printf("[trakt] a seguir: %s (%s)\n", d->imdb, titulo);
    }
    printf("[trakt] %d serie(s) olhada(s): %d a seguir, %d terminada(s) ou sem episodio novo, %d com o proximo sem data ou a mais de 7 dias\n",
           nc, proximos, terminadas, futuras); }
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = saida[a];
      for (b = a - 1; b >= 0 && saida[b].retomadoMs < t.retomadoMs; b--) saida[b + 1] = saida[b];
      saida[b + 1] = t;
    } }
  printf("[trakt] %d em andamento\n", n);
  fflush(stdout);
  return n;
}

// Some clients get 401 only on the aggregated feed. The graph and the
// profiles' public history remain accessible with the same credential.
static char *socialPorSeguidos(const char *const *cab, int max) {
  char *lista=rede_baixar_com("https://api.trakt.tv/users/me/following?extended=full",10,cab);
  if(!lista)return NULL;
  char *out=calloc(1,262144);size_t used=1;int n=0,consultados=0;
  if(!out){free(lista);return NULL;}out[0]='[';
  const char *p=strchr(lista,'[');p=p?p+1:NULL;
  while(p&&*p&&n<max&&consultados<8) {
    while(*p&&(unsigned char)*p<=' ')p++;
    if(*p!='{')break;
    const char *f=js_fim(p),*u=strstr(p,"\"user\"");
    if(!u||u>=f){p=js_prox(f);continue;}
    u=strchr(u,'{');const char *uf=js_fim(u);char id[128]="",url[400];
    js_texto(u,uf,"slug",id,sizeof id);
    if(!id[0] || strspn(id,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")!=strlen(id)){p=js_prox(f);continue;}
    consultados++;
    snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/watching?extended=full",id);
    char *body=rede_baixar_com(url,8,cab);int agora=body&&strchr(body,'{');
    if(!agora){free(body);snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/history?limit=1&extended=full",id);body=rede_baixar_com(url,8,cab);}
    const char *b=body?strchr(body,'{'):NULL,*bf=b?js_fim(b):NULL;
    if(b&&bf&&bf>b+1) {
      size_t un=(size_t)(uf-u),bn=(size_t)(bf-b-2);
      if(used+un+bn+80<262144){
        int k=snprintf(out+used,262144-used,"%s{\"user\":%.*s,%s%.*s}",n?",":"",(int)un,u,
            agora?"\"action\":\"watching\",":"",(int)bn,b+1);
        used+=(size_t)k;n++;
      }
    }
    free(body);p=js_prox(f);
  }
  out[used++]=']';out[used]=0;free(lista);
  printf("[trakt] social: %d seguidos consultados, %d atividades\n",consultados,n);
  return out;
}

// Reset by trakt_definir: a new credential may have the scope that was missing.
static volatile int socialSemFeed;
void trakt_social_reavaliar(void) { socialSemFeed = 0; }

int trakt_social(CatItem *saida, int max) {
  const char *cab[4];
  char aut[200], chave[140], *corpo;
  const char *p;
  int n = 0;
  // THE AGGREGATED FEED DOES NOT EXIST FOR THIS ACCOUNT, and that doesn't change mid-
  // session. MEASURED on the LG: both /activities always answer 401, and the app
  // paid for both on EVERY home cycle before falling back. A new token
  // (trakt_definir) clears the flag, because then the response may change.
  if (!ligado || max < 1) return 0;
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) return 0;
  corpo = NULL;
  if (!socialSemFeed) {
    corpo = rede_baixar_com(
      "https://api.trakt.tv/users/me/friends/activities?extended=full&page=1&limit=12",
      20, cab);
    // Accounts without the new social scope may get 401 on the `friends` graph,
    // although the token remains valid for history. `following` is the honest
    // fallback: still people chosen by the owner, never global activity.
    if (!corpo) corpo = rede_baixar_com(
      "https://api.trakt.tv/users/me/following/activities?extended=full&page=1&limit=12",
      20, cab);
    if (!corpo) {
      socialSemFeed = 1;
      printf("[trakt] feed agregado indisponivel nesta conta; usando os seguidos\n");
      fflush(stdout);
    }
  }
  if (!corpo) corpo=socialPorSeguidos(cab,max);
  if (!corpo) { printf("[trakt] feed social indisponivel\n"); return 0; }
  p = strchr(corpo, '['); p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *f, *bu, *bm, *bs, *be, *fb;
    CatItem *d;
    char imdb[24] = "", pessoa[64] = "", acao[32] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    bu = strstr(p, "\"user\"");
    bm = strstr(p, "\"movie\"");
    bs = strstr(p, "\"show\"");
    be = strstr(p, "\"episode\"");
    if (!bu || bu >= f || ((!bm || bm >= f) && (!bs || bs >= f))) {
      p = js_prox(f); continue;
    }
    d = &saida[n]; memset(d, 0, sizeof *d);
    fb = js_fim(strchr(bu, '{'));
    js_texto(bu, fb, "name", pessoa, sizeof pessoa);
    if (!pessoa[0]) js_texto(bu, fb, "username", pessoa, sizeof pessoa);
    js_texto(bu, fb, "slug", d->socialSlug, sizeof d->socialSlug);
    const char *avatar = strstr(bu, "\"avatar\"");
    if (avatar && avatar < fb) js_texto(avatar, fb, "full", d->socialAvatar, sizeof d->socialAvatar);
    snprintf(d->socialNome, sizeof d->socialNome, "%s", pessoa[0] ? pessoa : "Amigo");
    js_texto(p, f, "action", acao, sizeof acao);
    snprintf(d->pais, sizeof d->pais, "%s", pessoa[0] ? pessoa : "Amigo");
    snprintf(d->provNome, sizeof d->provNome, "%s",
             !strcmp(acao,"watching") ? "assistindo agora" :
             !strcmp(acao, "watch") || !strcmp(acao, "scrobble") ? "assistiu" :
             !strcmp(acao, "checkin") ? "registrou um check-in" :
             !strcmp(acao, "rating") ? "avaliou" : "atividade recente");
    snprintf(d->socialAcao, sizeof d->socialAcao, "%s", d->provNome);
    if (bs && bs < f) {
      fb = js_fim(strchr(bs, '{'));
      js_texto(bs, fb, "title", d->titulo, sizeof d->titulo);
      js_texto(bs, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->tipo, sizeof d->tipo, "series");
      doBlocoTrakt(d, bs, fb, "series");
      if (be && be < f) {
        const char *fe = js_fim(strchr(be, '{'));
        d->temporada = (int)js_num(be, fe, "season", 0);
        d->episodio = (int)js_num(be, fe, "number", 0);
        js_texto(be, fe, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
        // i18n here, on a worker thread: it is safe. The table is const and
        // idioma_registrar returns on the first line when NUVIO_TEXTO_DUMP is not
        // on. The label is KEPT in the item, so changing the language
        // requires a rebuild — and ajustes.c already calls desc_repetir() on that change.
        snprintf(d->direcao, sizeof d->direcao, i18n("T%dE%d%s%s"), d->temporada,
                 d->episodio, d->nomeEpisodio[0] ? "  \xc2\xb7  " : "",
                 d->nomeEpisodio);
      }
    } else {
      fb = js_fim(strchr(bm, '{'));
      js_texto(bm, fb, "title", d->titulo, sizeof d->titulo);
      js_texto(bm, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->tipo, sizeof d->tipo, "movie");
      doBlocoTrakt(d, bm, fb, "movie");
      snprintf(d->direcao, sizeof d->direcao, "Filme");
    }
    if (!imdb[0]) { p = js_prox(f); continue; }
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    n++;
    p = js_prox(f);
  }
  free(corpo);
  // The feed already comes ordered from most recent. Artwork is resolved in parallel,
  // with the same three-connection limit used by Continue Assistindo.
  if (n > 0) {
    TarefaEnf *tarefasSoc = calloc((size_t)n, sizeof *tarefasSoc);
    if (tarefasSoc) {
      pthread_t fios[TK_FIOS]; int criados = 0, q;
      enfTarefas = tarefasSoc; enfN = n; enfProx = 0;
      for (q = 0; q < n; q++) {
        tarefasSoc[q].d = &saida[q];
        snprintf(tarefasSoc[q].tipo, sizeof tarefasSoc[q].tipo, "%s", saida[q].tipo);
      }
      for (q = 0; q < TK_FIOS; q++)
        if (pthread_create(&fios[criados], NULL, fioEnfeitar, NULL) == 0) criados++;
      if (!criados) fioEnfeitar(NULL);
      for (q = 0; q < criados; q++) pthread_join(fios[q], NULL);
      // Unavailable artwork can't erase a real person from the feed.
      free(tarefasSoc); enfTarefas = NULL; enfN = 0;
    }
  }
  printf("[trakt] %d atividades de amigos\n", n); fflush(stdout);
  return n;
}

static void perfilGenero(PerfilDados *d, const char *nome) {
  int i;
  if (!nome || !*nome) return;
  static const char *en[]={"drama","science-fiction","comedy","crime","thriller","action","mystery","history","fantasy","horror","adventure","romance","documentary","animation"};
  static const char *pt[]={"Drama","Ficção científica","Comédia","Crime","Suspense","Ação","Mistério","História","Fantasia","Terror","Aventura","Romance","Documentário","Animação"};
  for (unsigned k=0;k<sizeof en/sizeof *en;k++) if(!strcmp(nome,en[k])) {nome=pt[k];break;}
  for (i=0;i<d->nGeneros;i++) if (!strcmp(d->generos[i].nome,nome)) {
    d->generos[i].quantidade++; return;
  }
  if (d->nGeneros < PERFIL_MAX_GENEROS) {
    PerfilGenero *g=&d->generos[d->nGeneros++];
    snprintf(g->nome,sizeof g->nome,"%s",nome); g->quantidade=1;
  }
}

static void perfilGenerosJson(PerfilDados *d, const char *b, const char *f) {
  const char *g = strstr(b,"\"genres\"");
  if (!g || g >= f || !(g=strchr(g,'[')) || g>=f) return;
  g++;
  while (g < f) {
    char nome[40]; size_t n=0;
    while (g<f && *g!='\"' && *g!=']') g++;
    if (g>=f || *g==']') break;
    g++;
    while (g<f && *g!='\"' && n+1<sizeof nome) nome[n++]=*g++;
    nome[n]=0; perfilGenero(d,nome);
    if (g<f) g++;
  }
}

int trakt_perfil(PerfilDados *d) {
  const char *cab[4]; char aut[200],chave[140],url[360],*corpo;
  time_t agora=time(NULL); struct tm tmv=*localtime(&agora);
  char inicio[48]; int diasNoMes;
  PerfilDestaque *ranking;
  int nRanking = 0;
  if (!d || !ligado) return 0;
  memset(d,0,sizeof *d);
  if (!trakt_cabecalhos(cab,aut,sizeof aut,chave,sizeof chave)) return 0;
  static const char *meses[]={"Janeiro","Fevereiro","Março","Abril","Maio","Junho","Julho","Agosto","Setembro","Outubro","Novembro","Dezembro"};
  // THE MONTH GOES THROUGH THE TABLE HERE, at composition: "Setembro 2026" is a built
  // string, and text.c's translation matches the whole string — it would never find
  // a key for it. The photo 06-profile.png showed "Setembro 2026" in the middle of
  // an English screen.
  snprintf(d->periodo,sizeof d->periodo,"%s %d",i18n(meses[tmv.tm_mon]),tmv.tm_year+1900);
  struct tm primeiro=tmv;
  primeiro.tm_mday=1;primeiro.tm_hour=primeiro.tm_min=primeiro.tm_sec=0;primeiro.tm_isdst=-1;
  time_t limite=mktime(&primeiro);struct tm utc;
  gmtime_r(&limite,&utc);
  strftime(inicio,sizeof inicio,"%Y-%m-%dT%H%%3A%M%%3A%SZ",&utc);
  // Profile and avatar. The avatar may be WebP on the new Trakt; the renderer only
  // requests it if the firmware accepts it, and the screen remains complete without it.
  corpo=rede_baixar_com("https://api.trakt.tv/users/settings?extended=full",15,cab);
  if(corpo){ const char *u=strstr(corpo,"\"user\""); const char *fu=u?js_fim(strchr(u,'{')):NULL;
    if(u&&fu){js_texto(u,fu,"name",d->nome,sizeof d->nome);js_texto(u,fu,"username",d->usuario,sizeof d->usuario);
      js_texto(u,fu,"full",d->avatar,sizeof d->avatar);} free(corpo); }
  snprintf(url,sizeof url,
    "https://api.trakt.tv/users/me/history?start_at=%s&extended=full&page=1&limit=100",inicio);
  corpo=rede_baixar_com(url,25,cab);
  if (!corpo || !strchr(corpo, '[')) { free(corpo); return 0; }
  ranking = calloc(100, sizeof *ranking);
  if (!ranking) { free(corpo); return 0; }
  d->parcial = 1;
  snprintf(d->aviso, sizeof d->aviso,
           "Recorte das 100 reproducoes mais recentes do mes. Duracoes informadas pelo Trakt.");
  { const char *p=strchr(corpo,'['); p=p?p+1:NULL;
    while(p&&*p){
      const char *f,*bm,*bs,*be,*obj,*fo; char watched[32]="",imdb[24]="",titulo[128]="";
      int runtime=0,t=0,e=0,hi=-1;
      while(*p&&(unsigned char)*p<=' ')p++; if(*p!='{')break; f=js_fim(p);
      js_texto(p,f,"watched_at",watched,sizeof watched);
      bm=strstr(p,"\"movie\""); bs=strstr(p,"\"show\""); be=strstr(p,"\"episode\"");
      obj=(bs&&bs<f)?bs:((bm&&bm<f)?bm:NULL); if(!obj){p=js_prox(f);continue;}
      fo=js_fim(strchr(obj,'{')); js_texto(obj,fo,"title",titulo,sizeof titulo); js_texto(obj,fo,"imdb",imdb,sizeof imdb);
      runtime=(int)js_num(obj,fo,"runtime",0); perfilGenerosJson(d,obj,fo);
      if(be&&be<f){const char *fe=js_fim(strchr(be,'{'));t=(int)js_num(be,fe,"season",0);e=(int)js_num(be,fe,"number",0);
        {int re=(int)js_num(be,fe,"runtime",0);if(re>0)runtime=re;} d->episodios++;}
      else d->filmes++;
      d->plays++; if (runtime > 0) d->minutos += runtime;
      { int y,m,day,h,mi,s;
        if(sscanf(watched,"%d-%d-%dT%d:%d:%d",&y,&m,&day,&h,&mi,&s)==6){
          struct tm wt={0},local;wt.tm_year=y-1900;wt.tm_mon=m-1;wt.tm_mday=day;
          wt.tm_hour=h;wt.tm_min=mi;wt.tm_sec=s;time_t stamp=timegm(&wt);
          localtime_r(&stamp,&local);
          if(local.tm_year==tmv.tm_year&&local.tm_mon==tmv.tm_mon&&local.tm_mday>=1&&local.tm_mday<=31)
            d->atividade[local.tm_mday-1]++;
        }
      }
      for(int i=0;i<nRanking;i++)if(imdb[0]&&!strcmp(ranking[i].id,imdb)){hi=i;break;}
      if(hi<0&&imdb[0]&&nRanking<100){hi=nRanking++;PerfilDestaque *h=&ranking[hi];
        snprintf(h->id,sizeof h->id,"%s",imdb);snprintf(h->titulo,sizeof h->titulo,"%s",titulo);
        if(t>0&&e>0)snprintf(h->detalhe,sizeof h->detalhe,i18n("T%dE%d"),t,e);else snprintf(h->detalhe,sizeof h->detalhe,"Filme");
        if(imdb[0]){snprintf(h->poster,sizeof h->poster,"https://images.metahub.space/poster/medium/%s/img",imdb);
          snprintf(h->backdrop,sizeof h->backdrop,"https://images.metahub.space/background/medium/%s/img",imdb);}}
      if(hi>=0){ranking[hi].plays++;if(runtime>0)ranking[hi].minutos+=runtime;}
      p=js_prox(f);
    }
  }
  free(corpo);
  for(int i=0;i<nRanking;i++)for(int j=i+1;j<nRanking;j++)
    if(ranking[j].plays>ranking[i].plays){PerfilDestaque x=ranking[i];ranking[i]=ranking[j];ranking[j]=x;}
  d->nDestaques=nRanking<PERFIL_MAX_DESTAQUES?nRanking:PERFIL_MAX_DESTAQUES;
  memcpy(d->destaques,ranking,d->nDestaques*sizeof *ranking);
  free(ranking);
  diasNoMes=31; if(tmv.tm_mon==1) diasNoMes=((tmv.tm_year+1900)%4==0)?29:28;
  else if(tmv.tm_mon==3||tmv.tm_mon==5||tmv.tm_mon==8||tmv.tm_mon==10)diasNoMes=30;
  d->nDias=diasNoMes;
  {struct tm primeiro=tmv;primeiro.tm_mday=1;mktime(&primeiro);d->primeiroDiaSemana=primeiro.tm_wday;}
  for(int i=0;i<d->nDias;i++)if(d->atividade[i])d->diasAtivosMes++;
  // A monthly slice doesn't prove annual activity.
  d->diasAtivosAno=0;
  for(int i=tmv.tm_mday-1;i>=0&&i<d->nDias;i--){if(!d->atividade[i])break;d->streakAtual++;}
  // Sorts highlights and genres by volume so the visual reading is honest.
  for(int i=0;i<d->nDestaques;i++)for(int j=i+1;j<d->nDestaques;j++)if(d->destaques[j].plays>d->destaques[i].plays){PerfilDestaque x=d->destaques[i];d->destaques[i]=d->destaques[j];d->destaques[j]=x;}
  for(int i=0;i<d->nGeneros;i++)for(int j=i+1;j<d->nGeneros;j++)if(d->generos[j].quantidade>d->generos[i].quantidade){PerfilGenero x=d->generos[i];d->generos[i]=d->generos[j];d->generos[j]=x;}
  printf("[trakt] perfil: %d plays, %d min, %d destaques\n",d->plays,d->minutos,d->nDestaques);fflush(stdout);
  return 1;
}

int trakt_lista(const char *qual, CatItem *saida, int max) {
  const char *cab[4];
  char aut[200], chave[140], url[160], *corpo;
  const char *p;
  int n = 0, passo;
  if (!ligado) return 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", cliente);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;

  // Movies and series come from separate endpoints; mixing the two lists in the
  // same row is what the owner sees as "Minha Lista".
  for (passo = 0; passo < 2 && n < max; passo++) {
    const char *tipo = passo ? "shows" : "movies";
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s", qual, tipo);
    corpo = rede_baixar_com(url, 25, cab);
    if (!corpo) continue;
    p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    while (p && *p && n < max) {
      const char *f;
      while (*p && (unsigned char)*p <= ' ') p++;
      if (*p != '{') break;
      f = js_fim(p);
      {
        CatItem *d = &saida[n];
        const char *bloco = strstr(p, passo ? "\"show\"" : "\"movie\"");
        char imdb[24] = "";
        memset(d, 0, sizeof *d);
        if (bloco && bloco < f) {
          const char *fb = js_fim(strchr(bloco, '{'));
          js_texto(bloco, fb, "title", d->titulo, sizeof d->titulo);
          js_texto(bloco, fb, "imdb", imdb, sizeof imdb);
        }
        if (imdb[0]) {
          snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
          snprintf(d->tipo, sizeof d->tipo, "%s", passo ? "series" : "movie");
          if (!strcmp(qual, "watchlist")) d->naLista = 1;
          else                            d->naColecao = 1;
          // Artwork WITHOUT querying: deterministic metahub by IMDb (see
          // artemetahub.h). One query per item limited the list to ten.
          arte_metahub_preencher(d);
          snprintf(d->genero, sizeof d->genero, "%s",
                   i18n(passo ? "Programa de TV" : "Filme"));
          snprintf(d->classificacao, sizeof d->classificacao, "14");
          n++;
        }
      }
      p = js_prox(f);
    }
    free(corpo);
  }
  printf("[trakt] %s: %d\n", qual, n);
  fflush(stdout);
  return n;
}

// --- gravar progresso -------------------------------------------------------

static char marcaId[64];
static double marcaPos, marcaDur;
static pthread_t fioMarca;
static int fioMarcaVivo;

static void *enviarMarca(void *u) {
  const char *cab[4];
  char aut[200], chave[140], corpo[400], *r;
  char id[24];
  int t = 0, e = 0;
  const char *dp;
  double pct;
  (void)u;
  snprintf(id, sizeof id, "%s", marcaId);
  dp = strchr(id, ':');
  if (dp) { sscanf(dp + 1, "%d:%d", &t, &e); *(char *)dp = 0; }
  // The player speaks the addon's numbering; Trakt wants its own (anime).
  { int ms, me; if (t > 0 && e > 0 && trakt_mapa_para_trakt(id, t, e, &ms, &me)) { t = ms; e = me; } }
  pct = 100.0 * marcaPos / marcaDur;
  if (pct < 0.0) pct = 0.0;
  if (pct > 100.0) pct = 100.0;

  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", cliente);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;

  // Pause preserves the position; stop records completion. We keep this client's
  // conservative 90% threshold. Pause alone never completes the episode.
  if (t > 0 && e > 0)
    snprintf(corpo, sizeof corpo,
             "{\"show\":{\"ids\":{\"imdb\":\"%s\"}},"
             "\"episode\":{\"season\":%d,\"number\":%d},\"progress\":%.2f}",
             id, t, e, pct);
  else
    snprintf(corpo, sizeof corpo,
             "{\"movie\":{\"ids\":{\"imdb\":\"%s\"}},\"progress\":%.2f}",
             id, pct);

  r = rede_postar(pct >= 90 ? "https://api.trakt.tv/scrobble/stop" :
                             "https://api.trakt.tv/scrobble/pause", 20, cab, corpo);
  printf("[trakt] %s %s %.1f%% -> %s\n", pct>=90?"stop":"pause",marcaId,pct,r?"ok":"falhou");
  fflush(stdout);
  free(r);
  fioMarcaVivo = 0;
  return NULL;
}

void trakt_marcar(const char *imdb, double posSeg, double durSeg) {
  if (!ligado || !imdb || !*imdb || durSeg <= 1.0 || fioMarcaVivo) return;
  snprintf(marcaId, sizeof marcaId, "%s", imdb);
  marcaPos = posSeg; marcaDur = durSeg;
  fioMarcaVivo = 1;
  if (pthread_create(&fioMarca, NULL, enviarMarca, NULL) != 0) fioMarcaVivo = 0;
  else pthread_detach(fioMarca);
}

// --- WATCHLIST: write and read ------------------------------------------------
//
// The "+" button on the title screen only touched a local vector (biblioteca.c), so
// the owner's list on other devices never knew. Now it talks to Trakt,
// which is already the source of truth for the rest of the app.
//
// THE STATE matters too: without reading it back, the button showed "+" even for a
// title that was already on the list, and a second tap would add it again.
// ci->naLista is already filled in by trakt_lista during discovery; what was missing was
// keeping that field up to date after a write of ours.
static char alvoLista[24];
static char alvoListaTipo[8];
static int  alvoAdicionar, fioListaVivo;
static pthread_t fioLista;

static void *enviarLista(void *u) {
  const char *cab[4];
  char aut[200], chave[140], url[120], corpo[200], id[24], tipoItemBuf[8];
  char *resp;
  int status = 0, confirmado;
  int adicionar;
  (void)u;
  pthread_mutex_lock(&travaLista);
  snprintf(id, sizeof id, "%s", alvoLista);
  snprintf(tipoItemBuf, sizeof tipoItemBuf, "%s", alvoListaTipo);
  adicionar = alvoAdicionar;
  pthread_mutex_unlock(&travaLista);
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) {
    estadoEscrever(&listaEstado, TK_OP_FALHA);
    pthread_mutex_lock(&travaLista); fioListaVivo = 0; pthread_mutex_unlock(&travaLista);
    return NULL;
  }
  // The type is part of the intent: sending movie and series together lets the API
  // resolve the IMDb in the wrong scope and makes the confirmation ambiguous.
  // A card from a TMDB-based row has no IMDb id, only "tmdb:<n>": it goes as
  // {"tmdb": n}. Before, it went as {"imdb":"tmdb"} and Trakt matched nothing.
  { char ids[64];
    if (!strncmp(id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(id + 5));
    else snprintf(ids, sizeof ids, "{\"imdb\":\"%s\"}", id);
    snprintf(corpo, sizeof corpo, "{\"%s\":[{\"ids\":%s}]}",
             !strcmp(tipoItemBuf, "series") ? "shows" : "movies", ids); }
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/watchlist%s",
           adicionar ? "" : "/remove");
  resp = rede_postar_st(url, 20, cab, corpo, &status);
  confirmado = status >= 200 && status < 300;
  estadoEscrever(&listaEstado, confirmado ? TK_OP_CONFIRMADA : TK_OP_FALHA);
  printf("[trakt] watchlist %s %s (%s) -> %s (HTTP %d)\n",
         adicionar ? "add" : "del", id, tipoItemBuf,
         confirmado ? "confirmado" : "falhou", status);
  fflush(stdout);
  free(resp);
  pthread_mutex_lock(&travaLista); fioListaVivo = 0; pthread_mutex_unlock(&travaLista);
  return NULL;
}

// --- mark/unmark as WATCHED -----------------------------------------
//
// A DIFFERENT endpoint from trakt_marcar: that one is /scrobble/pause ("I stopped here"),
// which the player uses on exit. This one is /sync/history ("I watched"), which is what the
// eye button means.
//
// trakt_marcar couldn't be reused: it has a `durSeg <= 1.0 -> return` guard
// to avoid sending a scrobble with an invalid duration, and the eye's caller passed
// exactly dur=1.0 — the function returned on the first line and NOTHING was sent. The
// button seemed to work (the local mirror changed) and Trakt never knew.
static pthread_t fioHist;
static int       fioHistVivo, histAdicionar;
static char      alvoHist[24];
static char      alvoHistTipo[8];

static void *enviarHistorico(void *u) {
  const char *cab[4];
  char aut[200], chave[140], url[120], corpo[200], id[24], tipoItemBuf[8];
  char *resp;
  int status = 0, confirmado;
  int marcar;
  (void)u;
  pthread_mutex_lock(&travaHistorico);
  snprintf(id, sizeof id, "%s", alvoHist);
  snprintf(tipoItemBuf, sizeof tipoItemBuf, "%s", alvoHistTipo);
  marcar = histAdicionar;
  pthread_mutex_unlock(&travaHistorico);
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) {
    estadoEscrever(&historicoEstado, TK_OP_FALHA);
    pthread_mutex_lock(&travaHistorico); fioHistVivo = 0; pthread_mutex_unlock(&travaHistorico);
    return NULL;
  }
  // The command's scope is explicit. For a series, the target is the show, not an
  // episode derived from progress nor a second vector of the opposite type.
  // A card from a TMDB-based row has no IMDb id, only "tmdb:<n>": it goes as
  // {"tmdb": n}. Before, it went as {"imdb":"tmdb"} and Trakt matched nothing.
  { char ids[64];
    if (!strncmp(id, "tmdb:", 5)) snprintf(ids, sizeof ids, "{\"tmdb\":%ld}", atol(id + 5));
    else snprintf(ids, sizeof ids, "{\"imdb\":\"%s\"}", id);
    snprintf(corpo, sizeof corpo, "{\"%s\":[{\"ids\":%s}]}",
             !strcmp(tipoItemBuf, "series") ? "shows" : "movies", ids); }
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s",
           marcar ? "" : "/remove");
  resp = rede_postar_st(url, 20, cab, corpo, &status);
  confirmado = status >= 200 && status < 300;
  estadoEscrever(&historicoEstado, confirmado ? TK_OP_CONFIRMADA : TK_OP_FALHA);
  if (confirmado) cat_historico_definir_id(id, tipoItemBuf, marcar);
  printf("[trakt] historico %s %s (%s) -> %s (HTTP %d)\n",
         marcar ? "add" : "del", id, tipoItemBuf,
         confirmado ? "confirmado" : "falhou", status);
  fflush(stdout);
  free(resp);
  pthread_mutex_lock(&travaHistorico); fioHistVivo = 0; pthread_mutex_unlock(&travaHistorico);
  return NULL;
}

int trakt_assistido_tipo(const char *imdb, const char *tipo, int marcar) {
  const char *dp;
  // EVERY REFUSAL SPEAKS. Both exits here were SILENT, and the owner's report was
  // exactly "I click and nothing shows up in the log" — without a line there's no way to
  // tell "Trakt is disabled" from "there's already a request in flight" from "the request
  // went out and the server refused". Silence can't be diagnosed.
  if (!ligado || !imdb || imdb[0] != 't') {
    printf("[trakt] historico recusado: %s (id=%s)\n",
           !ligado ? "Trakt desligado" : "id invalido", imdb ? imdb : "(nulo)");
    fflush(stdout);
    estadoEscrever(&historicoEstado, TK_OP_FALHA);
    return 0;
  }
  pthread_mutex_lock(&travaHistorico);
  if (fioHistVivo) {
    pthread_mutex_unlock(&travaHistorico);
    // THIS IS THE EXIT THAT MISLEADS THE MOST: the previous request is still in flight (up to
    // 20 s of timeout), the function returns 0 and the modal shows failure though nothing
    // was attempted. Now it SAYS so, and writes the state — without this the modal
    // had the same "did nothing" look as a server refusal.
    printf("[trakt] historico ocupado: ja ha um pedido no ar, %s ignorado\n", imdb);
    fflush(stdout);
    estadoEscrever(&historicoEstado, TK_OP_FALHA);
    return 0;
  }
  // "tt123:2:5" (episode) becomes "tt123": the history is of the TITLE.
  // "tmdb:238" keeps its number (cut at the SECOND ':').
  dp = strchr(imdb, ':');
  if (dp && !strncmp(imdb, "tmdb:", 5)) dp = strchr(dp + 1, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof alvoHist) k = sizeof alvoHist - 1;
    memcpy(alvoHist, imdb, k); alvoHist[k] = 0; }
  snprintf(alvoHistTipo, sizeof alvoHistTipo, "%s", tipo_item(tipo, imdb));
  histAdicionar = marcar;
  estadoEscrever(&historicoEstado, TK_OP_PENDENTE);
  fioHistVivo = 1;
  pthread_mutex_unlock(&travaHistorico);
  if (pthread_create(&fioHist, NULL, enviarHistorico, NULL) != 0) {
    pthread_mutex_lock(&travaHistorico); fioHistVivo = 0; pthread_mutex_unlock(&travaHistorico);
    estadoEscrever(&historicoEstado, TK_OP_FALHA);
    return 0;
  }
  else pthread_detach(fioHist);
  return 1;
}

int trakt_watchlist_tipo(const char *imdb, const char *tipo, int adicionar) {
  const char *dp;
  if (!ligado || !imdb || imdb[0] != 't') {
    estadoEscrever(&listaEstado, TK_OP_FALHA);
    return 0;
  }
  pthread_mutex_lock(&travaLista);
  if (fioListaVivo) {
    pthread_mutex_unlock(&travaLista);
    return 0;
  }
  dp = strchr(imdb, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof alvoLista) k = sizeof alvoLista - 1;
    memcpy(alvoLista, imdb, k); alvoLista[k] = 0; }
  snprintf(alvoListaTipo, sizeof alvoListaTipo, "%s", tipo_item(tipo, imdb));
  alvoAdicionar = adicionar;
  estadoEscrever(&listaEstado, TK_OP_PENDENTE);
  fioListaVivo = 1;
  pthread_mutex_unlock(&travaLista);
  if (pthread_create(&fioLista, NULL, enviarLista, NULL) != 0) {
    pthread_mutex_lock(&travaLista); fioListaVivo = 0; pthread_mutex_unlock(&travaLista);
    estadoEscrever(&listaEstado, TK_OP_FALHA);
    return 0;
  }
  else pthread_detach(fioLista);
  return 1;
}

void trakt_assistido(const char *imdb, int marcar) {
  (void)trakt_assistido_tipo(imdb, cat_tipo_por_imdb(imdb), marcar);
}

void trakt_watchlist(const char *imdb, int adicionar) {
  (void)trakt_watchlist_tipo(imdb, cat_tipo_por_imdb(imdb), adicionar);
}

// --- RATINGS ----------------------------------------------------------------
typedef struct { char id[24]; char tipo[12]; int nota; } TkNota;
static struct { char id[24]; int nota; } notasLocais[128];
static int nNotasLocais;
static pthread_mutex_t travaNotas = PTHREAD_MUTEX_INITIALIZER;

static void guardarNota(const char *id, int nota) {
  int i;
  pthread_mutex_lock(&travaNotas);
  for (i = 0; i < nNotasLocais && strcmp(notasLocais[i].id, id); i++) {}
  if (i == nNotasLocais) {
    if (nNotasLocais < (int)(sizeof notasLocais / sizeof *notasLocais)) nNotasLocais++;
    else i = nNotasLocais - 1;
    snprintf(notasLocais[i].id, sizeof notasLocais[i].id, "%s", id);
  }
  notasLocais[i].nota = nota;
  pthread_mutex_unlock(&travaNotas);
}

int trakt_nota_local(const char *imdb) {
  int nota = -1;
  if (!imdb) return -1;
  pthread_mutex_lock(&travaNotas);
  for (int i = 0; i < nNotasLocais; i++)
    if (!strncmp(notasLocais[i].id, imdb, strlen(notasLocais[i].id)) &&
        (imdb[strlen(notasLocais[i].id)] == 0 || imdb[strlen(notasLocais[i].id)] == ':'))
      { nota = notasLocais[i].nota; break; }
  pthread_mutex_unlock(&travaNotas);
  return nota;
}

static void *enviarNota(void *u) {
  TkNota *n = (TkNota *)u;
  const char *cab[4];
  char aut[200], chave[140], corpo[200];
  const char *grupo = !strcmp(n->tipo, "series") ? "shows" : "movies";
  int status = 0;
  if (trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) {
    if (n->nota > 0)
      snprintf(corpo, sizeof corpo, "{\"%s\":[{\"rating\":%d,\"ids\":{\"imdb\":\"%s\"}}]}",
               grupo, n->nota, n->id);
    else
      snprintf(corpo, sizeof corpo, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}", grupo, n->id);
    char *resp = rede_postar_st(n->nota > 0 ? "https://api.trakt.tv/sync/ratings"
                                            : "https://api.trakt.tv/sync/ratings/remove",
                                20, cab, corpo, &status);
    free(resp);
  }
  printf("[trakt] nota %d para %s (%s) -> HTTP %d\n", n->nota, n->id, n->tipo, status);
  fflush(stdout);
  free(n);
  return NULL;
}

int trakt_avaliar(const char *imdb, const char *tipo, int nota) {
  TkNota *n;
  pthread_t t;
  const char *dp;
  if (!ligado || !imdb || imdb[0] != 't') return 0;
  if (nota < 0 || nota > 10) nota = 0;
  n = (TkNota *)calloc(1, sizeof *n);
  if (!n) return 0;
  dp = strchr(imdb, ':');
  { size_t k = dp ? (size_t)(dp - imdb) : strlen(imdb);
    if (k >= sizeof n->id) k = sizeof n->id - 1;
    memcpy(n->id, imdb, k); n->id[k] = 0; }
  snprintf(n->tipo, sizeof n->tipo, "%s", tipo_item(tipo, imdb));
  n->nota = nota;
  guardarNota(n->id, nota);
  if (pthread_create(&t, NULL, enviarNota, n) != 0) { free(n); return 0; }
  pthread_detach(t);
  return 1;
}

// --- HOME ROWS STRAIGHT FROM TRAKT ------------------------------------------
//
// Roro's ask (2026-12-06): "more such as my saved shows and saved movies on the
// Home without relying on addons". The Library already showed the watchlist and
// collection, but as a mixed grid; these are proper Home rows that the rows
// sheet can switch on, move and restyle like any catalog. descoberta.c turns
// them into synthetic catalogs (base "trakt:") — see traktDecls there.

// The movie/show object inside a list element. Searches the KEY ("show":{),
// not the word: `"type":"show"` comes before it in every sync element.
static const char *blocoMidia(const char *p, const char *f, const char *chave) {
  char alvo[16];
  const char *q = p;
  size_t L;
  snprintf(alvo, sizeof alvo, "\"%s\"", chave);
  L = strlen(alvo);
  while ((q = strstr(q, alvo)) && q < f) {
    const char *r = q + L;
    while (*r == ' ') r++;
    if (*r == ':') {
      r++;
      while (*r == ' ') r++;
      if (*r == '{') return r;
    }
    q += L;
  }
  return NULL;
}

// An element of the raw answer: where it is and when it was added. Sorting
// these and parsing only the winners keeps a 400-title watchlist from costing
// 400 CatItem (~16 KB each) on a TV with a tight memory ceiling.
typedef struct { const char *p, *f; long long quando; } TkElem;

static int tkElemMaisNovo(const void *a, const void *b) {
  long long x = ((const TkElem *)a)->quando, y = ((const TkElem *)b)->quando;
  return x < y ? 1 : x > y ? -1 : 0;
}

static long long tkElemQuando(const char *p, const char *f) {
  char quando[40] = "";
  const char *b = blocoMidia(p, f, "movie");
  const char *bs = blocoMidia(p, f, "show");
  if (!b || (bs && bs < b)) b = bs;
  if (!b) b = f;
  // Only the element's own keys, which Trakt writes BEFORE the movie/show.
  if (!js_texto(p, b, "listed_at", quando, sizeof quando))
    if (!js_texto(p, b, "last_collected_at", quando, sizeof quando))
      js_texto(p, b, "collected_at", quando, sizeof quando);
  return quando[0] ? js_ms_iso(quando) : 0;
}

// One element -> CatItem. `elemEhMidia` = the element itself is the movie/show
// (recommendations); otherwise the object sits under "movie"/"show".
static int tkFilItem(const char *p, const char *f, const char *tipoPadrao,
                     int elemEhMidia, CatItem *d) {
  const char *b = NULL, *fb;
  const char *tipo = tipoPadrao;
  char imdb[24] = "";
  memset(d, 0, sizeof *d);
  if (elemEhMidia) b = p;
  else {
    const char *bm = blocoMidia(p, f, "movie"), *bs = blocoMidia(p, f, "show");
    if (bm && (!bs || bm < bs)) { b = bm; tipo = "movie"; }
    else if (bs)                { b = bs; tipo = "series"; }
  }
  if (!b) return 0;
  fb = js_fim(b);
  if (!fb || fb > f) fb = f;
  { const char *ids = blocoMidia(b, fb, "ids");
    if (ids) js_texto(ids, js_fim(ids), "imdb", imdb, sizeof imdb); }
  if (strncmp(imdb, "tt", 2)) return 0;
  if (!js_texto_raiz_em(b, fb, "title", d->titulo, sizeof d->titulo) || !d->titulo[0])
    return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
  snprintf(d->tipo, sizeof d->tipo, "%s", tipo);
  // The real age rating when Trakt has one; doBlocoTrakt only fills a default.
  js_texto_raiz_em(b, fb, "certification", d->classificacao, sizeof d->classificacao);
  doBlocoTrakt(d, b, fb, tipo);
  // Same art rule as everywhere else on the Home: metahub when Trakt sent none.
  arte_metahub_preencher(d);
  return 1;
}

int trakt_fileira(const char *qual, const char *tipo, CatItem *saida, int max,
                  int *respondeu) {
  const char *cab[4];
  char aut[200], chave[140], url[320], *corpo;
  const char *p;
  int serie = tipo && !strcmp(tipo, "series"), recs = 0, ordenar = 0;
  int n = 0, ne = 0, capE = 64, k;
  TkElem *el;
  if (respondeu) *respondeu = 0;
  if (!ligado || !qual || max <= 0) return 0;
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", cliente);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;

  if (!strcmp(qual, "watchlist") || !strcmp(qual, "collection")) {
    // The whole list, sorted here: the API's default is the owner's manual
    // rank, and a Home row reads as "what I saved lately".
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s?extended=full",
             qual, serie ? "shows" : "movies");
    ordenar = 1;
  } else if (!strcmp(qual, "recommendations")) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/recommendations/%s?limit=%d&ignore_collected=true"
             "&ignore_watchlisted=true&extended=full",
             serie ? "shows" : "movies", max > 100 ? 100 : max);
    recs = 1;
  } else if (!strncmp(qual, "list:", 5) && qual[5]) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/users/me/lists/%s/items/movie,show?extended=full",
             qual + 5);
  } else return 0;

  corpo = rede_baixar_com(url, 20, cab);
  if (!corpo) {
    printf("[trakt] fileira %s/%s: sem resposta\n", qual, tipo ? tipo : "");
    fflush(stdout);
    return 0;
  }
  if (respondeu) *respondeu = 1;
  el = malloc(sizeof *el * (size_t)capE);
  if (!el) { free(corpo); return 0; }
  for (p = js_raiz_array(corpo); p; ) {
    const char *f = js_fim(p);
    if (!f) break;
    if (ne == capE) {
      TkElem *maior = realloc(el, sizeof *el * (size_t)(capE * 2));
      if (!maior) break;
      el = maior; capE *= 2;
    }
    el[ne].p = p; el[ne].f = f;
    el[ne].quando = ordenar ? tkElemQuando(p, f) : 0;
    ne++;
    p = js_prox(f);
  }
  if (ordenar && ne > 1) qsort(el, (size_t)ne, sizeof *el, tkElemMaisNovo);
  for (k = 0; k < ne && n < max; k++) {
    int dup = 0, j;
    if (!tkFilItem(el[k].p, el[k].f, serie ? "series" : "movie", recs, &saida[n]))
      continue;
    for (j = 0; j < n && !dup; j++) if (!strcmp(saida[j].imdb, saida[n].imdb)) dup = 1;
    if (dup) continue;
    if (!strcmp(qual, "watchlist")) saida[n].naLista = 1;
    if (!strcmp(qual, "collection")) saida[n].naColecao = 1;
    n++;
  }
  free(el);
  free(corpo);
  printf("[trakt] fileira %s/%s: %d de %d\n", qual, tipo ? tipo : "", n, ne);
  fflush(stdout);
  return n;
}

static pthread_mutex_t tkListasTrava = PTHREAD_MUTEX_INITIALIZER;
static TraktListaInfo tkListas[TRAKT_LISTAS_MAX];
static int tkNListas = -1;
static time_t tkListasQuando;
static char tkListasDono[128];

int trakt_listas_pessoais(TraktListaInfo *v, int max) {
  const char *cab[4];
  char aut[200], chave[140], *corpo;
  const char *p;
  TraktListaInfo novas[TRAKT_LISTAS_MAX];
  int n = 0, r;
  if (!ligado || !v || max <= 0) return 0;
  pthread_mutex_lock(&tkListasTrava);
  if (tkNListas >= 0 && time(NULL) - tkListasQuando < 600 &&
      !strcmp(tkListasDono, token)) {
    r = tkNListas < max ? tkNListas : max;
    memcpy(v, tkListas, sizeof *v * (size_t)r);
    pthread_mutex_unlock(&tkListasTrava);
    return r;
  }
  pthread_mutex_unlock(&tkListasTrava);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", token);
  snprintf(chave, sizeof chave, "trakt-api-key: %s", cliente);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;
  corpo = rede_baixar_com("https://api.trakt.tv/users/me/lists", 12, cab);
  if (!corpo) {
    // Keep showing the last good answer instead of dropping the rows.
    pthread_mutex_lock(&tkListasTrava);
    r = tkNListas > 0 ? (tkNListas < max ? tkNListas : max) : 0;
    if (r) memcpy(v, tkListas, sizeof *v * (size_t)r);
    pthread_mutex_unlock(&tkListasTrava);
    return r;
  }
  for (p = js_raiz_array(corpo); p && n < TRAKT_LISTAS_MAX; ) {
    const char *f = js_fim(p), *ids;
    if (!f) break;
    memset(&novas[n], 0, sizeof novas[n]);
    js_texto_raiz_em(p, f, "name", novas[n].nome, sizeof novas[n].nome);
    novas[n].itens = (int)js_num(p, f, "item_count", 0);
    ids = blocoMidia(p, f, "ids");
    if (ids) {
      long long id = (long long)js_num(ids, js_fim(ids), "trakt", 0);
      if (id > 0) snprintf(novas[n].id, sizeof novas[n].id, "%lld", id);
    }
    if (novas[n].id[0] && novas[n].nome[0]) n++;
    p = js_prox(f);
  }
  free(corpo);
  pthread_mutex_lock(&tkListasTrava);
  memcpy(tkListas, novas, sizeof *novas * (size_t)n);
  tkNListas = n;
  tkListasQuando = time(NULL);
  snprintf(tkListasDono, sizeof tkListasDono, "%s", token);
  pthread_mutex_unlock(&tkListasTrava);
  printf("[trakt] listas pessoais: %d\n", n);
  fflush(stdout);
  r = n < max ? n : max;
  memcpy(v, novas, sizeof *v * (size_t)r);
  return r;
}

// ---------------------------------------------------------------- library
// FINISHED SERIES. Roro (06/12): "Why is Stranger Things in my library when
// it is marked as completely finished in my Trakt?" The Saved tab mixes the
// Trakt watchlist, the Nuvio account library and titles saved on this TV, and
// none of those forget a show once it is watched. The Library now asks Trakt's
// own /progress/watched (the same body Continue watching uses, same cache) and
// hides a series whose completed >= aired. Answers live for 15 minutes.
#define TK_CONC_MAX 256
#define TK_CONC_VALIDADE 900
// resposta: 0 unknown, 1 finished, 2 not finished, 3 never watched on Trakt.
// pendente: queued/asking. aired/feitos: the /progress/watched counts.
typedef struct { char imdb[24]; int resposta, pendente; time_t quando; int aired, feitos; } TkConc;
static TkConc conc[TK_CONC_MAX];
static int nConc;
static volatile unsigned concGeracao;
static int concFioVivo;
static pthread_mutex_t concTrava = PTHREAD_MUTEX_INITIALIZER;
typedef struct { char imdb[24]; long long traktId, vistoMs; } TkVista;
static TkVista *vistas;     // only the worker thread touches these three
static int nVistas;
static time_t vistasEm;
// The watched-shows list for the Schedule (trakt_series_vistas), most recent
// first, copied under concTrava. querVistas asks the worker for a refresh.
static TkVista *snap;
static int nSnap, querVistas;
static time_t snapEm;
static int vistaMaisNova(const void *a, const void *b) {
  long long x = ((const TkVista *)a)->vistoMs, y = ((const TkVista *)b)->vistoMs;
  return x < y ? 1 : x > y ? -1 : 0;
}

static void concVistas(const char *const *cab) {
  if (vistas && time(NULL) - vistasEm < TK_CONC_VALIDADE) return;
  char *corpo = trakt_baixar_paginas("https://api.trakt.tv/sync/watched/shows", 250, cab);
  if (!corpo) return;
  int cap = 0, n = 0;
  for (const char *p = js_raiz_array(corpo); p; p = js_prox(js_fim(p))) cap++;
  TkVista *nv = calloc(cap ? cap : 1, sizeof *nv);
  if (!nv) { free(corpo); return; }
  for (const char *p = js_raiz_array(corpo); p && n < cap; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *sh = strstr(p, "\"show\"");
    char quando[40] = "";
    if (!sh || sh > f) continue;
    const char *ids = strstr(sh, "\"ids\"");
    if (!ids || ids > f) continue;
    const char *io = strchr(ids, '{'), *iff = js_fim(io);
    nv[n].traktId = (long long)js_num(io, iff, "trakt", 0);
    js_texto(io, iff, "imdb", nv[n].imdb, sizeof nv[n].imdb);
    js_texto(p, f, "last_watched_at", quando, sizeof quando);
    nv[n].vistoMs = quando[0] ? js_ms_iso(quando) : 0;
    if (nv[n].traktId > 0 && nv[n].imdb[0]) n++;
  }
  free(corpo);
  free(vistas);
  vistas = nv; nVistas = n; vistasEm = time(NULL);
  { TkVista *c = malloc((size_t)(n ? n : 1) * sizeof *c);
    if (c) {
      memcpy(c, nv, (size_t)n * sizeof *c);
      qsort(c, (size_t)n, sizeof *c, vistaMaisNova);
      pthread_mutex_lock(&concTrava);
      free(snap); snap = c; nSnap = n; snapEm = time(NULL);
      concGeracao++;
      pthread_mutex_unlock(&concTrava);
    } }
}

// 1 finished, 2 not, 3 never watched, 0 could not tell (network).
static int concResponder(const char *const *cab, const char *imdb, int *aired, int *feitos) {
  concVistas(cab);
  if (!vistas) return 0;
  for (int i = 0; i < nVistas; i++) {
    if (strcmp(vistas[i].imdb, imdb)) continue;
    const char *corpo = progressoEmCache(vistas[i].traktId, vistas[i].vistoMs);
    if (!corpo) {
      char url[200];
      snprintf(url, sizeof url, "https://api.trakt.tv/shows/%lld/progress/watched?hidden=false&specials=false&count_specials=false", vistas[i].traktId);
      char *b = rede_baixar_com(url, 15, cab);
      if (!b) return 0;
      corpo = guardarProgresso(vistas[i].traktId, vistas[i].vistoMs, imdb, b);
    }
    const char *fim = js_fim(corpo);
    *aired = (int)js_num(corpo, fim, "aired", 0);
    *feitos = (int)js_num(corpo, fim, "completed", 0);
    return (*aired > 0 && *feitos >= *aired) ? 1 : 2;
  }
  return 3;                                 // never watched on Trakt
}

static void *fioConcluidos(void *arg) {
  (void)arg;
  for (;;) {
    char imdb[24] = "";
    int aired = 0, feitos = 0;
    pthread_mutex_lock(&concTrava);
    if (querVistas) {
      const char *cab[4]; char aut[200], chave[140];
      pthread_mutex_unlock(&concTrava);
      if (trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) {
        vistasEm = 0;                       // force: someone asked for a fresh list
        concVistas(cab);
      }
      pthread_mutex_lock(&concTrava);
      querVistas = 0;
      if (!snap) snapEm = time(NULL);       // failed: don't ask again for 15 min
    }
    for (int i = 0; i < nConc; i++)
      if (conc[i].pendente == 1) { snprintf(imdb, sizeof imdb, "%s", conc[i].imdb); conc[i].pendente = 2; break; }
    if (!imdb[0]) { concFioVivo = 0; pthread_mutex_unlock(&concTrava); break; }
    pthread_mutex_unlock(&concTrava);
    const char *cab[4]; char aut[200], chave[140];
    int r = trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave) ? concResponder(cab, imdb, &aired, &feitos) : 2;
    pthread_mutex_lock(&concTrava);
    for (int i = 0; i < nConc; i++) if (!strcmp(conc[i].imdb, imdb)) {
      conc[i].pendente = 0;
      // A network failure keeps the old answer and retries in a minute, so a
      // dead connection doesn't spin this thread.
      conc[i].quando = r ? time(NULL) : time(NULL) - TK_CONC_VALIDADE + 60;
      if (r && (r != conc[i].resposta || aired != conc[i].aired || feitos != conc[i].feitos)) {
        conc[i].resposta = r; conc[i].aired = aired; conc[i].feitos = feitos; concGeracao++;
      }
      break;
    }
    pthread_mutex_unlock(&concTrava);
  }
  return NULL;
}

static int serieConsulta(const char *imdb, int *aired, int *feitos) {
  int r, i;
  char base[24];
  if (!ligado || !imdb || strncmp(imdb, "tt", 2)) return 0;
  snprintf(base, sizeof base, "%s", imdb);
  char *dp = strchr(base, ':'); if (dp) *dp = 0;
  pthread_mutex_lock(&concTrava);
  for (i = 0; i < nConc; i++) if (!strcmp(conc[i].imdb, base)) break;
  if (i == nConc) {
    if (nConc < TK_CONC_MAX) nConc++;
    else {
      i = -1;
      for (int k = 0; k < nConc; k++) if (!conc[k].pendente && (i < 0 || conc[k].quando < conc[i].quando)) i = k;
      if (i < 0) { pthread_mutex_unlock(&concTrava); return 0; }
    }
    memset(&conc[i], 0, sizeof conc[i]);
    snprintf(conc[i].imdb, sizeof conc[i].imdb, "%s", base);
    conc[i].pendente = 1;
  } else if (!conc[i].pendente && time(NULL) - conc[i].quando > TK_CONC_VALIDADE) {
    conc[i].pendente = 1;                   // refresh, keeping the old answer meanwhile
  }
  r = conc[i].resposta;
  if (aired) *aired = conc[i].aired;
  if (feitos) *feitos = conc[i].feitos;
  if (conc[i].pendente == 1 && !concFioVivo) {
    pthread_t t;
    if (pthread_create(&t, NULL, fioConcluidos, NULL) == 0) { pthread_detach(t); concFioVivo = 1; }
  }
  pthread_mutex_unlock(&concTrava);
  return r;
}

int trakt_serie_concluida(const char *imdb) { return serieConsulta(imdb, NULL, NULL) == 1; }

int trakt_serie_progresso(const char *imdb, int *aired, int *feitos) {
  int a = 0, f = 0, r = serieConsulta(imdb, &a, &f);
  if (aired) *aired = a;
  if (feitos) *feitos = f;
  return r;
}

int trakt_series_vistas(char (*saida)[24], int max, int dias) {
  int n = 0;
  long long corte = ((long long)time(NULL) - (long long)dias * 86400) * 1000;
  if (!ligado) return -1;
  pthread_mutex_lock(&concTrava);
  if (!querVistas && (!snapEm || time(NULL) - snapEm > TK_CONC_VALIDADE)) {
    querVistas = 1;
    if (!concFioVivo) {
      pthread_t t;
      if (pthread_create(&t, NULL, fioConcluidos, NULL) == 0) { pthread_detach(t); concFioVivo = 1; }
    }
  }
  if (!snap) { pthread_mutex_unlock(&concTrava); return -1; }
  for (int i = 0; i < nSnap && n < max; i++)
    if (snap[i].vistoMs >= corte) snprintf(saida[n++], 24, "%s", snap[i].imdb);
  pthread_mutex_unlock(&concTrava);
  return n;
}

unsigned trakt_concluidos_geracao(void) { return concGeracao; }
