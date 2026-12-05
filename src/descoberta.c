#include "descoberta.h"
#include "idioma.h"
#include "ajustes.h"
#include "catordem.h"
#include "cotacat.h"
#include "fileiras.h"
#include "homeestado.h"
#include "sessao.h"
#include "perfis.h"
#include "colecoes.h"
#include "marco.h"
#include <SDL2/SDL.h>
#include "catalogo.h"
#include "seriealias.h"
#include "addons.h"
#include "rede.h"
#include "nuvem.h"
#include "cwordem.h"
#include "js.h"
#include "trakt.h"
#include "simkl.h"
#include "progresso.h"
#include "artereserva.h"
#include <stdint.h>   /* uintptr_t: the generation travels in the thread argument */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#define CINEMETA "https://v3-cinemeta.strem.io"
#define TMDB     "https://api.themoviedb.org/3"

// "2026-07-29" -> "29 de julho de 2026". Web format, which uses
// `toLocaleDateString(undefined, {month:"long", day:"numeric", year:"numeric"})`
// (metaDetailsScreen.js:1387); the numeric format that was here before was
// the port's invention. Input that doesn't match the ISO pattern comes out as
// it came in, not empty: better to show the raw date than swallow the data.
void desc_data_extenso(const char *iso, char *dst, size_t tam) {
  static const char *MES[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (!iso || !dst || tam == 0) { if (dst && tam) dst[0] = 0; return; }
  if (strlen(iso) >= 10 && iso[4] == '-') {
    int mes = (iso[5] - '0') * 10 + (iso[6] - '0');
    int dia = (iso[8] - '0') * 10 + (iso[9] - '0');
    if (mes >= 1 && mes <= 12) {
      snprintf(dst, tam, i18n("%d de %s de %c%c%c%c"),
               dia, i18n(MES[mes - 1]), iso[0], iso[1], iso[2], iso[3]);
      return;
    }
    snprintf(dst, tam, "%c%c%c%c", iso[0], iso[1], iso[2], iso[3]);
    return;
  }
  snprintf(dst, tam, "%s", iso);
}


// TMDB key, in art/tmdb.txt. The owner's SECRET (it came out of the web app's
// dist/nuvio.env.js) — do not version it. Without it the cast stays names
// only.
static char tmdbChave[64];
static char dirArteDesc[512];

void desc_tmdb_definir(const char *chave) {
  if (!chave || !*chave) return;
  // Every call here is to API v3 (?api_key=). The account may bring a v4 token
  // (JWT "eyJ...", ~200 characters): put in api_key it gives 401 on everything
  // — MEASURED on the TV — and doesn't even fit the field. The package key
  // stays.
  if (strlen(chave) != 32 || !strncmp(chave, "eyJ", 3)) { printf("[desc] tmdb: chave da conta nao e v3, ignorada\n"); return; }
  snprintf(tmdbChave, sizeof tmdbChave, "%s", chave);
  printf("[desc] tmdb: chave da conta\n");
  fflush(stdout);
}

void desc_tmdb(const char *dirArte) {
  char caminho[600];
  FILE *f;
  snprintf(dirArteDesc, sizeof dirArteDesc, "%s", dirArte ? dirArte : ".");
  // The PACKAGE key, as the web app does (TMDB_API_KEY from local.properties
  // becomes config.js at build time). Without it, anyone who hadn't saved their
  // own key in the account was left with no cast, details, collection or
  // ratings — and almost nobody saves one. The account's, when it exists, still
  // wins (desc_tmdb_definir comes later).
#ifdef NV_TMDB_API_KEY
  if (!tmdbChave[0] && sizeof(NV_TMDB_API_KEY) > 1) { snprintf(tmdbChave, sizeof tmdbChave, "%s", NV_TMDB_API_KEY); printf("[desc] tmdb: chave do pacote\n"); }
#endif
  snprintf(caminho, sizeof caminho, "%s/tmdb.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) return;
  if (fgets(tmdbChave, sizeof tmdbChave, f)) {
    char *fim = tmdbChave + strlen(tmdbChave);
    while (fim > tmdbChave && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
  }
  fclose(f);
  printf("[desc] tmdb %s\n", tmdbChave[0] ? "ok" : "ausente");
}

// SINGLE GATE for TMDB. Every request to api.themoviedb.org goes through
// here, so the account's "tmdb_enabled" (Settings -> Integrations) cuts
// EVERYTHING at once — cast with photo, details, trailers, collection, the
// vertudo collection sources — without each consumer having to ask again.
// "" makes all the key `if`s fall through.
const char *desc_chave_tmdb(void) {
  return ajustes_tmdb_ligado() ? tmdbChave : "";
}
// THE ARTWORK FALLBACK IS NOT AN INTEGRATION (#67, 20/09/2026): the "TMDB"
// setting turns on cast, details, ratings — enrichment. The fallback only
// fetches the SAME image that metahub didn't deliver, and whoever comes from
// the web app has that setting off by default (there it is opt-in): with the
// fallback behind the setting, the reporter's library was still without
// posters after 1.3.2. Raw key, without going through the setting.
const char *desc_chave_tmdb_reserva(void) { return tmdbChave; }

// strstr that does NOT go past `fim`. The BR region object ends before the
// other regions in TMDB's response; searching rent/buy in the whole body
// would pick up another region's provider when BR had none.
// Genre name in Portuguese. Cinemeta ALWAYS returns genres in English, and
// they showed up raw in a Portuguese interface — "Filme · Action ·
// Adventure" next to a translated "Programa de TV". It isn't a matter of
// taste: it's an i18n bug visible on every row and every detail screen.
//
// A table and not a lookup: the set of Stremio genres is closed and small,
// and a network trip per title to translate two words would be absurd.
// A genre outside the table comes out as it came in — better English than a
// hole.
const char *desc_genero_pt(const char *g) {
  // English interface: Cinemeta's genre IS already English, and translating to
  // Portuguese just so there's no way back would be the bug in reverse.
  if (ajustes_idioma_ingles()) return g;
  static const struct { const char *en, *pt; } T[] = {
    { "Action",      "Ação" },          { "Adventure",   "Aventura" },
    { "Animation",   "Animação" },      { "Biography",   "Biografia" },
    { "Comedy",      "Comédia" },       { "Crime",       "Crime" },
    { "Documentary", "Documentário" },  { "Drama",       "Drama" },
    { "Family",      "Família" },       { "Fantasy",     "Fantasia" },
    { "Film-Noir",   "Noir" },          { "Game-Show",   "Game show" },
    { "History",     "História" },      { "Horror",      "Terror" },
    { "Music",       "Música" },        { "Musical",     "Musical" },
    { "Mystery",     "Mistério" },      { "News",        "Notícias" },
    { "Reality-TV",  "Reality" },       { "Romance",     "Romance" },
    { "Sci-Fi",      "Ficção científica" },
    { "Science Fiction", "Ficção científica" },
    { "Short",       "Curta" },         { "Sport",       "Esporte" },
    { "Talk-Show",   "Talk show" },     { "Thriller",    "Suspense" },
    { "War",         "Guerra" },        { "Western",     "Faroeste" },
    { "Kids",        "Infantil" },      { "Soap",        "Novela" },
    { "Adult",       "Adulto" },
  };
  size_t i;
  if (!g || !*g) return "";
  for (i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcasecmp(g, T[i].en)) return T[i].pt;
  return g;
}

static const char *ate(const char *ini, const char *fim, const char *agulha) {
  size_t n = strlen(agulha);
  for (; ini && ini + n <= fim; ini++)
    if (*ini == agulha[0] && memcmp(ini, agulha, n) == 0) return ini;
  return NULL;
}

// The texture decoder only works with raster (png/jpg/webp/gif); a .svg path
// downloads and dies in "resposta nao e imagem". The suffix is enough: TMDB
// and the addons send the clean file name, without a query.
static int ehSvg(const char *s) {
  size_t n = s ? strlen(s) : 0;
  return n > 4 && !strcmp(s + n - 4, ".svg");
}

// First provider of the `chave` array inside [ini,fim): name and logo in
// TMDB's w92 format. flatrate/rent/buy are arrays of providers; the first one
// is the main one in practice (TMDB sorts by local relevance).
static int provedorEntre(const char *ini, const char *fim, const char *chave,
                         char *nome, size_t nNome, char *logo, size_t nLogo) {
  const char *k = ate(ini, fim, chave);
  const char *item = k ? strchr(k, '{') : NULL;
  if (!item || item >= fim) return 0;
  const char *fi = js_fim(item);
  if (fi > fim) fi = fim;
  char caminho[128] = "";
  if (!js_texto(item, fi, "provider_name", nome, nNome)) return 0;
  if (js_texto(item, fi, "logo_path", caminho, sizeof caminho) &&
      caminho[0] == '/' && !ehSvg(caminho))
    snprintf(logo, nLogo, "https://image.tmdb.org/t/p/w92%s", caminho);
  return 1;
}

// Fills in the cast's photo and character. Cinemeta gives only the NAME; the
// character and the portrait come from TMDB, which needs two trips: find its
// id from the IMDb id and only then ask for the credits.
static void fotosDoElenco(CatItem *d, const char *imdbSerie, int serie) {
  char url[400], *corpo;
  const char *chave;
  long idTmdb = 0;
  char logoAntes[512];
  logoAntes[0] = 0;
  if (d->logo[0]) snprintf(logoAntes, sizeof logoAntes, "%s", d->logo);
  if (!d->nElenco) return;
  chave = desc_chave_tmdb();            // "" with the integration off
  if (!chave[0]) return;
  idTmdb = d->tmdb;
  if (!idTmdb) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             TMDB, imdbSerie, chave);
    corpo = rede_baixar(url, 20);
    if (!corpo) return;
    { const char *vet = serie ? "tv_results" : "movie_results";
      const char *p = js_array(corpo, NULL, vet);
      if (p) idTmdb = (long)js_num(p, js_fim(p), "id", 0); }
    free(corpo);
  }
  if (!idTmdb) return;
  d->tmdb = idTmdb;

  // TITLE AND SYNOPSIS IN THE INTERFACE LANGUAGE.
  //
  // The title the screen showed came from the addon's CATALOG — Cinemeta and
  // the like answer in English and have no language parameter. That is: the
  // app in Portuguese, with TMDB configured in Portuguese, showed "Motor City"
  // and the synopsis in English, and no setting could change that because
  // there was no path. That's issue #8. Here there is one: the TMDB id was
  // just resolved above, so localizing costs ONE more request in a function
  // that already makes three — and it runs once per OPENED title, in its own
  // thread, not per home card.
  //
  // js_texto_raiz and not js_texto: in a /tv response "name" appears inside
  // created_by[], genres[], networks[] and seasons[], and the first ones come
  // BEFORE the root "name" in the order TMDB emits — the raw read would bring
  // a GENRE in place of the series title. Same thing with "overview" and the
  // seasons.
  //
  // AN EMPTY FIELD DOES NOT REPLACE: TMDB answers 200 with "" in the title and
  // synopsis when nobody translated that movie, and swapping the English for
  // empty would leave the screen WITHOUT a title. A missing translation keeps
  // showing the original, which is the honest behavior.
  // "Title and synopsis" is `tmdb_use_basic_info`: off, the text stays the
  // addon catalog's — and the cast (just below) follows `tmdb_use_credits`.
  // "Localized artwork" (`tmdb_use_artwork`) comes in the SAME request via
  // append_to_response=images: the title logo in the configured language
  // replaces the catalog's, which is almost always Cinemeta's English.
  if (ajustes_tmdb_basico() || ajustes_tmdb_arte()) {
    char incImg[64] = "";
    if (ajustes_tmdb_arte())
      // include_image_language accepts the list; "%.2s" of "pt-BR" gives "pt".
      snprintf(incImg, sizeof incImg,
               "&append_to_response=images&include_image_language=%.2s,null,en",
               desc_tmdb_idioma());
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s%s",
             TMDB, serie ? "tv" : "movie", idTmdb, chave, desc_tmdb_idioma(),
             incImg);
    corpo = rede_baixar(url, 20);
    if (corpo) {
      // Keeps TMDB's own backdrop as a separate variant. The catalog
      // still drives the effective art by default; the hero choice can
      // ask for this source without making another query.
      { char fundo[160] = "";
        if (js_texto_raiz(corpo, "backdrop_path", fundo, sizeof fundo) &&
            fundo[0] == '/')
          snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
                   "https://image.tmdb.org/t/p/w1280%s", fundo); }
      if (ajustes_tmdb_basico()) {
        char t[160], sin[900];
        if (js_texto_raiz(corpo, serie ? "name" : "title", t, sizeof t) && t[0])
          snprintf(d->titulo, sizeof d->titulo, "%s", t);
        if (js_texto_raiz(corpo, "overview", sin, sizeof sin) && sin[0])
          snprintf(d->sinopse, sizeof d->sinopse, "%s", sin);
      }
      if (ajustes_tmdb_arte()) {
        // images.logos[]: prefers the one in the configured language; failing that,
        // the one with no language (iso_639_1 null reads as "") or English.
        // Empty does not replace — same rule as the title, a logo that didn't
        // come doesn't erase the current one.
        // SVG DOES NOT REPLACE EITHER: TMDB has .svg logos and the decoder
        // only works with raster — a svg file_path stored in d->logo becomes
        // "resposta nao e imagem" in tex and the title is left without art
        // forever (the FALHOU is remembered). Seen in the TV log on 21/09 with
        // /f91b8uWsSaeGRYCj8k73uIFj9pu.svg.
        const char *im = strstr(corpo, "\"images\"");
        const char *imObj = im ? strchr(im, '{') : NULL;
        const char *imFim = imObj ? js_fim(imObj) : NULL;
        const char *p = (imObj && imFim) ? js_array(imObj, imFim, "logos")
                                         : NULL;
        char base[3] = "", local[160] = "", neutro[160] = "", en[160] = "";
        snprintf(base, sizeof base, "%.2s", desc_tmdb_idioma());
        while (p) {
          const char *f = js_fim(p);
          char iso[8] = "", fp[160] = "";
          js_texto(p, f, "iso_639_1", iso, sizeof iso);
          js_texto(p, f, "file_path", fp, sizeof fp);
          if (fp[0] == '/' && !ehSvg(fp)) {
            if      (!strcmp(iso, base)) snprintf(local,  sizeof local,  "%s", fp);
            else if (!iso[0] && !neutro[0]) snprintf(neutro, sizeof neutro, "%s", fp);
            else if (!strcmp(iso, "en") && !en[0]) snprintf(en, sizeof en, "%s", fp);
          }
          p = js_prox(f);
        }
        { const char *esc = local[0] ? local : neutro[0] ? neutro : en;
          if (esc[0])
            snprintf(d->logo, sizeof d->logo,
                     "https://image.tmdb.org/t/p/w500%s", esc); }
        // CLEANS WHAT WAS ALREADY POISONED: a catalog cache item may have come
        // in with a .svg logo (from this function before the filter, or from
        // an addon that sends svg in `logo` — see deMeta). With no possible
        // use, out it goes.
        if (ehSvg(d->logo)) d->logo[0] = 0;
        if (d->logo[0] && d->poster[0] && !strcmp(d->logo, d->poster) &&
            logoAntes[0] && strcmp(logoAntes, d->poster))
          snprintf(d->logo, sizeof d->logo, "%s", logoAntes);
        else if (!d->logo[0] && logoAntes[0] && !ehSvg(logoAntes))
          snprintf(d->logo, sizeof d->logo, "%s", logoAntes);
      }
      free(corpo);
    }
  }

  // Cast with photo and `tmdb_use_credits`. The `free` lives INSIDE the if
  // because the watch/providers just below doesn't depend on it.
  if (ajustes_tmdb_elenco()) {
    snprintf(url, sizeof url, "%s/%s/%ld/credits?api_key=%s",
             TMDB, serie ? "tv" : "movie", idTmdb, chave);
    corpo = rede_baixar(url, 20);
    if (corpo) {
      const char *p = js_array(corpo, NULL, "cast");
      int k = 0;
      while (p && k < d->nElenco) {
        const char *f = js_fim(p);
        char caminhoFoto[128] = "";
        js_texto(p, f, "character", d->elenco[k].papel, sizeof d->elenco[k].papel);
        d->elenco[k].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_texto(p, f, "profile_path", caminhoFoto, sizeof caminhoFoto) &&
            caminhoFoto[0] == '/')
          snprintf(d->elenco[k].foto, sizeof d->elenco[k].foto,
                   "https://image.tmdb.org/t/p/w185%s", caminhoFoto);
        // TMDB returns the cast in the same order of importance as Cinemeta, so
        // matching by position gets it right in practice; matching by name
        // would fail on accents and on names written differently between the
        // two databases.
        k++;
        p = js_prox(f);
      }
      // AND THE LIST GROWS: Cinemeta stops at 3-5 names in `cast` and that is what
      // the row showed (issue #94: "so 3 pessoas no elenco"). `p` is already at
      // the entry after the last enriched one; from here on each entry of
      // TMDB's cast becomes a NEW NAME, up to the vector's cap. Without TMDB
      // on this block doesn't even run — nothing changes for whoever hasn't
      // configured it.
      while (p && d->nElenco < CAT_ELENCO_MAX) {
        const char *f = js_fim(p);
        int k2 = d->nElenco;
        char caminhoFoto[128] = "";
        js_texto(p, f, "name", d->elenco[k2].nome, sizeof d->elenco[k2].nome);
        js_texto(p, f, "character", d->elenco[k2].papel, sizeof d->elenco[k2].papel);
        d->elenco[k2].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_texto(p, f, "profile_path", caminhoFoto, sizeof caminhoFoto) &&
            caminhoFoto[0] == '/')
          snprintf(d->elenco[k2].foto, sizeof d->elenco[k2].foto,
                   "https://image.tmdb.org/t/p/w185%s", caminhoFoto);
        // An entry with no name doesn't become a person in the row: skip without
// counting.
        if (d->elenco[k2].nome[0]) d->nElenco++;
        p = js_prox(f);
      }
      free(corpo);
    }
  }

  // Where to watch. The provLogo/provNome fields existed in CatItem and were
  // NEVER filled in on the dynamic path — the streaming badge was empty on
  // every title. TMDB answers by region; BR is the owner's.
  snprintf(url, sizeof url, "%s/%s/%ld/watch/providers?api_key=%s",
           TMDB, serie ? "tv" : "movie", idTmdb, chave);
  corpo = rede_baixar(url, 20);
  if (corpo) {
    const char *br = strstr(corpo, "\"BR\"");
    if (br) {
      const char *brObj = strchr(br, '{');
      const char *brFim = brObj ? js_fim(brObj) : NULL;
      if (brObj && brFim && brFim > brObj) {
        // flatrate = included in the subscription; rent = rental; buy = purchase.
        // If the title isn't on streaming here, the badge stays empty ON
        // PURPOSE, instead of advertising a rental as if it were catalog.
        provedorEntre(brObj, brFim, "\"flatrate\"",
                      d->provNome, sizeof d->provNome,
                      d->provLogo, sizeof d->provLogo);
        provedorEntre(brObj, brFim, "\"rent\"",
                      d->alugNome, sizeof d->alugNome,
                      d->alugLogo, sizeof d->alugLogo);
        provedorEntre(brObj, brFim, "\"buy\"",
                      d->compNome, sizeof d->compNome,
                      d->compLogo, sizeof d->compLogo);
      }
    }
    free(corpo);
  }
}

// Defined further down, along with the rest of the Stremio meta parsing;
// declared here because the search, just below, builds CatItem from the same
// response.
static int deMeta(const char *ini, const char *fim, const char *tipo, CatItem *d);

// --- SEARCH BY TITLE ---------------------------------------------------------
//
// The search screen only filtered what was already in memory (a strstr over
// the home rows), so searching for something outside the first ~12 lines of
// each catalog found nothing — and the owner saw this as "it's not searching
// everything". It was true: there was no network query at all.
//
// The Stremio protocol exposes search on the same catalog endpoint, with the
// filter in the path: <base>/catalog/<type>/<id>/search=<term>.json. The
// targets come from the manifests of the account's addons; Cinemeta only
// comes in without a catalog addon.
//
// Runs in its OWN THREAD because it blocks (two trips), and the search screen
// can't freeze between one keystroke and the next.
static char     buscaTermo[96];     // termo JA CONSULTADO
static char     buscaPedido[96];    // term the threads must query
static pthread_mutex_t buscaTrava = PTHREAD_MUTEX_INITIALIZER;

// Escapes the term to fit in a URL path. Without this a space or accent
// breaks the request, and "the invite" — two words, the normal case — would
// never reach the server.
static void urlEscapar(const char *s, char *dst, size_t tam) {
  static const char *HEX = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[o++] = (char)c;
    } else {
      dst[o++] = '%'; dst[o++] = HEX[c >> 4]; dst[o++] = HEX[c & 15];
    }
  }
  dst[o] = 0;
}

static int lerBusca(const char *tipo, const char *termo, CatItem *saida,
                    int max) {
  char url[500], esc[300];
  char *corpo;
  const char *p;
  int n = 0;
  urlEscapar(termo, esc, sizeof esc);
  snprintf(url, sizeof url, "%s/catalog/%s/top/search=%s.json",
           CINEMETA, tipo, esc);
  corpo = rede_baixar(url, 20);
  if (!corpo) return 0;
  p = js_array(corpo, NULL, "metas");
  while (p && n < max) {
    const char *f = js_fim(p);
    if (deMeta(p, f, tipo, &saida[n])) n++;
    p = js_prox(f);
  }
  free(corpo);
  return n;
}

// --- SEARCH TARGETS ---------------------------------------------------------
//
// A "target" is a catalog that accepts search. The 2 from Cinemeta only come
// in when there is no active catalog addon; the rest come from the installed
// manifests. In the owner's addons there are 8: Xperience (movie/series),
// AIOStreams TMDB and TVDB (movie/series each) and Akashi TV (movie/series).
//
// Before, only Cinemeta was queried, and that is what the owner saw as "it's
// not searching all the catalogs" — because in fact it wasn't.
#define BUSCA_ALVOS  16
#define BUSCA_POR_ALVO 12          // one row per target, 12 fit on the screen
#define BUSCA_FIOS    3            // how many targets in flight at once

typedef struct {
  // addons_base() aceita ate 599 bytes (URLs configuradas podem conter token).
  char base[600];
  char tipo[8];
  char id[96];
  char titulo[96];
  char addon[64];
} AlvoBusca;

static AlvoBusca alvos[BUSCA_ALVOS];
static int       nAlvos;

// Result PER TARGET, with the generation in which it was obtained. Keeping it
// per target (and not in a single list) is what allows one row per catalog,
// with the origin, and what lets the screen show the first one to answer
// without waiting for the slowest.
static struct {
  CatItem itens[BUSCA_POR_ALVO];
  int     n;
  int     geracao;
} resAlvo[BUSCA_ALVOS];

static int  geracao;            // goes up with each new term
static int  proximoAlvo;        // work queue: next index to query
static int  fiosVivos;

static int temAddonCatalogo(void) {
  for (int i = 0; i < addons_n(); i++)
    if (addons_tem_catalogo(i)) return 1;
  return 0;
}

// Called only with buscaTrava held. The Cinemeta marker stays in the first
// two positions, so it can drop out when the manifest reveals there is an
// addon.
static void buscaCinemetaAdicionar(void) {
  const char *tt[2] = { "movie", "series" };
  const char *rot[2] = { "Filmes", "Séries" };
  if (nAlvos > BUSCA_ALVOS - 2) return;
  memmove(alvos + 2, alvos, sizeof *alvos * (size_t)nAlvos);
  nAlvos += 2;
  for (int i = 0; i < 2; i++) {
    AlvoBusca *a = &alvos[i];
    snprintf(a->base, sizeof a->base, "%s", CINEMETA);
    snprintf(a->tipo, sizeof a->tipo, "%s", tt[i]);
    snprintf(a->id, sizeof a->id, "%s", "top");
    snprintf(a->titulo, sizeof a->titulo, "%s", rot[i]);
    snprintf(a->addon, sizeof a->addon, "%s", "Cinemeta");
  }
}

static void buscaAlvosInvalidar(void) {
  geracao++;
  buscaPedido[0] = buscaTermo[0] = 0;
  proximoAlvo = 0;
  memset(resAlvo, 0, sizeof resAlvo);
}

// The capability stays optimistic until addons_manifesto_lido. Checks again
// after the manifests so a streams-only addon doesn't suppress the fallback.
static void buscaCinemetaConciliar(int catalogoDeclarado) {
  pthread_mutex_lock(&buscaTrava);
  int tem = nAlvos >= 2 && !strcmp(alvos[0].addon, "Cinemeta") &&
            !strcmp(alvos[1].addon, "Cinemeta");
  // Some manifests declare catalogs[] without listing "catalog" in resources.
  // The effective list and the searchable targets also count as a catalog
  // addon.
  int deve = !(catalogoDeclarado || temAddonCatalogo() ||
               nAlvos > (tem ? 2 : 0));
  if (deve != tem) {
    if (deve) buscaCinemetaAdicionar();
    else {
      memmove(alvos, alvos + 2, sizeof *alvos * (size_t)(nAlvos - 2));
      nAlvos -= 2;
    }
    buscaAlvosInvalidar();
  }
  pthread_mutex_unlock(&buscaTrava);
}

void desc_alvos_busca_zerar(void) {
  pthread_mutex_lock(&buscaTrava);
  // Whoever is already on the search screen must discard the answer from the
  // old list and query the new targets with the same term.
  buscaAlvosInvalidar();
  // Cinemeta is only a fallback for an account with no active catalog addon.
  // With Xperience (or another catalog), search belongs to the installed
  // addons; including Cinemeta mixed its results with theirs and suggested an
  // origin the user didn't choose.
  nAlvos = 0;
  if (!temAddonCatalogo()) buscaCinemetaAdicionar();
  pthread_mutex_unlock(&buscaTrava);
}

void desc_alvo_busca(const char *base, const char *tipo, const char *id,
                     const char *titulo, const char *addon) {
  pthread_mutex_lock(&buscaTrava);
  for (int i = 0; i < nAlvos; i++)
    if (!strcmp(alvos[i].base, base ? base : "") &&
        !strcmp(alvos[i].tipo, tipo ? tipo : "") &&
        !strcmp(alvos[i].id, id ? id : "")) {
      pthread_mutex_unlock(&buscaTrava);
      return;
    }
  // A truncated URL would make every search of this addon fail silently.
  if (!base || strlen(base) >= sizeof alvos[0].base) {
    pthread_mutex_unlock(&buscaTrava);
    return;
  }
  // A real catalog replaces the fallback immediately, even while the manifests
  // are loading. Don't mix Cinemeta with the account's addon.
  if (nAlvos >= 2 && !strcmp(alvos[0].addon, "Cinemeta") &&
      !strcmp(alvos[1].addon, "Cinemeta")) {
    memmove(alvos, alvos + 2, sizeof *alvos * (size_t)(nAlvos - 2));
    nAlvos -= 2;
  }
  if (nAlvos < BUSCA_ALVOS) {
    AlvoBusca *a = &alvos[nAlvos++];
    snprintf(a->base,   sizeof a->base,   "%s", base ? base : "");
    snprintf(a->tipo,   sizeof a->tipo,   "%s", tipo ? tipo : "");
    snprintf(a->id,     sizeof a->id,     "%s", id ? id : "");
    snprintf(a->titulo, sizeof a->titulo, "%s", titulo ? titulo : "");
    snprintf(a->addon,  sizeof a->addon,  "%s", addon ? addon : "");
    buscaAlvosInvalidar();
  }
  pthread_mutex_unlock(&buscaTrava);
}

// Consulta UM alvo. Devolve quantos itens leu.
static int consultarAlvo(const AlvoBusca *a, const char *termo,
                         CatItem *saida, int max) {
  char url[1200], esc[300];
  char *corpo;
  const char *p;
  int n = 0;
  urlEscapar(termo, esc, sizeof esc);
  if (snprintf(url, sizeof url, "%s/catalog/%s/%s/search=%s.json",
               a->base, a->tipo, a->id, esc) >= (int)sizeof url)
    return 0;
  // 6 s per target, like the web (SEARCH_CATALOG_TIMEOUT 6500). A slow addon
  // doesn't freeze the screen: its row only appears when it arrives, and the
  // others are already there.
  corpo = rede_baixar(url, 6);
  if (!corpo) return 0;
  p = js_array(corpo, NULL, "metas");
  while (p && n < max) {
    const char *f = js_fim(p);
    if (deMeta(p, f, a->tipo, &saida[n])) n++;
    p = js_prox(f);
  }
  free(corpo);
  return n;
}

static void *fioBusca(void *arg) {
  (void)arg;
  for (;;) {
    AlvoBusca a;
    char termo[96];
    int meu, g;
    CatItem achados[BUSCA_POR_ALVO];
    int n;

    pthread_mutex_lock(&buscaTrava);
    if (proximoAlvo >= nAlvos || !buscaPedido[0]) {
      fiosVivos--;
      pthread_mutex_unlock(&buscaTrava);
      return NULL;
    }
    meu = proximoAlvo++;
    a = alvos[meu];
    g = geracao;
    snprintf(termo, sizeof termo, "%s", buscaPedido);
    pthread_mutex_unlock(&buscaTrava);

    n = consultarAlvo(&a, termo, achados, BUSCA_POR_ALVO);

    pthread_mutex_lock(&buscaTrava);
    // Old generation = the owner typed something else while this was coming back.
    // The result was born obsolete; discarding is cheaper than showing and
    // swapping.
    if (g == geracao) {
      memcpy(resAlvo[meu].itens, achados, sizeof(CatItem) * (size_t)n);
      resAlvo[meu].n = n;
      resAlvo[meu].geracao = g;
      snprintf(buscaTermo, sizeof buscaTermo, "%s", termo);
    }
    pthread_mutex_unlock(&buscaTrava);
  }
}

void desc_buscar(const char *termo) {
  int k, faltam;
  if (!termo) return;
  pthread_mutex_lock(&buscaTrava);
  if (!strcmp(termo, buscaPedido)) { pthread_mutex_unlock(&buscaTrava); return; }
  snprintf(buscaPedido, sizeof buscaPedido, "%s", termo);
  geracao++;
  proximoAlvo = 0;
  // Zeroes the count, not the items: the screen may be drawing the current
  // frame and reading a half-written item would be worse than one row fewer.
  for (k = 0; k < BUSCA_ALVOS; k++) resAlvo[k].n = 0;
  faltam = BUSCA_FIOS - fiosVivos;
  pthread_mutex_unlock(&buscaTrava);

  // On-demand threads: the ones already alive pick up the new targets on their
  // own, because they read `proximoAlvo` under the lock on every loop.
  for (k = 0; k < faltam; k++) {
    pthread_t t;
    pthread_mutex_lock(&buscaTrava); fiosVivos++; pthread_mutex_unlock(&buscaTrava);
    if (pthread_create(&t, NULL, fioBusca, NULL) != 0) {
      pthread_mutex_lock(&buscaTrava); fiosVivos--; pthread_mutex_unlock(&buscaTrava);
    } else {
      pthread_detach(t);
    }
  }
}

int desc_busca_geracao(void) {
  int g;
  pthread_mutex_lock(&buscaTrava);
  g = geracao;
  pthread_mutex_unlock(&buscaTrava);
  return g;
}

int desc_busca_n_alvos(void) { return nAlvos; }

int desc_busca_alvo_n(int alvo, const char *termo) {
  int n = 0;
  pthread_mutex_lock(&buscaTrava);
  if (alvo >= 0 && alvo < nAlvos && termo && !strcmp(termo, buscaTermo) &&
      resAlvo[alvo].geracao == geracao)
    n = resAlvo[alvo].n;
  pthread_mutex_unlock(&buscaTrava);
  return n;
}

const char *desc_busca_alvo_titulo(int alvo) {
  return (alvo >= 0 && alvo < nAlvos) ? alvos[alvo].titulo : "";
}
const char *desc_busca_alvo_addon(int alvo) {
  return (alvo >= 0 && alvo < nAlvos) ? alvos[alvo].addon : "";
}

int desc_busca_alvo_item(int alvo, int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&buscaTrava);
  if (dst && alvo >= 0 && alvo < nAlvos && i >= 0 && i < resAlvo[alvo].n) {
    memcpy(dst, &resAlvo[alvo].itens[i], sizeof *dst);
    ok = 1;
  }
  pthread_mutex_unlock(&buscaTrava);
  return ok;
}

// Compatibility with whoever still asks "how many in total".
int desc_busca_n(const char *termo) {
  int k, t = 0;
  for (k = 0; k < nAlvos; k++) t += desc_busca_alvo_n(k, termo);
  return t;
}


static int buscando;
int desc_busca_carregando(void) {
  int pendente;
  pthread_mutex_lock(&buscaTrava);
  pendente = fiosVivos > 0 || (nAlvos == 0 && buscando);
  pthread_mutex_unlock(&buscaTrava);
  return pendente;
}
// Identity of the in-flight assembly. A switch of account/profile/config
// invalidates the old thread before it publishes or saves a private snapshot
// in the new context.
static volatile unsigned montagemGeracao;
// Read by the assembly thread at the end of the cycle and written by the main
// loop. `volatile` because they are different threads; there is no real value
// race — the worst case is one extra reassembly, which is cheap compared to
// losing the request.
static volatile int repetirAoFim;
// GENERATION OF THE REASSEMBLY REQUEST, and the reason it exists is measured.
//
// `repetirAoFim` alone doesn't tell two very different things apart: a
// request that arrived BEFORE the cycle read the addon list — and which was
// therefore already served by this same cycle — from one that arrived AFTER,
// and which requires another pass.
//
// MEASURED on the C9, startup with an account: sync publishes the account's
// addons in ~2 s, the cycle starts at 0.9 s and only reaches the manifests at
// ~7 s. That is, the running cycle ALREADY read the new list — and even so
// the flag made a second complete pass, with 14 s of Trakt and manifests
// redone, finishing at t=40 s instead of t=18 s. The second pass produced
// exactly the same result as the first: you can check in the log, the two
// `[desc] catalogos:` lines are identical.
static volatile unsigned geracaoPedida;
static unsigned geracaoLida;
// HAS THE PASS IN FLIGHT ALREADY READ THE ADDON LIST? Under listaTrava along
// with geracaoLida, and it is what desc_repetir_addons consults to decide
// whether the request is still served by this pass (it hasn't read: it will
// read the new list) or whether it is doomed (it already read the old one).
//
// MEASURED on the owner's C9 (1.4.6-dev), choosing profile 1: "montar:
// inicio" and "[sync] addons: perfil 1 -> 12 linha(s)" in the SAME second,
// the list read ~12 s later (after Trakt) — therefore the new one —, and
// even so the whole pass (45 s: Trakt, 30 s of manifests, catalogs) was
// discarded at the end because the sync's request had changed
// montagemGeracao. Then, a second complete pass.
static pthread_mutex_t listaTrava = PTHREAD_MUTEX_INITIALIZER;
static int listaLidaNaVolta;
// WHAT IS ON SCREEN IS PARTIAL: published in pieces by a pass that didn't
// reach the end (doomed midway, or still in flight). The next pass keeps
// publishing in pieces on top of that instead of assembling silently:
// without this, the restarted pass saw cat_n() > 0 (the "Continuar" that the
// doomed one published) and only showed the network rows at the end.
static volatile int parcialNaTela;
// Ver desc_catalogos_fora em descoberta.h.
static int catalogosFora;
// How many NON-DISABLED catalogs the cap kept from being requested in the
// last assembly, without the catalogosFora clamp. See the use in
// desc_remontar_fileiras.
static int catalogosNaoPedidos;
static pthread_t fio, fioEp;
static int epItem = -1, epTemp, fioEpVivo;

int desc_buscando(void) {
  int v;
  pthread_mutex_lock(&buscaTrava);
  v = (fiosVivos > 0);
  pthread_mutex_unlock(&buscaTrava);
  return v;
}

// An item of the catalog built from a Stremio meta. Returns 1 if it could be
// used (needs a name and some art).
// THE TYPE AS IT APPEARS ON SCREEN. Three forms, because the three screens
// ask for different things: singular on the card's genre line, plural in the
// row title (it's what the web app writes — "Canais de TV - Canais"), and
// the RAW label in English just to avoid repeating the suffix when the addon
// itself already wrote it in the name.
//
// Before this, everything that wasn't "series" was a MOVIE, and a live TV
// channel appeared as "Filme" on the genre line and "- Filme" in the row
// title (issue #37). The types Stremio uses for a channel are `channel` and
// `tv`; both arrive in the owner's addons.
static int ehCanal(const char *tipo) {
  return tipo && (!strcmp(tipo, "channel") || !strcmp(tipo, "tv"));
}
static const char *rotuloTipoSing(const char *tipo) {
  if (ehCanal(tipo)) return "Canal";
  return strcmp(tipo, "series") ? "Filme" : "Programa de TV";
}

static int deMeta(const char *ini, const char *fim, const char *tipo, CatItem *d) {
  char v[900];
  memset(d, 0, sizeof *d);
  if (!js_texto(ini, fim, "name", d->titulo, sizeof d->titulo)) return 0;
  // The poster is the only required one: without it the card is a gray
// rectangle.
  if (!js_texto(ini, fim, "poster", d->poster, sizeof d->poster)) return 0;
  js_texto(ini, fim, "background", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  if (strstr(d->backdrop, "media.trakt.tv/"))
    snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  js_texto(ini, fim, "logo", d->logo, sizeof d->logo);
  // A LOGO EQUAL TO THE POSTER IS NOT A LOGO. MEASURED in the C9's saved
  // catalog on 18/09: Xperience sends, for "O Fim da Rua", the SAME TMDB file
  // (4kfDP13cYwCx55YP2gLGtcUFZlC.jpg) in `poster` and in `logo` — it's an
  // addon filling in the field with what it has when it has no logo. The app
  // trusted it and drew the poster where the title art goes: in the home hero
  // and on the title page a small cover appeared in place of the logo. The
  // owner saw it and asked why. Without a logo, the hero writes the NAME as
  // text (see home.c), which is the right behavior and already existed — it
  // just wasn't being reached.
  if (d->logo[0] && !strcmp(d->logo, d->poster)) d->logo[0] = 0;
  // AN SVG LOGO DOESN'T GET IN EITHER — the decoder doesn't rasterize vectors,
  // and the FALHOU stored in tex left the title without art forever. Without
  // a logo the hero writes the name, which is the right and existing fallback.
  if (ehSvg(d->logo)) d->logo[0] = 0;
  // TMDB serves the backdrop at /original/, which is 3840x2160. The download
  // isn't even the problem (268 KB against 201 KB for w1280) — the problem is
  // the DECODED size: 8.3 MP become 33 MB in RAM, plus another 33 MB in the
  // format conversion, before SDL_BlitScaled shrinks it to the 1920 cap. On a
  // weak core that's ~0.5 s per art, and at every hero switch. At w1280 it's
  // 3.7 MB and ~9x less work; the hero is drawn at 1920, so it upscales 1.5x —
  // with the gradient and the text on top, the difference doesn't show, and
  // the stutter did.
  //
  // Done by URL rewriting and not by asking for another field because
  // Cinemeta only returns this one; TMDB's ladder is w300/w780/w1280/original.
  { char *o = strstr(d->backdrop, "/t/p/original/");
    if (o) {
      char novo[sizeof d->backdrop];
      snprintf(novo, sizeof novo, "%.*s/t/p/w1280/%s",
               (int)(o - d->backdrop), d->backdrop, o + 14);
      snprintf(d->backdrop, sizeof d->backdrop, "%s", novo);
    } }
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  // The catalog variant is the same art that feeds the card, already at the
  // size that is safe for the TV. TMDB/Trakt stay in separate fields when
  // they arrive through their own paths.
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (d->backdropTmdb[0] && strstr(d->backdropTmdb, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);

  if (!js_texto(ini, fim, "imdb_id", d->imdb, sizeof d->imdb))
    js_texto(ini, fim, "id", d->imdb, sizeof d->imdb);
  snprintf(d->tipo, sizeof d->tipo, "%s", tipo);
  // THE ITEM'S OWN TYPE BEATS THE CATALOG'S. AIOMetadata's anime catalog
  // declares `type: "anime"` (simkl.trending.anime, mal.*), and the whole app
  // decides movie x series by `tipo == "series"`: "anime" became a movie,
  // /meta went to Cinemeta as /meta/movie/tt13293588 and came back "My Way
  // Home" (1965, dir. Miklos Jancso) — Mushoku Tensei's detail without
  // episodes and with another title's director (report from Mizikashi1,
  // v1.4.2). Each Stremio meta carries its own `type`; when it is movie or
  // series, that is the one that counts.
  // At the item's root: `trailers[]` also has a "type" ("Trailer").
  { char proprio[16];
    if (js_texto_raiz_em(ini, fim, "type", proprio, sizeof proprio) &&
        (!strcmp(proprio, "movie") || !strcmp(proprio, "series")))
      snprintf(d->tipo, sizeof d->tipo, "%s", proprio);
    tipo = d->tipo; }
  // THE TMDB ID THAT THE CATALOG ALREADY BRINGS (23/09/2026). Cinemeta sends
  // `moviedb_id` in every catalog item — 49 of 49 movies and 49 of 50 series
  // at the top, and in the 29 checked it is the same id that /find returns.
  // With it the TMDB art in the spotlight doesn't pay for /find
  // (artereserva.c). Movies and series only: the id is from /movie or /tv,
  // and a channel has neither.
  if (!strcmp(tipo, "movie") || !strcmp(tipo, "series")) {
    long mdb = (long)js_num(ini, fim, "moviedb_id", 0.0);
    if (mdb > 0) d->tmdb = mdb;
  }
  // THE COUNTRY, which Cinemeta's catalog also brings ("Japan", "United States,
  // Canada"). /meta rewrites it on open; here it serves the spotlight's
  // "Anime" source, which only applies to Animation + Japan (artehero.c).
  js_texto(ini, fim, "country", d->pais, sizeof d->pais);

  { // genero: "Filme · Acao · Drama"
    const char *g = js_array(ini, fim, "genres");
    char g1[48] = "", g2[48] = "";
    if (g) {
      const char *f1 = js_fim(g);
      (void)f1;
      // text elements: copy straight from the array
      { const char *p = g; int k = 0;
        while (p && k < 2) {
          char tmp[48]; size_t n = 0;
          if (*p != '"') break;
          p++;
          while (*p && *p != '"' && n + 1 < sizeof tmp) tmp[n++] = *p++;
          tmp[n] = 0;
          // Translates HERE, on input: the CatItem's `genero` field is used by
          // several screens and all of them would show English if the
          // translation stayed in the drawing.
          if (k == 0) snprintf(g1, sizeof g1, "%s", desc_genero_pt(tmp));
          else        snprintf(g2, sizeof g2, "%s", desc_genero_pt(tmp));
          k++;
          p++;
          while (*p == ' ') p++;
          if (*p != ',') break;
          p++;
          while (*p == ' ') p++;
        } }
    }
    snprintf(d->genero, sizeof d->genero, "%s%s%s%s%s",
             i18n(rotuloTipoSing(tipo)),
             g1[0] ? "  \xc2\xb7  " : "", g1,
             g2[0] ? "  \xc2\xb7  " : "", g2);
  }
  v[0] = 0;
  js_texto(ini, fim, "releaseInfo", v, sizeof v);
  { char dur[24] = "";
    js_texto(ini, fim, "runtime", dur, sizeof dur);
    // "2024–" becomes "2024": the dash of an ongoing series pollutes the line.
    { char *tr = strstr(v, "\xe2\x80\x93"); if (tr) *tr = 0; }
    snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", v,
             (v[0] && dur[0]) ? "  \xc2\xb7  " : "", dur); }
  js_texto(ini, fim, "description", d->sinopse, sizeof d->sinopse);
  // DO NOT INVENT A RATING. A `"14"` was hardcoded here, and the effect was
  // that EVERY title coming from the network showed the "14" badge —
  // Cinemeta doesn't send an age rating, and the fallback value became a
  // constant disguised as data, drawn with the same confidence as a real
  // field.
  //
  // Empty is the honest answer: desenhaSeloMeta is already guarded by
  // `classificacao[0]` in the caller (detail.c), so the badge simply doesn't
  // appear while there is no value. Whoever really fills it in is the TMDB
  // details in extras.c (release_dates -> certification), which arrives later.
  d->classificacao[0] = 0;
  { double nota = js_num(ini, fim, "imdbRating", 0.0);
    d->nota = (int)(nota * 10.0 + 0.5) / 1; }
  if (d->nota > 99) d->nota /= 10;
  seriealias_aplicar(d);
  return 1;
}

// Reads a catalog (movie|series) from an addon and appends to the vector.
//
// `respondeu` (may be NULL) separates the two zeros that would come out the
// same: 0 with a response is "the catalog is EMPTY today", 0 with no response
// is "the addon didn't answer in 8 s". On the outside both became the same
// missing row, and that is exactly why you couldn't tell what failed on a
// startup.
static int lerCatalogo(const char *base, const char *tipo, const char *id,
                       CatItem *saida, int max, int quantos, int *respondeu) {
  char url[900];
  char *corpo;
  const char *p;
  int n = 0;
  if (respondeu) *respondeu = 0;
  snprintf(url, sizeof url, "%s/catalog/%s/%s.json", base, tipo, id);
  // 8 s and not 25: a downed addon held one of the three threads for 25 s, and
  // its row delays ALL the following ones because the assembly walks in order.
  // It is the same lesson already recorded in the texture cache — there the
  // timeout dropped from 25 to 8 for the same reason, with two dead URLs
  // blocking both decode threads. A catalog that doesn't answer in 8 s won't
  // answer.
  corpo = rede_baixar(url, 8);
  if (!corpo) return 0;
  if (respondeu) *respondeu = 1;
  p = js_array(corpo, NULL, "metas");
  while (p && n < max && n < quantos) {
    const char *f = js_fim(p);
    if (deMeta(p, f, tipo, &saida[n])) n++;
    p = js_prox(f);
  }
  free(corpo);
  return n;
}

// --- home rows: catalogs declared by the addons ------------------------------
// This replaces the fixed PREF list of four catalogs. The web app has no
// fixed row: each row is a catalog declared in an addon's manifest, and the
// order/visibility/name come from `homeCatalogPrefs`. See the big comment in
// catalogo.h, which brings the sortAndFilterRowsInternal algorithm.

// Cap on declared catalogs summing ALL the addons.
//
// It was 64, and Xperience alone declares 64 — the loop's `nDecl < DECL_MAX`
// stopped there, and AIOStreams and Akashi TV never even had their manifest
// read. Neither their rows appeared on the home, nor did their search
// catalogs exist: the app behaved as if the owner had installed only one
// addon. The symptom that arrived first was search ("doesn't search all the
// catalogs"), but the cap cut everything.
// 512, not 256 anymore: issue #42(a), "some rows were not showing no matter
// what". The per-addon quota (DECL_MAX/nAd, just below) already solved the
// case of a SINGLE addon taking everything; what it doesn't solve is the
// TOTAL — with many modest addons (none alone blows the quota) the SUM of
// legitimate catalogs went past 256 and the last ones, per addon, were cut
// even though they fit in memory with room to spare (Decl is ~950 bytes; 512
// cost ~475 KB, once, per cycle). 512 is not "the right number" — there isn't
// one; it's just more headroom before the same cut happens again with addons
// to spare.
#define DECL_MAX 512
// How many items each row shows. The home draws at most MAX_CARDS (12) and
// fetching more is traffic nobody sees.
#define MAX_POR_FILEIRA 12

// filsMontadas = the windows of the block THAT IS PUBLISHED, and nothing
// else. desc_remontar_fileiras republishes this vector over the screen's block
// without swapping the items, so an `ini` from here that was computed over
// ANOTHER batch points to someone else's items. Measured on the LG C9 (log of
// the integration with Codex): the assembly discarded by the generation swap
// left here the windows of the batch that went to free(); the sync
// reassembled on top of the PACKAGE catalog and "Amigos assistindo" (ini=12
// n=2) became "The Martian"/"Project Hail Mary" with no name. That is why
// montar() assembles in filsLote and only copies here together with the
// cat_definir_tudo that publishes that same batch. tests/homejanelas.sh.
static CatFileira filsMontadas[CAT_FIL_MAX];
static int nFileirasMontadas;
static CatFileira filsLote[CAT_FIL_MAX];
static int nFilsLote;

typedef struct {
  char chave[192];      // homeCatalogKey:        <addonId>_<tipo>_<catalogoId>
  char desativar[352];  // homeCatalogDisableKey: <base>_<tipo>_<catalogoId>_<nome>
  char titulo[96];
  char tipo[8];
  char id[96];
  const char *base;
  // 1 when the catalog accepts SEARCH. The manifest declares it in
  // `extra: [{name:"search"}]` (new format) or `extraSupported: ["search"]`
  // (old) — the owner's addons use both.
  int buscavel;
  // 1 when the manifest marks the `search` extra as `isRequired` — that is,
  // the catalog only answers someone who typed a term, and the home has no
  // term. It still serves SEARCH; what it can't do is become a row. See the
  // note in exigeBusca(), including why this does NOT apply to the other
  // extras.
  int exigeParam;
  char nomeAddon[64];   // "Xperience", for the "de <addon>" line in the result
} Decl;

// The owner's preferences, the local equivalent of `homeCatalogPrefs`. A text
// file because the web app's is a localStorage of another process — the same
// reason that already held for progress: that file belongs to whoever keeps it
// open, and writing to it from outside would corrupt the state.
//
//   ordem     <key>
//   desligada <key-or-deactivate-key>
//   titulo    <key><TAB><title>
#define PREF_MAX 64
static char prefOrdem[PREF_MAX][192];   static int nPrefOrdem;
static char prefOff[PREF_MAX][352];     static int nPrefOff;
static struct { char chave[192], titulo[96]; } prefTit[PREF_MAX];
static int nPrefTit;
static void lerPrefs(void) {
  char caminho[600], linha[600];
  FILE *f;
  nPrefOrdem = nPrefOff = nPrefTit = 0;
  if (!dirArteDesc[0]) return;
  snprintf(caminho, sizeof caminho, "%s/fileiras.txt", dirArteDesc);
  f = fopen(caminho, "r");
  if (!f) return;
  while (fgets(linha, sizeof linha, f)) {
    char *fim = linha + strlen(linha);
    char *arg;
    while (fim > linha && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    if (!linha[0] || linha[0] == '#') continue;
    arg = strchr(linha, ' ');
    if (!arg) continue;
    *arg++ = 0;
    while (*arg == ' ') arg++;
    if (!strcmp(linha, "ordem") && nPrefOrdem < PREF_MAX) {
      snprintf(prefOrdem[nPrefOrdem++], 192, "%s", arg);
    } else if (!strcmp(linha, "desligada") && nPrefOff < PREF_MAX) {
      snprintf(prefOff[nPrefOff++], 352, "%s", arg);
    } else if (!strcmp(linha, "titulo") && nPrefTit < PREF_MAX) {
      char *tab = strchr(arg, '\t');
      if (!tab) continue;
      *tab++ = 0;
      snprintf(prefTit[nPrefTit].chave, 192, "%s", arg);
      snprintf(prefTit[nPrefTit].titulo, 96, "%s", tab);
      nPrefTit++;
    }
  }
  fclose(f);
  printf("[desc] prefs de fileira: %d na ordem, %d desligadas, %d renomeadas\n",
         nPrefOrdem, nPrefOff, nPrefTit);
}

// The check is against TWO keys, as in the web: whoever turns off via the
// settings screen saves the deactivate key (which carries the base URL and the
// name), and whoever turns off via sorting saves the short key.
// DOES THE CATALOG ALREADY APPEAR INSIDE A COLLECTION FOLDER?
//
// An addon like Xperience declares hundreds of catalogs, and the account's
// collections group precisely those same catalogs into folders. Without this
// question the home assembled BOTH things: the folder (a row of shortcuts)
// and, loose, the catalogs that are inside it. The report describes exactly
// that — "instead of keeping each collection as a row, Nuvio creates extra
// rows for the contents inside" — and the side effect is worse than the
// duplicate: with a cap of 16 rows, the repeated ones consume the slots and
// push out the collections that haven't made it in yet. Issue #18.
//
// It only counts when the collection is VISIBLE as a row. A folder whose
// group was turned off can't swallow its catalog along with it — otherwise
// turning off the collection would make the content vanish for good, instead
// of coming back to appear loose.
// How many catalogs the rule below barred ALREADY AT DECLARATION, in the
// current cycle. The [col] line counted only what was barred at reassembly
// and so said "engolidas=0" while the swallowing was happening — earlier, at
// another point. A counter that measures half the path has already cost me a
// round.
static int engolidasNaDeclaracao;

// THE GROUP'S VISIBILITY IS PART OF THE QUESTION, AND I ALREADY REMOVED IT ONCE.
//
// Temptation (mine, on 2026-09-09): the name says "is it inside a collection?"
// and the visibility test looks redundant. I removed it, and broke the
// owner's home the same afternoon. His case, straight from the C9's
// `fileirasui.txt`:
//
//   linha collection_4fdc51c9-…                     1  0  1  Trending
//   linha app.xperience.…_movie_trending_movies     0  2  1  Trending - Filme
//
// (the first number is `oculta`.) He hid the "Trending" COLLECTION and kept
// the "Trending - Filme" ROW on, in its position, before "Directors". They
// are two independent choices and both are his. Swallowing the catalog
// because it belongs to a hidden collection erases the row the person left on
// on purpose — which is exactly what happened.
//
// So the rule is: the collection only represents the catalog WHILE it
// appears. Hidden, it represents no one, and the catalog goes back to
// representing itself. This is NOT #18: there the complaint is about a
// collection split into several rows with the group VISIBLE, and on that path
// the test below returns 1 and swallows.
static int dentroDeColecaoVisivelBase(const char *base, const char *tipo,
                                      const char *id) {
  const ColFolder *f;
  char chaveGrupo[96];
  if (!base || !base[0]) return 0;
  f = col_por_catalogo(base, tipo, id);
  if (!f) return 0;
  col_chave_grupo(f->group, chaveGrupo, sizeof chaveGrupo);
  if (fil_oculta(chaveGrupo) ||
      (catordem_oculta(chaveGrupo, chaveGrupo) && !fil_ligada_local(chaveGrupo))) return 0;
  return 1;
}

static int dentroDeColecaoVisivel(const Decl *d) {
  return dentroDeColecaoVisivelBase(d->base, d->tipo, d->id);
}

static int desligada(const Decl *d) {
  int i;
  if (dentroDeColecaoVisivel(d)) return 1;
  // An account that saved the Home selection (even zero rows) or that brought
  // configured collections did not automatically choose the manifest's
  // hundreds of catalogs. They remain available for Search, but don't become
  // row requests without an explicit choice in the account or on this TV.
  if ((catordem_tem_configuracao() || col_tem_conta()) &&
      !catordem_selecionada(d->chave) && !fil_ligada_local(d->chave)) return 1;
  // The choice made ON THE TV (Settings -> Home rows) comes first. It is local
  // on purpose and never goes up to the account — the lock is at the top of
  // catordem.h and repeated in fileiras.h. Without this precedence, turning
  // off a row here would be undone by the next sync cycle.
  if (fil_oculta(d->chave)) return 1;
  // The account rules together with the local file, not in place of it:
  // whoever turned off a row in the web app sees the TV agree, and whoever
  // turned it off only on the TV stays valid.
  if (catordem_oculta(d->chave, d->desativar) && !fil_ligada_local(d->chave)) return 1;
  for (i = 0; i < nPrefOff; i++)
    if (!strcmp(prefOff[i], d->chave) || !strcmp(prefOff[i], d->desativar)) return 1;
  return 0;
}

// formatCatalogRowTitle (js/ui/screens/home/homeUtils.js:62): first letter
// uppercase and, if the name does NOT already end with the type label,
// " - <type>". That is why the home shows "For You - Filme" and not
// "for you".
static void formatarTitulo(const char *nome, const char *tipo, char *dst, size_t tam) {
  const char *rotulo = i18n(ehCanal(tipo) ? "Canais"
                            : strcmp(tipo, "series") ? "Filme" : "S\xc3\xa9rie");
  const char *cru    = ehCanal(tipo) ? "Channels"
                     : strcmp(tipo, "series") ? "Movie" : "Series";
  size_t ln = strlen(nome), lr = strlen(rotulo), lc = strlen(cru);
  int jaTem = 0;
  if (!nome[0]) { snprintf(dst, tam, "%s", rotulo); return; }
  if (ln >= lr && !strcasecmp(nome + ln - lr, rotulo)) jaTem = 1;
  if (ln >= lc && !strcasecmp(nome + ln - lc, cru))    jaTem = 1;
  if (jaTem) snprintf(dst, tam, "%s", nome);
  else       snprintf(dst, tam, "%s - %s", nome, rotulo);
  if (dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (char)(dst[0] - 32);
}

// Reads <base>/manifest.json and appends the declared catalogs.
// `totalReal`, when not NULL, receives how many catalogs with valid type+id
// the manifest TRULY declares — including those that went past `max` and
// didn't fit in `saida`. Without this there's no way for the caller (the
// per-addon quota, further below) to SAY how many catalogs were left out by
// quota instead of pretending the addon only had `max` — issue #42(a), "some
// rows were not showing no matter what": the person saw the log say "8
// catalogo(s) declarado(s)" for an addon that actually declares 40, with
// nothing pointing out that the other 32 were cut here and nowhere they
// could change.

// --- MANIFESTS DOWNLOADED EARLIER, AND IN PARALLEL ---------------------------
//
// MEASURED on the LG: "manifestos lidos" arrived 7 s after "amigos
// assistindo", and in those 7 s the home was already assembled and waiting —
// because the manifests only started AFTER Trakt finished, and one at a time
// besides. Neither wait is necessary: an addon's manifest doesn't depend on
// Trakt or on the neighboring addon's manifest.
//
// So the fetch starts in the FIRST instant of montar(), in their own threads,
// and the read loop (which stays sequential, because the declaration QUOTA
// depends on the order and on the previous addon's leftover) only waits for
// what hasn't arrived yet. With this TV's 4 addons the whole download fits
// within Trakt's time.
//
// The addon list can be swapped by the sync midway: that is why the URL is
// COPIED at launch and the body is only handed to whoever asks for exactly
// that URL. An addon swapped midway simply doesn't find its body here and
// downloads as before — slower, never wrong.
#define MANI_MAX  32
#define MANI_FIOS  4
#define MANI_CACHE_MAX 12
static struct {
  char  url[ADD_REQUEST_URL_MAX];
  char *corpo;
  int   pronto;      // 1 = tentativa terminada (corpo pode ser NULL)
} mani[MANI_MAX];

// MANIFEST BODY CACHE BETWEEN CYCLES.
//
// Without this, maniLargar() freed the previous pass's bodies and
// re-downloaded ALL the manifests on every desc_repetir() — including those
// of turned-off addons, which are still read because SEARCH looks for them
// (see lerManifesto). The cost is N HTTP GETs per cycle, and it is the
// overhead the owner saw in the log as "reloads everything again, including
// the deactivated ones".
//
// The cache keeps its own COPY (strdup) of the body, keyed by URL + addon
// list version. The version goes up on any change to the list (turn
// on/off, install, remove, addons_definir_lista), and since an addon's
// position in the list can change along with the version, invalidation by
// version is the only one that is safe by position — and it covers the
// common case (periodic sync with an identical list, desc_repetir fired by a
// Trakt credential change): there the version doesn't change, all the URLs
// match, and no manifest is re-downloaded.
//
// MEMORY LIMIT: it only caches bodies smaller than MANI_CACHE_BYTES.
// Xperience declares 605 catalogs and its manifest is over 200 KB; on a
// Samsung device with 6.7 MiB of free heap (measured, issue #69) keeping 12
// of those would be 2.4 MB persistent — risky. Large bodies stay out and
// re-download every cycle, as before; they are the minority and the cost of
// downloading them is the same as today. With the 128 KB cap the worst case
// is ~1.5 MB (12 x 128 KB), and in practice ~300 KB (typical manifests are
// <30 KB).
#define MANI_CACHE_BYTES (128 * 1024)
static struct {
  char    url[ADD_REQUEST_URL_MAX];
  unsigned versao;
  char   *corpo;
} maniCache[MANI_CACHE_MAX];

static int  maniN;
static pthread_mutex_t maniTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  maniCond  = PTHREAD_COND_INITIALIZER;
static int  maniProx;
// The pass the threads belong to. A thread from a PREVIOUS pass — left over
// when the addon list changes midway and nobody asks for that body — must not
// write over this pass's table or mark `pronto` in place of another addon. It
// finds out here that it was left behind, throws away its own download and
// exits.
static unsigned maniGeracao;
static unsigned maniVersao;
static void registrarBuscasManifesto(int iAddon, const char *base,
                                    const char *corpo);

// --- manifest body cache -----------------------------------------------------
// maniPegar/lerManifesto take ownership of the body and free it. The cache
// keeps its own COPY (strdup) under maniTrava, independent of the lifecycle of
// mani[] — which lasts a single pass. The two functions below run under
// maniTrava.
static int maniCacheAchar(const char *url, unsigned versao) {
  int i;
  for (i = 0; i < MANI_CACHE_MAX; i++)
    if (maniCache[i].corpo && maniCache[i].versao == versao &&
        !strcmp(maniCache[i].url, url))
      return i;
  return -1;
}

// Puts `corpo` (already allocated) in the cache, associated with `url`+`versao`.
// If the cache is full, reuses the oldest entry (different version or the
// first one with a body). Returns 1 if it stored. Does not duplicate `corpo`:
// takes ownership of it.
static int maniCacheColocar(const char *url, unsigned versao, char *corpo) {
  int i, alvo = -1;
  if (!corpo) return 0;
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    if (!maniCache[i].corpo) { alvo = i; break; }
    // Entry with a different version is stale: reuse it.
    if (maniCache[i].corpo && maniCache[i].versao != versao) { alvo = i; break; }
  }
  if (alvo < 0) alvo = 0;   // todas vivas: sobrescreve a primeira (LRU simples)
  free(maniCache[alvo].corpo);
  maniCache[alvo].corpo = corpo;
  maniCache[alvo].versao = versao;
  snprintf(maniCache[alvo].url, sizeof maniCache[alvo].url, "%s", url);
  return 1;
}

// PUBLIC API (descoberta.h) — unification with the addons.c probe. Same
// table, same lock; only the copy going out/in changes owner.
char *desc_manifesto_cache_obter(const char *url, unsigned versao) {
  char *copia = NULL;
  int i;
  pthread_mutex_lock(&maniTrava);
  i = maniCacheAchar(url, versao);
  if (i >= 0) {
    size_t n = strlen(maniCache[i].corpo);
    copia = malloc(n + 1);
    if (copia) memcpy(copia, maniCache[i].corpo, n + 1);
  }
  pthread_mutex_unlock(&maniTrava);
  return copia;
}

void desc_manifesto_cache_guardar(const char *url, unsigned versao, const char *corpo) {
  size_t n;
  char *copia;
  if (!corpo || !*corpo) return;
  n = strlen(corpo);
  if (n >= MANI_CACHE_BYTES) return;   // same memory cap as the internal loop
  copia = malloc(n + 1);
  if (!copia) return;
  memcpy(copia, corpo, n + 1);
  pthread_mutex_lock(&maniTrava);
  maniCacheColocar(url, versao, copia);   // takes ownership of the copy, not of the `corpo` received
  pthread_mutex_unlock(&maniTrava);
}

// Frees the whole cache. Called at logout (desc_esquecer) so nothing leaks
// between accounts.
static void maniCacheLimpar(void) {
  int i;
  pthread_mutex_lock(&maniTrava);
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    free(maniCache[i].corpo);
    maniCache[i].corpo = NULL;
    maniCache[i].url[0] = 0;
    maniCache[i].versao = 0;
  }
  pthread_mutex_unlock(&maniTrava);
}

static void *fioManifesto(void *u) {
  unsigned minha = (unsigned)(uintptr_t)u;
  for (;;) {
    int meu;
    char *corpo;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&maniTrava);
    if (minha != maniGeracao) {
      pthread_mutex_unlock(&maniTrava); return NULL;
    }
    while (maniProx < maniN && mani[maniProx].pronto) maniProx++;
    if (maniProx >= maniN) {
      pthread_mutex_unlock(&maniTrava); return NULL;
    }
    meu = maniProx++;
    snprintf(url, sizeof url, "%s", mani[meu].url);
    pthread_mutex_unlock(&maniTrava);
    corpo = rede_baixar(url, 20);
    pthread_mutex_lock(&maniTrava);
    if (minha != maniGeracao) {
      pthread_mutex_unlock(&maniTrava); free(corpo); return NULL;
    }
    // Search may open while Continue watching is still loading its
    // metadata. Registering the targets as soon as the manifest arrives lets
    // it search without waiting for the whole Home assembly.
    if (corpo && maniVersao == addons_versao() && addons_ativo(meu)) {
      char base[600];
      size_t n = strlen(url) - strlen("/manifest.json");
      if (n < sizeof base) {
        memcpy(base, url, n); base[n] = 0;
        registrarBuscasManifesto(meu, base, corpo);
      }
    }
    mani[meu].corpo = corpo;
    mani[meu].pronto = 1;
    // STORES IN THE CACHE its own copy, if the body fits under the memory cap.
    // The copy lives while the list version doesn't change; the original body
    // is consumed by maniPegar/lerManifesto and freed by them.
    if (corpo) {
      size_t n = strlen(corpo);
      if (n < MANI_CACHE_BYTES) {
        char *copia = malloc(n + 1);
        if (copia) { memcpy(copia, corpo, n + 1); maniCacheColocar(url, addons_versao(), copia); }
      }
    }
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniTrava);
  }
}

// Launches the download of all the manifests. Returns right away.
static void maniLargar(void) {
  int nAd = addons_n(), i, criados = 0, pendentes = 0;
  unsigned versao = addons_versao();
  pthread_t fios[MANI_FIOS];
  pthread_mutex_lock(&maniTrava);
  maniVersao = versao;
  // Leftover from the previous pass (nobody asked, addon swapped midway): must
  // not become a leak nor be handed over as if it were from this pass.
  for (i = 0; i < maniN; i++) { free(mani[i].corpo); mani[i].corpo = NULL; }
  maniN = nAd > MANI_MAX ? MANI_MAX : nAd;
  for (i = 0; i < maniN; i++) {
    int cache;
    if (!addons_montar_url(i, "/manifest.json", mani[i].url,
                          sizeof mani[i].url)) {
      mani[i].pronto = 1;
      continue;
    }
    mani[i].pronto = 0;
    // CACHE HIT: this addon's manifest was already downloaded in a pass with the
    // SAME list version (list unchanged). Reuse without network. The cache
    // copy is a strdup to mani[i].corpo; the cache keeps its own and lives on
    // for the next pass. maniPegar/lerManifesto will free the copy that leaves
    // here, not the cache's.
    cache = maniCacheAchar(mani[i].url, versao);
    if (cache >= 0) {
      size_t n = strlen(maniCache[cache].corpo);
      char *copia = malloc(n + 1);
      if (copia) {
        memcpy(copia, maniCache[cache].corpo, n + 1);
        mani[i].corpo = copia;
        mani[i].pronto = 1;
        if (addons_ativo(i))
          registrarBuscasManifesto(i, addons_base(i), copia);
      }
    }
  }
  maniProx = 0;
  maniGeracao++;
  // Nobody waits any more for a `pronto` that the last pass left pending.
  pthread_cond_broadcast(&maniCond);
  { unsigned g = maniGeracao;
    pthread_mutex_unlock(&maniTrava);
  if (maniN < 1) return;
  // Cached slots may be in the first positions; the threads walk the whole
  // queue and skip those slots, instead of leaving the rest serialized.
  for (i = 0; i < maniN; i++) if (!mani[i].pronto) pendentes++;
  for (i = 0; i < MANI_FIOS && i < pendentes; i++) {
    if (pthread_create(&fios[criados], NULL, fioManifesto,
                       (void *)(uintptr_t)g) == 0) {
      pthread_detach(fios[criados]);
      criados++;
    }
  }
  // With no thread at all the body stays NULL and `pronto` stays 0: maniPegar
  // notices nobody is downloading and downloads on its own thread, as it
  // always did.
  if (pendentes && !criados) {
    pthread_mutex_lock(&maniTrava);
    maniN = 0;
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniTrava);
  }
  }   // fecha o bloco `{ unsigned g = maniGeracao;`
}

// The manifest body of `url`, waiting for the download launched by maniLargar
// if it is still in progress. Ownership passes to the caller.
static char *maniPegar(const char *url) {
  int i;
  char *corpo = NULL;
  pthread_mutex_lock(&maniTrava);
  for (i = 0; i < maniN; i++) if (!strcmp(mani[i].url, url)) break;
  if (i < maniN) {
    unsigned g = maniGeracao;
    // The wait also ends when the pass turns over: in that case the body here
    // no longer serves anyone and the caller downloads on its own.
    while (!mani[i].pronto && g == maniGeracao)
      pthread_cond_wait(&maniCond, &maniTrava);
    if (g == maniGeracao) { corpo = mani[i].corpo; mani[i].corpo = NULL; }
  }
  pthread_mutex_unlock(&maniTrava);
  return corpo;
}

// A SEARCH CATALOG CAN'T BECOME A ROW.
//
// The Stremio protocol marks in each `extra` whether it is required:
//   "extra":[{"name":"search","isRequired":true}]
// A catalog that REQUIRES `search` answers empty to the term-less request the
// home makes — and the home has no term to give. Nothing here read that
// field, so those catalogs became rows, spent a slot of the cap and came back
// empty EVERY TIME, the same ones. Measured on the LG, in every session, with
// one of them even having won the addon's "guaranteed slot":
//   [desc] vaga garantida: AIOStreams entra em 11 (Debridio TMDB - Search - Filme)
//   [desc] catalogo vazio: Debridio TMDB - Search - Filme
// It is part of #42's "some rows were not showing no matter what". They still
// serve SEARCH, which is what they exist for — they just stop pretending to
// be rows.
//
// ONLY `search`, AND THIS IS A CORRECTION OF A PREVIOUS RULE OF MINE. The first
// version cut ANY required extra, and MEASURED on the LG that knocked out 247
// of the 286 catalogs: a real addon declares `{"name":"genre","isRequired":true}`
// and still answers the query with no genre at all. "Christian Bale - Filme"
// was one of those — it came with 12 titles in the previous session's log and
// vanished from the home. Declaring required is NOT the same as refusing
// without the parameter; the only requirement the app knows it can't satisfy
// is the search term, because that only exists when someone types.
//
// Walks the `extra` objects in this catalog's range. `extraSupported` (the old
// format) is a list of STRINGS, with no required flag at all.
static int exigeBusca(const char *p, const char *f) {
  const char *ex = strstr(p, "\"extra\"");
  const char *o;
  if (!ex || ex >= f) return 0;
  o = strchr(ex, '[');
  if (!o || o >= f) return 0;
  for (o = strchr(o, '{'); o && o < f; o = strchr(o + 1, '{')) {
    const char *fo = strchr(o, '}');
    const char *req, *nome;
    if (!fo || fo > f) break;
    req = strstr(o, "\"isRequired\"");
    if (req && req < fo) {
      // Accepts `true` and `"true"`: some manifests write the boolean as text, and
      // refusing only the first would leave the defect standing for them.
      const char *v = req + 12;
      while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
      if (!strncmp(v, "true", 4)) {
        // THIS extra's `name`, and not any "search" in the range: a catalog
        // with a required `genre` and an optional `search` is still a row.
        nome = strstr(o, "\"name\"");
        if (nome && nome < fo) {
          const char *w = nome + 6;
          while (*w && (*w == ':' || *w == ' ' || *w == '"')) w++;
          if (!strncmp(w, "search", 6)) return 1;
        }
      }
    }
  }
  return 0;
}

static int catalogoBuscavel(const char *p, const char *f, const char *tipo) {
  const char *ex = strstr(p, "\"extra\"");
  const char *sup = strstr(p, "\"extraSupported\"");
  if (strcmp(tipo, "movie") && strcmp(tipo, "series") && !ehCanal(tipo))
    return 0;
  // Some manifests bring both formats. Examining each avoids losing search
  // when extraSupported appears before extra.
  if (ex && ex < f) {
    const char *sc = strstr(ex, "\"search\"");
    if (sc && sc < f) return 1;
  }
  if (sup && sup < f) {
    const char *sc = strstr(sup, "\"search\"");
    if (sc && sc < f) return 1;
  }
  return 0;
}

// Light scan, independent of the Home's row quota. The manifest downloads are
// already parallel; search doesn't need to wait for Trakt/Simkl and the
// /meta of Continue watching to know the searchable catalogs.
static void registrarBuscasManifesto(int iAddon, const char *base,
                                    const char *corpo) {
  const char *p, *fim;
  char addonId[96] = "", nomeAddon[96] = "";
  if (!corpo || !base || !addons_ativo(iAddon)) return;
  fim = corpo + strlen(corpo);
  js_texto_raiz(corpo, "id", addonId, sizeof addonId);
  js_texto_raiz(corpo, "name", nomeAddon, sizeof nomeAddon);
  p = js_array(corpo, fim, "catalogs");
  while (p) {
    const char *f = js_fim(p);
    char tipo[8] = "", id[96] = "", nome[96] = "", rotulo[96];
    js_texto(p, f, "type", tipo, sizeof tipo);
    js_texto(p, f, "id", id, sizeof id);
    if (tipo[0] && id[0] && catalogoBuscavel(p, f, tipo)) {
      js_texto_raiz_em(p, f, "name", nome, sizeof nome);
      formatarTitulo(nome, tipo, rotulo, sizeof rotulo);
      desc_alvo_busca(base, tipo, id, rotulo,
                      nomeAddon[0] ? nomeAddon :
                      (addonId[0] ? addonId : "addon"));
    }
    p = js_prox(f);
  }
}

// NAMES OF THE DECLARED CATALOGS, by (base, type, id) — issue #76. The
// account's collection may come WITHOUT the source's title (Xperience's
// export sends only addonId/type/catalogId), and the collection page showed
// "mdblist.13914 · Movies" on the tab. The manifest has the name; it passes
// through here on every discovery pass, so it is kept for whoever asks.
// Xperience alone declares 605; keeping 1024 covers those and other addons
// without evicting the name of the first tabs; the compact key below uses
// less memory than the old ring of 512 with 300-byte URLs.
#define NOMECAT_MAX 1024
// Xperience's configured URL may exceed 300 bytes. Keeping only the start
// prevented looking up the name when drawing the collection tab, which showed
// the raw catId. The key uses the WHOLE URL without copying the JWT into every
// registered catalog.
static struct { uint64_t baseHash; char tipo[8], id[96], nome[96]; } nomeCat[NOMECAT_MAX];
static int nNomeCat, nomeCatProx;
static pthread_mutex_t nomeCatTrava = PTHREAD_MUTEX_INITIALIZER;
// Addon indexes only: URLs with tokens stay once in addons.c, never
// multiplied by the hundreds of catalogs of a manifest.
#define DISC_CAT_MAX 4096
static DescCatalogo *discCats;
static int nDiscCats, capDiscCats;
static pthread_mutex_t discCatsTrava = PTHREAD_MUTEX_INITIALIZER;
static void registrarDiscover(int addon, const char *tipo, const char *id,
                              const char *nome, const char *nomeAddon,
                              int aceitaGenero) {
  if (strcmp(tipo, "movie") && strcmp(tipo, "series")) return;
  pthread_mutex_lock(&discCatsTrava);
  for (int i = 0; i < nDiscCats; i++)
    if (discCats[i].addon == addon && !strcmp(discCats[i].tipo, tipo) &&
        !strcmp(discCats[i].id, id)) { pthread_mutex_unlock(&discCatsTrava); return; }
  if (nDiscCats == capDiscCats && capDiscCats < DISC_CAT_MAX) {
    int novaCap = capDiscCats ? capDiscCats * 2 : 64;
    if (novaCap > DISC_CAT_MAX) novaCap = DISC_CAT_MAX;
    DescCatalogo *novo = realloc(discCats, sizeof *novo * (size_t)novaCap);
    if (novo) { discCats = novo; capDiscCats = novaCap; }
  }
  if (nDiscCats < capDiscCats) {
    DescCatalogo *c = &discCats[nDiscCats++];
    c->addon = addon;
    snprintf(c->tipo, sizeof c->tipo, "%s", tipo);
    snprintf(c->id, sizeof c->id, "%s", id);
    snprintf(c->nome, sizeof c->nome, "%s", nome[0] ? nome : id);
    snprintf(c->nomeAddon, sizeof c->nomeAddon, "%s", nomeAddon);
    c->aceitaGenero = aceitaGenero;
  }
  pthread_mutex_unlock(&discCatsTrava);
}
int desc_discover_n(const char *tipo) {
  int n = 0;
  pthread_mutex_lock(&discCatsTrava);
  for (int i = 0; i < nDiscCats; i++)
    if (!tipo || !strcmp(discCats[i].tipo, tipo)) n++;
  pthread_mutex_unlock(&discCatsTrava);
  return n;
}
int desc_discover_item(const char *tipo, int indice, DescCatalogo *dst) {
  int ok = 0;
  if (!dst || indice < 0) return 0;
  pthread_mutex_lock(&discCatsTrava);
  for (int i = 0; i < nDiscCats; i++)
    if (!tipo || !strcmp(discCats[i].tipo, tipo)) {
      if (indice-- == 0) { *dst = discCats[i]; ok = 1; break; }
    }
  pthread_mutex_unlock(&discCatsTrava);
  return ok;
}
static uint64_t hashBaseCatalogo(const char *base) {
  uint64_t h = UINT64_C(14695981039346656037);
  for (const unsigned char *p = (const unsigned char *)base; *p; p++) {
    h ^= *p;
    h *= UINT64_C(1099511628211);
  }
  return h;
}
static void registrarNomeCatalogo(const char *base, const char *tipo, const char *id, const char *nome) {
  int i;
  if (!base || !nome || !nome[0]) return;
  uint64_t baseHash = hashBaseCatalogo(base);
  pthread_mutex_lock(&nomeCatTrava);
  for (i = 0; i < nNomeCat; i++)
    if (nomeCat[i].baseHash == baseHash && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) break;
  if (i == nNomeCat) { i = nomeCatProx; nomeCatProx = (nomeCatProx + 1) % NOMECAT_MAX; if (nNomeCat < NOMECAT_MAX) nNomeCat++; }
  nomeCat[i].baseHash = baseHash;
  snprintf(nomeCat[i].tipo, sizeof nomeCat[i].tipo, "%s", tipo);
  snprintf(nomeCat[i].id, sizeof nomeCat[i].id, "%s", id);
  snprintf(nomeCat[i].nome, sizeof nomeCat[i].nome, "%s", nome);
  pthread_mutex_unlock(&nomeCatTrava);
}
const char *desc_nome_catalogo(const char *base, const char *tipo, const char *id) {
  static char saida[96];
  int i;
  saida[0] = 0;
  if (!base || !base[0] || !tipo || !id) return saida;
  uint64_t baseHash = hashBaseCatalogo(base);
  pthread_mutex_lock(&nomeCatTrava);
  for (i = 0; i < nNomeCat; i++)
    if (nomeCat[i].baseHash == baseHash && !strcmp(nomeCat[i].tipo, tipo) && !strcmp(nomeCat[i].id, id)) {
      snprintf(saida, sizeof saida, "%s", nomeCat[i].nome); break; }
  pthread_mutex_unlock(&nomeCatTrava);
  return saida;
}

// --- WHICH CATALOGS THE QUOTA READS (issue #126) -----------------------------
//
// The per-addon quota (montar, "COTA POR ADDON") lets each addon declare up
// to N catalogs, and up to 1.4.5 the N were the FIRST ones of the manifest.
// The reporter's Ultra MAX declares 174 and the quota was 32: "[desc] Ultra
// MAX: 32 catalogo(s) declarado(s) (cota 32, manifesto tem 174 — 142 de fora
// por cota)". The catalog the person wanted was among the 142, and nothing
// they did on the TV or in the account brought it in — the home's row limit
// never even got to see it, and the Home Rows screen didn't list it to be
// chosen.
//
// NOW THE QUOTA CHOOSES, in the order in which the app itself assembles the
// home (the pure rule is in cotacat.c, with its own test; here we only state
// the level):
//   0. chosen ON THE TV (fileiras.c: on and in the home, or put in the queue);
//   1. in the ACCOUNT's catalog order (catordem.c), at its position;
//   2. in the old local file's order (fileiras.txt, prefOrdem);
//   3. the rest, in manifest order — the previous behavior;
//   4. turned off (in any of the choices, or swallowed by a visible
//      collection): it never becomes a row, so it only gets a slot if one is
//      left over.
// Memory stays the same (the Decl vector is the same, with the same cap); the
// cost is a second scan of the manifest, with no network.
static int prioCatalogo(const char *chave, const char *desativar,
                        const char *base, const char *tipo, const char *id,
                        int *pos) {
  int k, n;
  *pos = 0;
  if ((catordem_tem_configuracao() || col_tem_conta()) &&
      !catordem_selecionada(chave) && !fil_ligada_local(chave))
    return COTA_DESLIGADO;
  if (dentroDeColecaoVisivelBase(base, tipo, id) || fil_oculta(chave) ||
      (catordem_oculta(chave, desativar) && !fil_ligada_local(chave)))
    return COTA_DESLIGADO;
  for (k = 0; k < nPrefOff; k++)
    if (!strcmp(prefOff[k], chave) || !strcmp(prefOff[k], desativar))
      return COTA_DESLIGADO;
  if ((k = fil_escolhida(chave)) >= 0) { *pos = k; return COTA_ESCOLHIDO_TV; }
  n = catordem_n();
  for (k = 0; k < n; k++)
    if (!strcmp(catordem_chave(k), chave)) { *pos = k; return COTA_ORDEM_CONTA; }
  for (k = 0; k < nPrefOrdem; k++)
    if (!strcmp(prefOrdem[k], chave)) { *pos = k; return COTA_ORDEM_LOCAL; }
  return COTA_MANIFESTO;
}

// The catalogs the quota left out THIS pass, for montar() to register in
// fileiras.c AFTER the candidates (fil_registrar_se_couber). If they went in
// before, on a new list they would take the first on positions and the next
// pass's home would be made of them. Only the discovery thread touches it.
typedef struct { char chave[192], titulo[96], addon[64], tipo[8]; } ForaCota;
static ForaCota *foraCota;
static int nForaCota, capForaCota;
static void foraCotaGuardar(const Decl *d) {
  if (nForaCota >= capForaCota) {
    int cap = capForaCota ? capForaCota * 2 : 64;
    ForaCota *novo;
    if (cap > FIL_MAX) cap = FIL_MAX;
    if (nForaCota >= cap) return;          // the rows table wouldn't even fit
    novo = (ForaCota *)realloc(foraCota, sizeof *foraCota * (size_t)cap);
    if (!novo) return;
    foraCota = novo; capForaCota = cap;
  }
  snprintf(foraCota[nForaCota].chave, sizeof foraCota[nForaCota].chave, "%s", d->chave);
  snprintf(foraCota[nForaCota].titulo, sizeof foraCota[nForaCota].titulo, "%s", d->titulo);
  snprintf(foraCota[nForaCota].addon, sizeof foraCota[nForaCota].addon, "%s", d->nomeAddon);
  snprintf(foraCota[nForaCota].tipo, sizeof foraCota[nForaCota].tipo, "%s", d->tipo);
  nForaCota++;
}
static void foraCotaSoltar(void) {
  free(foraCota); foraCota = NULL; nForaCota = capForaCota = 0;
}

// FIRST SCAN: only decides. Returns a 0/1 vector per ELIGIBLE catalog (valid
// type+id and that doesn't require search), in manifest order, saying which
// ones the quota reads — or NULL when all fit (the common case, with no extra
// cost beyond the count) or when memory ran out (the old rule applies).
static char *escolherPelaCota(const char *corpo, const char *fim,
                              const char *addonId, const char *base, int max,
                              int *nElegiveis, int *promovidos) {
  const char *p = js_array(corpo, fim, "catalogs");
  CotaPrio *pr = NULL;
  int n = 0, cap = 0;
  char *escolhido;
  if (promovidos) *promovidos = 0;
  while (p) {
    const char *f = js_fim(p);
    char tipo[8] = "", id[96] = "", nome[96] = "", chave[192], desativar[352];
    js_texto(p, f, "type", tipo, sizeof tipo);
    js_texto(p, f, "id", id, sizeof id);
    js_texto_raiz_em(p, f, "name", nome, sizeof nome);
    if (tipo[0] && id[0] && !exigeBusca(p, f)) {
      if (n >= cap) {
        CotaPrio *novo;
        cap = cap ? cap * 2 : 64;
        novo = (CotaPrio *)realloc(pr, sizeof *pr * (size_t)cap);
        if (!novo) { free(pr); return NULL; }
        pr = novo;
      }
      // The SAME two keys that lerManifesto builds for the Decl.
      snprintf(chave, sizeof chave, "%s_%s_%s", addonId[0] ? addonId : base, tipo, id);
      snprintf(desativar, sizeof desativar, "%s_%s_%s_%s", base, tipo, id, nome);
      pr[n].nivel = prioCatalogo(chave, desativar, base, tipo, id, &pr[n].pos);
      n++;
    }
    p = js_prox(f);
  }
  *nElegiveis = n;
  if (n <= max) { free(pr); return NULL; }
  escolhido = (char *)malloc((size_t)n);
  if (escolhido) {
    int k = cota_escolher(pr, n, max, escolhido);
    if (promovidos) *promovidos = k;
  }
  free(pr);
  return escolhido;
}

// The version of the addon list with which the pass read the manifests (see
// the ghost pruning in montar()). Only the discovery thread touches it.
static unsigned versaoManifestos;

// Catalogs that only answer with search, summed over the pass: they no longer
// enter the Decl vector (they don't spend quota), and the log line that
// counted them stays.
static int nSoBuscaVolta;

// `ativo` = 0 for an addon TURNED OFF in the account: the manifest is read the
// same way (addons_manifesto_lido learns the id — row pruning and the
// account's collections need it) and the catalog names are registered, but no
// catalog becomes a row candidate, is left "outside the quota" or becomes a
// search target. Until the `addons_tem_catalogo(i)` guard went away (see the
// quota loop, in montar()) that was the effect, indirectly; without it, Pluto
// TV, Minha TV, FrostView and Fenix TV — turned off in the owner's account —
// got a row and even a guaranteed slot on the C9's home (24/09), and their
// source stayed out of the queries. Off is off in both places.
static int lerManifesto(int iAddon, const char *base, Decl *saida, int max,
                         int ativo, int *totalReal, int *promovidos) {
  char url[ADD_REQUEST_URL_MAX], addonId[96] = "", nome[96], tipo[8], id[96];
  char *corpo, *escolhido;
  const char *p, *fim;
  int n = 0, total = 0, e = 0, nEleg = 0;
  if (!addons_montar_url(iAddon, "/manifest.json", url, sizeof url)) return 0;
  // Already launched in parallel at the start of montar(); it only falls back to
  // the network here when this addon wasn't in the list at that instant.
  corpo = maniPegar(url);
  if (!corpo) corpo = rede_baixar(url, 20);
  if (!corpo) return 0;
  fim = corpo + strlen(corpo);
  // THE SAME BODY SERVES BOTH READERS. See addons_manifesto_lido: without this
  // line the addon's id and capabilities were only learned by whoever opened
  // the addons screen in Settings, and without the id no account collection
  // found the addon's own URL (issue #10).
  addons_manifesto_lido(iAddon, corpo);
  // ROOT key: a manifest has "id" also inside catalogs[] and behaviorHints, and
  // some addons write "catalogs" before "id" — the raw read brought a
  // CATALOG's id as if it were the addon's. See js_texto_raiz.
  js_texto_raiz(corpo, "id", addonId, sizeof addonId);
  escolhido = ativo ? escolherPelaCota(corpo, fim, addonId, base, max, &nEleg, promovidos)
                   : NULL;
  if (!ativo && promovidos) *promovidos = 0;
  p = js_array(corpo, fim, "catalogs");
  // No `n < max` in the condition: the rows vector may fill up, but the scan
  // goes on to the end of the manifest because the SEARCH catalogs tend to be
  // at its end (Xperience puts its own at 603/604 of 605). What stops writing
  // is the `if (n < max)` inside.
  while (p) {
    const char *f = js_fim(p);
    tipo[0] = id[0] = nome[0] = 0;
    js_texto(p, f, "type", tipo, sizeof tipo);
    js_texto(p, f, "id",   id,   sizeof id);
    // OBJECT ROOT, and not the first occurrence in the range. Bingecat writes
    // `extra: [{name:"skip"}, {name:"genre"}, ...]` BEFORE `name`, and js_texto
    // returned the first extra's name: its rows showed up as "Skip
    // - Filme", "Genre - Série" and "Search - Filme" in Settings and in the log.
    // It was that label, and not the manifest, that made issue #24 look like a
    // case of "catalog that requires a parameter" — "Search - Movie" was just
    // some catalog whose first extra was called search. Same trap already
    // described for the addon's "id" (js_texto_raiz), one level below.
    js_texto_raiz_em(p, f, "name", nome, sizeof nome);
    // Without a type or an id the catalog URL can't be built; and a catalog that
    // doesn't answer is worse than one row fewer.
    if (tipo[0] && id[0]) {
      Decl local, *d;
      int exige = exigeBusca(p, f), guardar = 0;
      registrarNomeCatalogo(base, tipo, id, nome);
      if (!ativo) { p = js_prox(f); continue; }
      if (!exige) {
        char addonNome[96] = "";
        const char *extra = js_array(p, f, "extra");
        int aceitaGenero = 0;
        while (extra) {
          const char *xf = js_fim(extra);
          char xnome[32] = "";
          js_texto(extra, xf, "name", xnome, sizeof xnome);
          if (!strcmp(xnome, "genre")) { aceitaGenero = 1; break; }
          extra = js_prox(xf);
        }
        if (!aceitaGenero && ate(p, f, "\"genre\""))
          aceitaGenero = 1; // formato legado em extraSupported
        js_texto_raiz(corpo, "name", addonNome, sizeof addonNome);
        registrarDiscover(iAddon, tipo, id, nome,
                          addonNome[0] ? addonNome : addonId, aceitaGenero);
      }
      // WHO THE QUOTA READS comes from escolherPelaCota; with no choice (all fit,
      // or memory ran out) the old rule applies, the first ones until full. A
      // catalog that requires search never gets in: it is removed right after
      // in montar(), and up to 1.4.5 it took a quota slot until then.
      if (exige) nSoBuscaVolta++;
      else {
        guardar = (escolhido && e < nEleg) ? escolhido[e] : (n < max);
        if (n >= max) guardar = 0;
        e++;
        total++;
      }
      // Outside the vector: uses a scratch Decl just to decide/register the search.
      d = guardar ? &saida[n] : &local;
      memset(d, 0, sizeof *d);
      d->base = base;
      // SEARCH: looks for "search" inside THIS catalog's `extra`/`extraSupported`
      // block (the range [p,f) is its object, so it doesn't leak into the
      // neighbor).
      //
      // Movies and series only. Akashi declares search on `event` and `channel`
      // too, and AIOStreams on `collections` — types this app has no screen to
      // show. Querying would be traffic that comes to nothing.
      { d->buscavel = catalogoBuscavel(p, f, tipo);
        // Registers HERE, and not afterwards by scanning the Decl vector.
        //
        // Xperience declares 605 catalogs and puts its two SEARCH ones in the
        // two LAST positions (603 and 604). Any cap on the home's rows
        // vector — 64, 256, whatever number — cuts exactly the catalogs that
        // matter to search. The two subjects have no reason to share a limit:
        // it's 16 search targets against hundreds of rows.
        if (d->buscavel) {
          char rotulo[96], nomeAddon[96] = "";
          // MANIFEST root: "name" also exists in each catalogs[] and some
          // manifests write catalogs before name (see addons.c).
          js_texto_raiz(corpo, "name", nomeAddon, sizeof nomeAddon);
          formatarTitulo(nome, tipo, rotulo, sizeof rotulo);
          desc_alvo_busca(base, tipo, id, rotulo,
                          nomeAddon[0] ? nomeAddon
                                       : (addonId[0] ? addonId : "addon"));
        } }
      d->exigeParam = exige;
      snprintf(d->tipo, sizeof d->tipo, "%s", tipo);
      snprintf(d->id,   sizeof d->id,   "%s", id);
      snprintf(d->chave, sizeof d->chave, "%s_%s_%s",
               addonId[0] ? addonId : base, tipo, id);
      snprintf(d->desativar, sizeof d->desativar, "%s_%s_%s_%s", base, tipo, id, nome);
      formatarTitulo(nome, tipo, d->titulo, sizeof d->titulo);
      // Readable name of the addon, for the "de <addon>" line under the results
      // row's title. The manifest has `name`; without it the id stays.
      { char an[96] = "";
        js_texto_raiz(corpo, "name", an, sizeof an);
        snprintf(d->nomeAddon, sizeof d->nomeAddon, "%s",
                 an[0] ? an : (addonId[0] ? addonId : "addon")); }
      if (guardar) n++;
      else if (!exige) foraCotaGuardar(d);
    }
    p = js_prox(f);
  }
  free(escolhido);
  free(corpo);
  if (totalReal) *totalReal = total;
  return n;
}

// --- READING THE CATALOGS IN PARALLEL ----------------------------------------
//
// It was up to 16 GETs in SERIES, 25 s timeout each. Measured on the Mac: 8.7
// s between the first row appearing (4.0 s) and the catalog being complete
// (12.8 s), and on the TV it's worse. They are INDEPENDENT requests — nothing
// in lerCatalogo/deMeta touches shared state (the genre table is const), and
// rede_baixar already runs in three threads in the search.
//
// THE ORDER OF THE ROWS MUST BE PRESERVED: it comes from art/fileiras.txt and
// is the owner's preference. That is why the threads each write into THEIR
// own bucket and whoever assembles walks in order, waiting for bucket k to
// become ready. The result is the same order as before, with the time of the
// LARGEST request instead of the SUM.
#define CAT_FIOS 3

typedef struct {
  const Decl *d;        // only for whoever assembles; the thread reads the copies below
  char base[800], tipo[8], id[96];
  CatItem itens[MAX_POR_FILEIRA];
  int  n;
  int  respondeu;
  int  pronto;
  int  largada;         // quem monta desistiu de esperar (ver CAT_ESPERA_*)
  unsigned long long inicioMs;   // when a thread picked it up; 0 = in the queue
} TarefaCat;

// A ROUND HAS A SHARED OWNER: whoever assembles and each thread. The last one
// to let go frees it. It is what lets whoever assembles move on without
// pthread_join — with a catalog dropped for being slow, or a pass doomed
// midway — and the thread finish its request without writing into anyone's
// memory.
typedef struct {
  TarefaCat *t;
  int nT, prox, refs, fechada;
  unsigned long long inicioMs, ultimoProntoMs;
} RodadaCat;

// THE SLOW CATALOG'S CAP. Both must hold together, with the round's queue
// already empty: CAT_ESPERA_SILENCIO_MS with NO catalog finishing, and this one
// in flight for CAT_ESPERA_MIN_MS. The first separates "the network is slow
// for everyone" (then all keep arriving and nobody is dropped) from "just one
// is hanging"; the second protects the catalog that only started late. The
// network timeout stays at 8 s (lerCatalogo); this is how long the HOME
// waits, not how long the request lives.
#ifndef CAT_ESPERA_SILENCIO_MS
#define CAT_ESPERA_SILENCIO_MS 2500
#endif
#ifndef CAT_ESPERA_MIN_MS
#define CAT_ESPERA_MIN_MS      4000
#endif

// Recovers the last good response of the same row. The published catalog may
// be the previous startup's snapshot; keeping the window by KEY prevents a
// timeout from turning a partial response into a visual reordering. The copy
// is made before the next publication, when the indexes still point to the
// block currently being drawn.
static int linhaAnterior(const char *chave, CatItem *saida, int max,
                         CatFileira *meta) {
  // The live catalogue can belong to a previous profile even while that
  // profile's add-on URL remains configured. Without the accepted snapshot
  // for the current owner/profile/config, none of its item bodies are safe to
  // reuse.
  if (!homeestado_contexto_valido() || !homeestado_tem_fileira(chave)) return 0;
  return cat_copiar_fileira(chave, saida, max, meta);
}

static int fileiraMontada(const CatFileira *v, int n, const char *chave) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i].chave, chave)) return 1;
  return 0;
}

static int fileiraPodeSerPreservada(const CatFileira *f) {
  if (!f || !f->chave[0]) return 0;
  if (f->base[0] && (catordem_tem_configuracao() || col_tem_conta()) &&
      !catordem_selecionada(f->chave) && !fil_ligada_local(f->chave)) return 0;
  return homeestado_contexto_valido() &&
         homeestado_tem_fileira(f->chave);
}

static void ordenarPorSnapshot(CatFileira *fil, int n) {
  int i;
  if (!fil || n < 2 || !homeestado_contexto_valido()) return;
  for (i = 1; i < n; i++) {
    CatFileira atual = fil[i];
    int rank = homeestado_ordem_fileira(atual.chave), j = i;
    while (j > 0) {
      int anterior = homeestado_ordem_fileira(fil[j - 1].chave);
      if (anterior < 0 || (rank >= 0 && anterior <= rank)) break;
      fil[j] = fil[j - 1];
      j--;
    }
    fil[j] = atual;
  }
}

// A missing manifest/timeout is not an order to erase the previous structure.
// Re-attaches the rows not yet produced in this round, keeping the key and the
// snapshot's good items. New rows still only enter when they were declared and
// answered in this round.
static void preservarFileirasAusentes(CatItem **lote, int *n, int *cap,
                                       CatFileira *fil, int *nFil) {
  int r;
  CatItem tmp[MAX_POR_FILEIRA];
  if (!lote || !*lote || !n || !cap || !fil || !nFil) return;
  for (r = 0; r < cat_n_fileiras() && *nFil < CAT_FIL_MAX; r++) {
    const CatFileira *old = cat_fileira(r);
    int got, need;
    if (!old || !old->chave[0] || fileiraMontada(fil, *nFil, old->chave)) continue;
    // Reuse bytes only from the accepted snapshot for this exact owner,
    // profile, and configuration. A still-configured URL does not make items
    // from the previous profile safe to copy.
    if (!fileiraPodeSerPreservada(old)) continue;
    got = linhaAnterior(old->chave, tmp, MAX_POR_FILEIRA, NULL);
    if (!got && !old->estado) continue;
    need = *n + got;
    if (need > *cap) {
      int alvo = *cap ? *cap * 2 : 128;
      while (alvo < need) alvo *= 2;
      CatItem *novo = realloc(*lote, sizeof(CatItem) * (size_t)alvo);
      if (!novo) return;
      *lote = novo; *cap = alvo;
    }
    if (got) memcpy(*lote + *n, tmp, sizeof(CatItem) * (size_t)got);
    fil[*nFil] = *old;
    fil[*nFil].ini = *n; fil[*nFil].n = got;
    (*n) += got; (*nFil)++;
  }
}

static pthread_mutex_t catTrava = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long descAgoraMs(void);

// Sob catTrava.
static void rodadaSoltarLocked(RodadaCat *r) {
  if (--r->refs == 0) { free(r->t); free(r); }
}
// Whoever assembles finished the round (entirely, or gave up): no thread
// picks up a new request from it, and the last one out frees it.
static void rodadaSoltar(RodadaCat *r) {
  pthread_mutex_lock(&catTrava);
  r->fechada = 1;
  rodadaSoltarLocked(r);
  pthread_mutex_unlock(&catTrava);
}

static void *fioCatalogo(void *u) {
  RodadaCat *r = u;
  for (;;) {
    int meu, got, respondeu = 0;
    TarefaCat *t;
    pthread_mutex_lock(&catTrava);
    if (r->fechada || r->prox >= r->nT) {
      rodadaSoltarLocked(r);
      pthread_mutex_unlock(&catTrava);
      return NULL;
    }
    meu = r->prox++;
    t = &r->t[meu];
    t->inicioMs = descAgoraMs();
    pthread_mutex_unlock(&catTrava);

    got = lerCatalogo(t->base, t->tipo, t->id, t->itens,
                      MAX_POR_FILEIRA, MAX_POR_FILEIRA, &respondeu);

    pthread_mutex_lock(&catTrava);
    t->n = got;
    t->respondeu = respondeu;
    t->pronto = 1;
    r->ultimoProntoMs = descAgoraMs();
    pthread_mutex_unlock(&catTrava);
  }
}

// "Continue watching" from local progress (progresso.c), in the same format
// that trakt_continuar returns: imdb (composite for series), type,
// percentage, season/episode. The art and text come from the profile's addon.
// Most recent first (prog_ler already sorts). What is between 1% and 90%
// enters, the same limits as home_registrar_retorno; a finished title is not
// "continue". The next episode of a finished series is left for later.
static int continuarLocal(CatItem *saida, int max) {
  static ProgRegistro regs[PROG_MAX];
  int k, i, n = 0;
  k = prog_ler(regs, PROG_MAX);
  for (i = 0; i < k && n < max; i++) {
    const ProgRegistro *r = &regs[i];
    const char *id = r->contentId;
    CatItem *d;
    double p;
    int j, repetido = 0;
    if (r->durSeg <= 1.0) {
      if (!(r->episodio > 0 && r->posSeg >= 60.0 &&
            r->posSeg < 4.0 * 3600.0)) continue;
      p = 0.01; // started, but the percentage only comes with the metadata's runtime
    } else {
      if (r->durSeg < 60.0) continue;
      p = r->posSeg / r->durSeg;
      if (p < 0.01 || p >= 0.90) continue;
    }
    // Records saved before the alias used the ID of each arc's card.
    // When reading, we gather that progress under the main series and the
    // corresponding season, without losing the position the person already had.
    if (r->episodio > 0) {
      int indice = cat_indice_por_imdb(r->contentId);
      const CatItem *card = indice >= 0 ? cat_item(indice) : NULL;
      if (card && card->imdbFonte[0] && card->temporadaFonte == r->temporada)
        id = card->imdbFonte;
    }
    // A series with several saved episodes enters ONCE, at the most recent.
    for (j = 0; j < n; j++) {
      char anterior[24];
      prog_content_id(anterior, sizeof anterior, saida[j].imdb, NULL, NULL);
      if (!strcmp(anterior, id)) { repetido = 1; break; }
    }
    if (repetido) continue;
    d = &saida[n];
    memset(d, 0, sizeof *d);
    d->progresso = (int)(100.0 * p);
    // The instant is already here, in the record: stamping now spares the
    // lookup by key that instanteDaConta would do later, and survives the
    // compaction of trakt_enfeitar_lote. See retomadoMs in catalogo.h.
    d->retomadoMs = r->lastWatchedMs;
    if (r->episodio > 0) {
      d->temporada = r->temporada;
      d->episodio  = r->episodio;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", id,
               r->temporada ? r->temporada : 1, r->episodio);
      snprintf(d->tipo, sizeof d->tipo, "series");
    } else {
      snprintf(d->imdb, sizeof d->imdb, "%s", id);
      snprintf(d->tipo, sizeof d->tipo, "movie");
    }
    n++;
  }
  if (n) printf("[desc] continuar assistindo local: %d\n", n);
  return n;
}

// --- "CONTINUE WATCHING": THE TWO SOURCES, MERGED ------------------------------
//
// THE DEFECT (issue #5, "Nuvio Sync Issue"). The line was
//   `if (nContinuar == 0 && !trakt_ativo()) nContinuar = continuarLocal(...)`
// that is: with Trakt linked the row came EXCLUSIVELY from Trakt and the Nuvio
// ACCOUNT's progress — which is what arrives from the person's phone, via
// syncprog.c -> progresso.c, and what continuarLocal reads — was simply
// ignored. The two halves of the report are this single line:
//   "I watch on my phone and on the TV it doesn't show up in Continue watching"
//     -> the account record existed on disk and was never read;
//   "movies and series I never watched show up"
//     -> they came from Trakt's old /sync/playback, which keeps everything
//        any Trakt client ever paused, and the Trakt path did NOT apply the
//        1% to 90% limits that the local path always applied.
//
// WHY THE UNION IS THE RIGHT ANSWER, and not choosing one source: the two
// answer the same question about DIFFERENT universes. Trakt knows what the
// person watched on any Trakt client; the Nuvio account knows what they
// watched on their Nuvio devices. Choosing one throws away half the history,
// and that is what happened — in either direction the owner loses. Dedup by
// imdb and sort by most recent instant gives what he asked for: a single row,
// with what he watched, wherever he watched it.
//
// WHEN THE TWO DISAGREE ABOUT THE SAME TITLE, THE MOST RECENT WINS. And here
// is the approximation that remains: `trakt_continuar` does NOT expose the
// `paused_at` that comes in /sync/playback's JSON, so the instant of a Trakt
// item is only known when there is a local record with the same key
// (prog_por_chave). With no instant, the Trakt item loses to what has an
// instant and keeps the relative position Trakt gave it. Exposing `paused_at`
// in trakt.c swaps this rule for an exact comparison; until then, unknown data
// sorts AFTER known instead of becoming an invented instant.
// 12 and not 8 (19/09, issue #66): with Trakt's "up next" items entering in
// addition to the paused ones, 8 places were all paused ones and the "up next"
// never appeared. trakt_continuar sorts by instant before delivering.
#define CONT_MAX 12

// The limits the local path always had and Trakt's didn't: the same as
// home_registrar_retorno. Below 1% it hasn't started, from 90% on it's over —
// and "continue" is neither.
static int emAndamento(int pct) { return pct >= 1 && pct < 90; }

// WHEN this item was last seen, in ms. 0 = unknown.
//
// Three sources, in order of trust:
//   1. the instant that came WITH the item. Trakt's is the `paused_at` from
//      /sync/playback; the account's is the last_watched that syncprog
//      already reconciled between phone and TV. Both are stamped at the origin.
//   2. this title's LOCAL record, when the item brought no instant — it is the
//      case of a Trakt item that this device also watched.
//   3. nothing. Then the tiebreak is the order the source itself gave, and not
//      an invented date (see the `ord` field in montarContinuar).
//
// Step 2 existed alone before, and was insufficient: a title that the person
// watches ONLY on another device and through another Trakt client has no
// local record at all, so EVERY Trakt item came in with instant 0 and the row
// sorted by response order.
static long long instanteDaConta(const CatItem *c) {
  ProgRegistro r;
  char id[24], chave[48];
  int temp = c->temporada, ep = c->episodio;
  if (c->retomadoMs > 0) return c->retomadoMs;
  prog_content_id(id, sizeof id, c->imdb, &temp, &ep);
  prog_chave(chave, sizeof chave, id, temp, ep);
  if (!prog_por_chave(chave, &r)) return 0;
  return r.lastWatchedMs;
}

// 1 when the two items are the SAME TITLE. The test is continuarLocal's:
// compares only the part before the ':', because "tt123:4:9" and "tt123:1:2"
// are two episodes of the same series and the row shows the series once.
static int mesmaObra(const CatItem *a, const CatItem *b) {
  char ia[24], ib[24];
  prog_content_id(ia, sizeof ia, a->imdb, NULL, NULL);
  prog_content_id(ib, sizeof ib, b->imdb, NULL, NULL);
  return ia[0] && !strcmp(ia, ib);
}

// The progress comes from Trakt/Simkl or the account, with no text for the
// interface. Querying the /meta of this profile's catalog addon by IMDb also
// works when the title doesn't appear in any row of the Home. One query per
// item, in parallel, without blocking the drawing thread.
typedef struct {
  CatItem *itens;
  unsigned char *localizados;
  int n, prox, encontrados;
  char base[600];
  pthread_mutex_t trava;
} MetaContinuar;

static void *metaContinuarFio(void *arg) {
  MetaContinuar *job = arg;
  for (;;) {
    int i;
    char id[24], url[900], *corpo;
    const char *m, *obj, *fim;
    char titulo[sizeof job->itens[0].titulo] = "";
    char sinopse[sizeof job->itens[0].sinopse] = "";
    char poster[sizeof job->itens[0].poster] = "";
    char fundo[sizeof job->itens[0].backdrop] = "";
    char logo[sizeof job->itens[0].logo] = "";
    char duracao[40] = "", ano[40] = "";
    char idMeta[64] = "";
    pthread_mutex_lock(&job->trava);
    i = job->prox++;
    pthread_mutex_unlock(&job->trava);
    if (i >= job->n) break;
    if (strncmp(job->itens[i].imdb, "tt", 2)) continue;
    snprintf(id, sizeof id, "%s", job->itens[i].imdb);
    { char *ep = strchr(id, ':'); if (ep) *ep = 0; }
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", job->base,
             !strcmp(job->itens[i].tipo, "series") ? "series" : "movie", id);
    corpo = rede_baixar(url, 5);
    if (!corpo) continue;
    m = strstr(corpo, "\"meta\"");
    obj = m ? strchr(m, '{') : NULL;
    fim = obj ? js_fim(obj) : NULL;
    if (!obj || !fim) { free(corpo); continue; }
    js_texto_raiz_em(obj, fim, "id", idMeta, sizeof idMeta);
    if (idMeta[0] && strcmp(idMeta, id)) { free(corpo); continue; }
    js_texto_raiz_em(obj, fim, "name", titulo, sizeof titulo);
    js_texto_raiz_em(obj, fim, "description", sinopse, sizeof sinopse);
    js_texto_raiz_em(obj, fim, "poster", poster, sizeof poster);
    js_texto_raiz_em(obj, fim, "background", fundo, sizeof fundo);
    js_texto_raiz_em(obj, fim, "logo", logo, sizeof logo);
    js_texto_raiz_em(obj, fim, "runtime", duracao, sizeof duracao);
    js_texto_raiz_em(obj, fim, "releaseInfo", ano, sizeof ano);
    // Without the addon's name, this item stays pending. Never publish the title
    // from Trakt, Simkl or Cinemeta as a temporary substitute.
    if (titulo[0]) {
      CatItem *it = &job->itens[i];
      snprintf(it->titulo, sizeof it->titulo, "%s", titulo);
      if (sinopse[0]) snprintf(it->sinopse, sizeof it->sinopse, "%s", sinopse);
      if (poster[0]) snprintf(it->poster, sizeof it->poster, "%s", poster);
      if (fundo[0]) {
        snprintf(it->backdrop, sizeof it->backdrop, "%s", fundo);
        snprintf(it->backdropCatalogo, sizeof it->backdropCatalogo, "%s", fundo);
      } else if (poster[0])
        snprintf(it->backdrop, sizeof it->backdrop, "%s", poster);
      if (logo[0] && !ehSvg(logo) && strcmp(logo, it->poster))
        snprintf(it->logo, sizeof it->logo, "%s", logo);
      { char *tr = strstr(ano, "\xe2\x80\x93"); if (tr) *tr = 0; }
      if (ano[0] || duracao[0])
        snprintf(it->meta, sizeof it->meta, "%.20s%s%.20s", ano,
                 ano[0] && duracao[0] ? "  \xc2\xb7  " : "", duracao);
      if (duracao[0]) {
        int minutos = atoi(duracao);
        if (minutos > 0) {
          int restanteEstimado = -1;
          // The pull may bring a position without a duration. Estimate the bar from the
          // title's runtime; the player uses the absolute position to resume.
          char chave[48]; ProgRegistro pr;
          prog_chave(chave, sizeof chave, it->imdb, it->temporada, it->episodio);
          if (prog_por_chave(chave, &pr) && pr.durSeg <= 1.0 && pr.posSeg > 0 &&
              pr.posSeg < minutos * 60.0) {
            int pct = (int)(100.0 * pr.posSeg / (minutos * 60.0));
            it->progresso = pct < 1 ? 1 : pct > 89 ? 89 : pct;
            restanteEstimado = (int)((minutos * 60.0 - pr.posSeg) / 60.0 + 0.5);
          }
          it->restanteMin = restanteEstimado >= 0 ? restanteEstimado : it->progresso > 0
            ? minutos - minutos * it->progresso / 100 : minutos;
        }
      }
      snprintf(it->genero, sizeof it->genero, "%s",
               i18n(!strcmp(it->tipo, "series") ? "Programa de TV" : "Filme"));
      it->nota = (int)(js_num(obj, fim, "imdbRating", 0.0) * 10.0 + 0.5);
      if (it->nota > 99) it->nota /= 10;
      // The episode names, including "up next", belong to the same
      // addon /meta. If there is no videos[] the card shows only S/E.
      if (it->episodio > 0 && !strcmp(it->tipo, "series")) {
        const char *v = js_array(obj, fim, "videos");
        while (v) {
          const char *vf = js_fim(v);
          char videoId[64] = "";
          js_texto(v, vf, "id", videoId, sizeof videoId);
          if (!strcmp(videoId, it->imdb)) {
            js_texto(v, vf, "name", it->nomeEpisodio, sizeof it->nomeEpisodio);
            if (it->progresso == 0) {
              char quando[40] = "";
              if (!js_texto(v, vf, "released", quando, sizeof quando))
                js_texto(v, vf, "firstAired", quando, sizeof quando);
              cwo_marcar_estreia(it->imdb,
                                 quando[0] ? js_ms_iso(quando) : CWO_SEM_DATA);
            }
            break;
          }
          v = js_prox(vf);
        }
      }
      if (job->localizados) job->localizados[i] = 1;
      pthread_mutex_lock(&job->trava);
      job->encontrados++;
      pthread_mutex_unlock(&job->trava);
    }
    free(corpo);
  }
  return NULL;
}

static int nomeXperience(const char *nome) {
  const char *p;
  for (p = nome; p && *p; p++)
    if (!strncasecmp(p, "xperience", 10)) return 1;
  return 0;
}

static int contemSemCaixa(const char *texto, const char *trecho) {
  size_t n = strlen(trecho);
  for (; texto && *texto; texto++)
    if (!strncasecmp(texto, trecho, n)) return 1;
  return 0;
}

static int addonMetaPreferido(void) {
  int melhor = -1;
  for (int i = 0; i < addons_n(); i++) {
    if (!addons_tem_meta(i) ||
        contemSemCaixa(addons_nome(i), "cinemeta") ||
        contemSemCaixa(addons_base(i), "cinemeta.strem.io")) continue;
    if (melhor < 0 || nomeXperience(addons_nome(i))) {
      melhor = i;
      if (nomeXperience(addons_nome(i))) break;
    }
  }
  return melhor;
}

static void localizarContinuar(CatItem *itens, int n, unsigned char *localizados) {
  MetaContinuar job;
  pthread_t fios[4];
  int i, melhor, criados = 0;
  if (n <= 0 || n > CONT_MAX) return;
  if (localizados) memset(localizados, 0, (size_t)n);
  if (perfis_precisa_escolher() ||
      addons_perfil_da_lista() != perfis_ativo()) return;
  // Xperience usually supplies the account's localized text. Cinemeta was
  // already used to fill gaps; repeating its answer here would keep English.
  melhor = addonMetaPreferido();
  if (melhor < 0) return;
  memset(&job, 0, sizeof job);
  job.itens = itens; job.localizados = localizados; job.n = n;
  snprintf(job.base, sizeof job.base, "%s", addons_base(melhor));
  pthread_mutex_init(&job.trava, NULL);
  for (i = 0; i < 3 && i < n; i++)
    if (pthread_create(&fios[criados], NULL, metaContinuarFio, &job) == 0)
      criados++;
  metaContinuarFio(&job);
  for (i = 0; i < criados; i++) pthread_join(fios[i], NULL);
  pthread_mutex_destroy(&job.trava);
  if (job.encontrados)
    printf("[desc] continuar assistindo: %d metadado(s) do addon %s\n",
           job.encontrados, addons_nome(melhor));
}

// An anthology's episodes use the main series' ID, but the catalog keeps the
// arcs as separate cards. The addon's meta may not even have the main series;
// and, when it does, its title/art hide which arc was watched. Prefer the
// season's card. For the other titles, the catalog only serves as a fallback
// if the metadata addon didn't find the item.
static int metaContinuarDoCatalogo(CatItem *it, int preferirArco) {
  char id[24];
  int escolhido = -1;
  CatItem antigo;
  prog_content_id(id, sizeof id, it->imdb, NULL, NULL);
  if (!id[0]) return 0;
  if (preferirArco && it->temporada > 0)
    for (int j = 0; j < cat_n(); j++) {
      const CatItem *c = cat_item(j);
      if (c && c->imdbFonte[0] && !strcmp(c->imdbFonte, id) &&
          c->temporadaFonte == it->temporada && c->titulo[0] &&
          (c->poster[0] || c->backdrop[0])) { escolhido = j; break; }
    }
  if (escolhido < 0 && !preferirArco)
    escolhido = cat_indice_por_imdb(id);
  if (escolhido < 0) return 0;
  const CatItem *card = cat_item(escolhido);
  if (!card || !card->titulo[0] || (!card->poster[0] && !card->backdrop[0])) return 0;
  antigo = *it;
  *it = *card;
  snprintf(it->imdb, sizeof it->imdb, "%s", antigo.imdb);
  snprintf(it->tipo, sizeof it->tipo, "%s", antigo.tipo);
  it->progresso = antigo.progresso;
  it->temporada = antigo.temporada;
  it->episodio = antigo.episodio;
  it->retomadoMs = antigo.retomadoMs;
  if (antigo.restanteMin > 0) it->restanteMin = antigo.restanteMin;
  if (antigo.nomeEpisodio[0])
    snprintf(it->nomeEpisodio, sizeof it->nomeEpisodio, "%s", antigo.nomeEpisodio);
  return 1;
}

// A card opened only through the collection is not necessarily part of the
// Home's saved catalog. After a restart, the anthology's progress still points
// to the main series, but the profile's metadata addon may not have that
// series. Fetching the canonical cover in that case keeps the title from
// disappearing from the row; when the arc comes back to the catalog, it
// replaces this card on the next rebuild.
static int metaContinuarMonsterReserva(CatItem *it) {
  char id[24];
  unsigned char localizado = 0;
  MetaContinuar job;
  prog_content_id(id, sizeof id, it->imdb, NULL, NULL);
  if (strcmp(id, "tt13207736")) return 0;
  memset(&job, 0, sizeof job);
  job.itens = it;
  job.localizados = &localizado;
  job.n = 1;
  snprintf(job.base, sizeof job.base, "https://v3-cinemeta.strem.io");
  pthread_mutex_init(&job.trava, NULL);
  metaContinuarFio(&job);
  pthread_mutex_destroy(&job.trava);
  if (!localizado) return 0;
  snprintf(it->titulo, sizeof it->titulo, "%s",
           ajustes_idioma_ingles() ? "Monster" : "Monstros");
  return 1;
}

// The account may bring the episode before any of the arc's collections
// loads. Even without a /meta response, the season's identity is enough to
// keep the item visible and open the main series at the right episode. The art
// arrives on the next rebuild when the catalog or the metadata is available.
static int metaContinuarMonsterTemporada(CatItem *it) {
  static const char *pt[] = {
    "", "Monstro: A História de Jeffrey Dahmer", "Monstros: Irmãos Menendez",
    "Monstro: A História de Ed Gein", "Monstro: A História de Lizzie Borden"
  };
  static const char *en[] = {
    "", "Monster: The Jeffrey Dahmer Story", "Monsters: The Menendez Brothers",
    "Monster: The Ed Gein Story", "Monster: The Lizzie Borden Story"
  };
  char id[24];
  prog_content_id(id, sizeof id, it->imdb, NULL, NULL);
  if (strcmp(id, "tt13207736") || it->temporada < 1 || it->temporada > 4)
    return 0;
  snprintf(it->titulo, sizeof it->titulo, "%s",
           ajustes_idioma_ingles() ? en[it->temporada] : pt[it->temporada]);
  return 1;
}

static void complementarContinuarDoCatalogo(CatItem *itens, int n,
                                             unsigned char *localizados) {
  for (int i = 0; i < n; i++) {
    if (metaContinuarDoCatalogo(&itens[i], 1)) {
      localizados[i] = 1;
    } else {
      if (!localizados[i] && metaContinuarDoCatalogo(&itens[i], 0))
        localizados[i] = 1;
      if (!localizados[i] && metaContinuarMonsterReserva(&itens[i]))
        localizados[i] = 1;
      if (metaContinuarMonsterTemporada(&itens[i])) localizados[i] = 1;
    }
  }
}

// A candidate for the row, with what is known about WHEN it happened.
typedef struct { CatItem *item; long long ms; int ord; } Cand;

// The row is also rebuilt OUTSIDE the full cycle (issue #38), by the
// desc_refazer_continuar thread. The static buffers below — and those of
// trakt_enfeitar_lote, also called by trakt_social — don't allow two
// assemblers at the same time, so the lock covers BOTH uses in montar().
static pthread_mutex_t contTrava = PTHREAD_MUTEX_INITIALIZER;

// Applies to a REMOTE batch (Trakt or Simkl) the 1% to 90% limits and the
// cross-check with the newest local record. Compacts in place; returns how
// many were left. `aSeguir` says which items are "up next" (they enter at 0%).
static int filtrarRemoto(CatItem *v, int n, int (*aSeguir)(const char *),
                         int *fora) {
  int i, w;
  for (i = 0, w = 0; i < n; i++) {
    // "UP NEXT" (issue #66) enters at 0%: it is the next episode of a series
    // whose last one finished. It isn't "paused", but it is "continue".
    if (!aSeguir(v[i].imdb) && !emAndamento(v[i].progresso)) { (*fora)++; continue; }
    // THE NEWEST LOCAL RECORD BEATS THE REMOTE RESPONSE. Without this cross-check
    // the row's rebuild (issue #38) read a /sync/playback that hadn't yet
    // received the scrobble we had just sent: the finished title came back as
    // "in progress" for a few minutes. The tiebreak is by instant — a local
    // record OLDER than the remote paused_at rules nothing.
    { ProgRegistro r; char id[24], chave[48];
      int tt = v[i].temporada, ee = v[i].episodio;
      prog_content_id(id, sizeof id, v[i].imdb, &tt, &ee);
      prog_chave(chave, sizeof chave, id, tt, ee);
      if (prog_por_chave(chave, &r) && r.durSeg > 1.0 &&
          r.lastWatchedMs > v[i].retomadoMs) {
        int pct = (int)(100.0 * r.posSeg / r.durSeg);
        // AN "UP NEXT" OPENED AND DROPPED AT THE START DOES NOT LEAVE THE ROW. Seen
        // on the C9 on 22/09: opening Adolescence's "Up next" (S1E2) and going
        // back at 30 s saved 0.8% locally, newer than Trakt; the pct became 0,
        // fell outside 1-90% and the series VANISHED from Continue watching —
        // the next episode the app had just offered. Below 1% it stays an
        // "up next" (progress 0); from the end upward (>90%) it leaves, as
        // before, because then it finished. Applies to Trakt and Simkl
        // (aSeguir).
        if (pct < 1 && aSeguir(v[i].imdb)) pct = 0;
        else if (!emAndamento(pct)) { (*fora)++; continue; }
        v[i].progresso = pct;
      } }
    if (w != i) v[w] = v[i];
    w++;
  }
  return w;
}

static int montarContinuar(CatItem *saida, int max, unsigned char *localizados) {
  // static: two batches of 12 CatItem exceed 350 KB and montar() runs once, in
  // a single thread — the same reason as the Decl vector further below.
  static CatItem doTrakt[CONT_MAX], daConta[CONT_MAX];
  // Three sources: account, Trakt and Simkl, each with up to CONT_MAX.
  static Cand juntos[CONT_MAX * 3];
  // The REMOTES in a single list (Trakt and Simkl), by pointer. It is the one
  // the account faces below: for the rule "the same title enters once, the
  // most recent wins", Trakt and Simkl are the same question asked of two
  // services.
  static CatItem *remotos[CONT_MAX * 2];
  // The Simkl batch goes on the HEAP and only when requested: 12 CatItem are
  // ~190 KB, and on Samsung (WebAssembly's 128 MiB cap) you don't pay that in
  // BSS for someone who never linked Simkl.
  CatItem *doSimkl = NULL;
  int nT, nS = 0, nR = 0, nL, nJ = 0, i, j, fora = 0, repetidos = 0;

  // SOURCE CHOSEN IN SETTINGS (AJ_CWF_*). 0 = all, 1 = Nuvio account only, 2 =
  // Trakt only, 3 = Simkl only. It exists because someone who uses the Nuvio
  // account and also has Trakt on through another client saw the other
  // device's "Continue" appear here without having asked for it.
  //
  // "BOTH" INCLUDES SIMKL WHEN LINKED (issue #110). Whoever linked Simkl on
  // this TV said they track through it; leaving it out of the default would
  // repeat #5's defect — a linked source silently ignored. Whoever didn't
  // link it pays nothing: with no token, no request goes out.
  int fonte = ajustes_cw_fonte();
  int querConta = fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_CONTA;
  int querTrakt = fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_TRAKT;
  int querSimkl = (fonte == AJ_CWF_AMBAS || fonte == AJ_CWF_SIMKL) && simkl_ativo();

  if (max > CONT_MAX) max = CONT_MAX;
  nT = querTrakt ? trakt_continuar(doTrakt, CONT_MAX) : 0;
  // The limits NOW apply to all sources. Without this, /sync/playback returns
  // what any client paused once — including titles at 0% and titles almost
  // finished, which is the report's "I never watched this".
  nT = filtrarRemoto(doTrakt, nT, trakt_e_a_seguir, &fora);
  if (querSimkl) {
    doSimkl = (CatItem *)malloc(sizeof(CatItem) * CONT_MAX);
    if (doSimkl) {
      nS = simkl_continuar(doSimkl, CONT_MAX);
      nS = filtrarRemoto(doSimkl, nS, simkl_e_a_seguir, &fora);
    }
  }
  if (fonte == AJ_CWF_SIMKL && !simkl_ativo())
    printf("[desc] continuar assistindo: fonte Simkl sem vinculo; fileira vazia\n");

  // TRAKT AND SIMKL ON THE SAME TITLE: the one with the newest instant stays.
  // The two usually agree (many people sync one into the other), and two cards
  // of the same series would be the defect continuarLocal already avoids.
  for (i = 0; i < nT; i++) remotos[nR++] = &doTrakt[i];
  for (i = 0; i < nS; i++) {
    int k, achou = -1;
    for (k = 0; k < nR && achou < 0; k++)
      if (mesmaObra(remotos[k], &doSimkl[i])) achou = k;
    if (achou < 0) { remotos[nR++] = &doSimkl[i]; continue; }
    repetidos++;
    if (instanteDaConta(&doSimkl[i]) > instanteDaConta(remotos[achou]))
      remotos[achou] = &doSimkl[i];
  }
  nL = querConta ? continuarLocal(daConta, CONT_MAX) : 0;

  // THE ACCOUNT GOES FIRST because it is the DATED source (lastWatchedMs, which
  // syncprog already reconciled between phone and TV). The remote item
  // that speaks of the same title leaves: keeping both would put the same
  // series twice in the row, which is the defect continuarLocal already avoided
  // inside its own list.
  //
  // EXCEPT WHEN THE REMOTE IS NEWER ON THE SAME TITLE (issue #66): the account
  // had S1E1 at 3% from 8/9 and Trakt said "watched S1E1 fully on 19/9, up
  // next S1E2"; keeping the account put an already-watched episode in the row,
  // with the other one's "up next" badge. The instant decides, as in the rest
  // of this function.
  { static int pularLocal[CONT_MAX];
    memset(pularLocal, 0, sizeof pularLocal);
    for (i = 0; i < nR; i++)
      for (j = 0; j < nL; j++)
        if (mesmaObra(remotos[i], &daConta[j]) &&
            instanteDaConta(remotos[i]) > instanteDaConta(&daConta[j]))
          pularLocal[j] = 1;
  for (i = 0; i < nL && nJ < (int)(sizeof juntos / sizeof *juntos); i++) {
    if (pularLocal[i]) continue;
    juntos[nJ].item = &daConta[i];
    juntos[nJ].ms   = instanteDaConta(&daConta[i]);
    juntos[nJ].ord  = i;
    nJ++;
  }
  for (i = 0; i < nR && nJ < (int)(sizeof juntos / sizeof *juntos); i++) {
    int repetido = 0;
    for (j = 0; j < nL; j++)
      if (!pularLocal[j] && mesmaObra(remotos[i], &daConta[j])) { repetido = 1; break; }
    if (repetido) { repetidos++; continue; }
    juntos[nJ].item = remotos[i];
    juntos[nJ].ms   = instanteDaConta(remotos[i]);
    // HIGH BASE order: it ONLY decides when the two instants are unknown or
    // equal. With the paused_at read in trakt.c and simkl.c this became rare.
    // In that remaining set of cases the account comes first, each source in
    // the order it gave.
    juntos[nJ].ord  = 1000 + i;
    nJ++;
  } }

  // WHAT THE PERSON REMOVED DOES NOT COME BACK WITH THE OLD REMOTE. The DELETE
  // to Trakt, Simkl and the account goes out in a thread (ctxmenu.c), and
  // until each server reflects it, /sync/playback still returns the item —
  // with the paused_at from BEFORE the removal. prog_removido_vence compares
  // that instant with the removal's: older stays out; newer (watched again on
  // another device, or here) comes back.
  { int w = 0, tirados = 0;
    for (i = 0; i < nJ; i++) {
      if (prog_removido_vence(juntos[i].item->imdb, juntos[i].ms)) { tirados++; continue; }
      juntos[w++] = juntos[i];
    }
    nJ = w;
    if (tirados)
      printf("[desc] continuar assistindo: %d tirado(s) pela pessoa, remoto ainda nao refletiu\n",
             tirados); }

  // Insertion: stable, nJ <= 36, and runs once per discovery cycle.
  for (i = 1; i < nJ; i++) {
    int k = i;
    while (k > 0) {
      long long a = juntos[k].ms, b = juntos[k - 1].ms;
      int troca;
      if (a != b) troca = !b ? 0 : (!a ? 1 : a > b);
      else        troca = juntos[k].ord < juntos[k - 1].ord;
      if (!troca) break;
      { Cand t = juntos[k - 1]; juntos[k - 1] = juntos[k]; juntos[k] = t; }
      k--;
    }
  }

  // THE ORDERING CHOSEN IN SETTINGS (issue #127) — see cwordem.h. Until here the
  // list is by instant, which is the "Default" mode. "Streaming style" and
  // "Separate upcoming" send the "up next" items that haven't aired yet to the
  // end, by premiere; in the second the home still takes them out of this row
  // and builds "Proximos episodios" with them. `showUnairedNextUp` off removes
  // them for good (shouldShowNextUpEpisodeForContinueWatching from the web):
  // before, this preference was not read by anyone either.
  { static CwoItem cwo[CONT_MAX * 3];
    static Cand ordenados[CONT_MAX * 3];
    static int perm[CONT_MAX * 3];
    static const char *futIds[CONT_MAX * 3];
    long long agora = (long long)time(NULL) * 1000LL;
    int modo = ajustes_cw_ordem(), naoExibidos = ajustes_cw_mostrar_nao_exibidos();
    int escondidos = 0, semData = 0, principal, nFut = 0, mp, mf, w = 0;
    for (i = 0; i < nJ; i++) {
      const CatItem *c = juntos[i].item;
      CwoItem x;
      x.aSeguir = c->progresso == 0 &&
                  (trakt_e_a_seguir(c->imdb) || simkl_e_a_seguir(c->imdb));
      x.estreiaMs = x.aSeguir ? cwo_estreia(c->imdb) : CWO_SEM_DATA;
      // PER ITEM, so the field log says WHY an "up next" didn't become
      // upcoming: with no date it counts as aired (like the web's
      // `hasAired !== false`) and the Ordering doesn't move it.
      if (x.aSeguir && x.estreiaMs == CWO_SEM_DATA) {
        semData++;
        printf("[desc] continuar assistindo: a seguir %s sem data de estreia (conta como exibido)\n",
               c->imdb);
      }
      if (!naoExibidos && cwo_futuro(&x, agora)) {
        escondidos++;
        printf("[desc] continuar assistindo: a seguir %s ainda nao foi ao ar; escondido "
               "(nao exibidos desligado)\n", c->imdb);
        continue;
      }
      juntos[w] = juntos[i];
      cwo[w++] = x;
    }
    nJ = w;
    principal = cwo_ordenar(cwo, nJ, modo, agora, perm);
    for (i = 0; i < nJ; i++) ordenados[i] = juntos[perm[i]];
    // THE CUT AT `max` WITH A RESERVE FOR THE UPCOMING (cwo_corte, cwordem.h).
    // Before it was a slice of [aired..., upcoming...]: with the row full —
    // 22 candidates for 12 places on the owner's C9 — the upcoming were always
    // the ones cut, and "Separate upcoming"/"Streaming style" changed nothing.
    cwo_corte(principal, nJ - principal, max, &mp, &mf);
    for (i = 0; i < mp; i++) juntos[i] = ordenados[i];
    for (i = 0; i < mf; i++) {
      juntos[mp + i] = ordenados[principal + i];
      futIds[nFut++] = juntos[mp + i].item->imdb;
    }
    if (modo != CWO_PADRAO)
      for (i = 0; i < mf; i++)
        printf("[desc] continuar assistindo: futuro %s estreia %lld%s\n",
               futIds[i], cwo_estreia(futIds[i]),
               modo == CWO_SEPARAR ? " (Proximos episodios)" : " (no fim)");
    { int cortadosFut = nJ - principal - mf, cortados = principal - mp;
      nJ = mp + mf;
      // Published BEFORE cat_trocar_continuar (whoever calls publishes the row
      // after this returns): the home never sees the new list with the old set.
      cwo_publicar_futuros(futIds, nFut);
      if (modo != CWO_PADRAO || escondidos || semData)
        printf("[desc] continuar assistindo: ordem %s, %d futuro(s)%s, %d escondido(s), "
               "%d sem data, nao exibidos %s, corte: %d exibido(s) e %d futuro(s) fora\n",
               modo == CWO_SEPARAR ? "separar futuros" : modo == CWO_STREAMING
                                   ? "estilo streaming" : "padrao",
               nFut, modo == CWO_SEPARAR ? " na fileira propria" : " no fim", escondidos,
               semData, naoExibidos ? "ligado" : "desligado", cortados, cortadosFut); } }

  if (nJ > max) nJ = max;
  for (i = 0; i < nJ; i++) {
    saida[i] = *juntos[i].item;
    if (getenv("NUVIO_CW_LOG"))
      printf("[desc] cw[%d] %s T%dE%d %d%% ms=%lld %s\n", i, saida[i].imdb, saida[i].temporada,
             saida[i].episodio, saida[i].progresso, juntos[i].ms,
             juntos[i].item >= daConta && juntos[i].item < daConta + CONT_MAX ? "conta"
             : doSimkl && juntos[i].item >= doSimkl && juntos[i].item < doSimkl + CONT_MAX ? "simkl"
             : "trakt");
  }
  // Progress supplies IDs, never metadata for the interface. Leaving the row's
  // space empty until the addon's /meta answers avoids the visible swap from
  // English to Portuguese in the hero and the thumbnails.
  { unsigned char vindosDoAddon[CONT_MAX] = {0};
    int w = 0;
    for (i = 0; i < nJ; i++) {
      saida[i].titulo[0] = saida[i].sinopse[0] = saida[i].logo[0] = 0;
      saida[i].poster[0] = saida[i].backdrop[0] = 0;
      saida[i].backdropCatalogo[0] = saida[i].backdropTrakt[0] = 0;
      saida[i].backdropTmdb[0] = saida[i].meta[0] = 0;
      saida[i].nomeEpisodio[0] = saida[i].genero[0] = 0;
      saida[i].nota = saida[i].restanteMin = 0;
    }
    localizarContinuar(saida, nJ, vindosDoAddon);
    complementarContinuarDoCatalogo(saida, nJ, vindosDoAddon);
    for (i = 0; i < nJ; i++) if (vindosDoAddon[i]) {
      if (w != i) saida[w] = saida[i];
      if (localizados) localizados[w] = 1;
      w++;
    }
    nJ = w;
  }
  printf("[desc] continuar assistindo: %d do Trakt, %d do Simkl (%d fora de 1-90%%), "
         "%d da conta, %d repetido(s); %d na fileira\n",
         nT, nS, fora, nL, repetidos, nJ);
  fflush(stdout);
  // The Simkl batch was already COPIED into `saida` above; nothing points to it
// any more.
  free(doSimkl);
  return nJ;
}

// --- REBUILDING "CONTINUE WATCHING" OUTSIDE THE CYCLE (issue #38) -------------
//
// The row was only recomposed inside montar(), once per discovery cycle.
// Between two cycles, whoever changed the progress — leaving the player, or
// the sync bringing what the phone watched — updated the ITEM in place and the
// row kept the old set: a title that went into progress didn't show up, a
// finished title didn't leave. It was the report's "doesn't update or takes
// long": the update existed, but only the card's drawing saw it.
//
// The rebuild is the SAME montarContinuar, in its own thread because it does
// network (/sync/playback + one meta per item). Whoever asks twice in a row —
// leaving the player in the middle of a rebuild — gets ONE extra round at the
// end, not a queue: only the final state matters.
static volatile int cwVivo, cwDeNovo;
static _Atomic uint64_t cwPronto;
void desc_refazer_continuar(void);

int desc_continuar_pronto(int perfil, unsigned versaoAddons) {
  uint64_t marca = ((uint64_t)(unsigned)perfil << 32) | versaoAddons;
  return atomic_load_explicit(&cwPronto, memory_order_acquire) == marca;
}

static void *fioContinuar(void *u) {
  CatItem lote[CONT_MAX];
  int n, perfil = perfis_ativo();
  unsigned versao = addons_versao();
  (void)u;
  pthread_mutex_lock(&contTrava);
  n = montarContinuar(lote, CONT_MAX, NULL);
  pthread_mutex_unlock(&contTrava);
  if (perfil == perfis_ativo() && !perfis_precisa_escolher()) {
    cat_trocar_continuar(lote, n);
    if (!cwDeNovo && addons_perfil_da_lista() == perfil &&
        addons_versao() == versao)
      atomic_store_explicit(&cwPronto,
                            ((uint64_t)(unsigned)perfil << 32) | versao,
                            memory_order_release);
  }
  cwVivo = 0;
  if (cwDeNovo) { cwDeNovo = 0; desc_refazer_continuar(); }
  return NULL;
}

void desc_refazer_continuar(void) {
  pthread_t t;
  atomic_store_explicit(&cwPronto, 0, memory_order_release);
  if (cwVivo) { cwDeNovo = 1; return; }
  cwVivo = 1;
  if (pthread_create(&t, NULL, fioContinuar, NULL) != 0) cwVivo = 0;
  else pthread_detach(t);
}

// THE LOCAL HALF OF "REMOVE FROM CONTINUE WATCHING", all on the caller's
// thread and with no network: deletes the progresso.c line, stamps the removal
// (the next rebuild doesn't bring the item back with the older remote) and
// removes the card from the published row by identity, bumping the revision —
// the home sees it in the same frame. The ORDER matters: the stamp comes
// BEFORE removing, so a concurrent cat_trocar_continuar either already sees the
// stamp (and prunes) or publishes before the removal (and is corrected by it).
// The remote DELETEs are the caller's. Returns how many cards left.
int desc_tirar_continuar(const char *imdb, int temporada, int episodio) {
  char chave[192];
  if (!imdb || !imdb[0]) return 0;
  // The key is built the same way progresso.c builds it when saving — with
  // season and episode when present —, otherwise the deleted line would be
  // another one.
  prog_chave(chave, sizeof chave, imdb, temporada, episodio);
  prog_remover(chave);
  prog_marcar_removido(imdb);
  return cat_tirar_continuar(imdb);
}

// THE ORDER OF THE ROW CANDIDATES, with the CURRENT preferences.
//
// It left montar() to serve two questions with the same rule: the assembly
// (registrar=1: renames, registers in fileiras.c and says in the log who won a
// guaranteed slot) and the check at its end, when the structure changed midway
// (registrar=0, no side effect on fileiras.c): "with the new structure, would
// an assembly request any catalog that this one didn't?". Two copies of the
// rule would diverge at the first change, and the check would start answering
// about an order that nobody assembles.
//
// `nFixas` is how many synthetic rows (Continuar/Amigos) already occupy the
// cap. Returns how many indexes of `decls` were written into `ordem`.
static int ordenarCandidatos(Decl *decls, int nDecl, int *ordem, int nFixas,
                             int registrar, int *tetoSaida) {
  int nOrdem = 0, j, k;
  char vistos[DECL_MAX];
  memset(vistos, 0, sizeof vistos);
  for (k = 0; k < nPrefOrdem; k++)
    for (j = 0; j < nDecl; j++)
      if (!vistos[j] && !strcmp(decls[j].chave, prefOrdem[k])) {
        ordem[nOrdem++] = j; vistos[j] = 1; break;
      }
  // INTERLEAVED BY ADDON, and not in the order the manifests were read.
  // It is the SAME defect that the declaration quota solved one level below
  // ("the defect is not the addon's nor its manifest's: it's whoever splits the
  // slots"), and it came back here: the home asks for only the first N of
  // this list, and in the raw order the N were all from the first addon.
  //
  // MEASURED on the owner's LG while investigating #37: 124 catalogs declared,
  // 6 become rows, Xperience declares 72 and comes first — FrostView, with ONE
  // catalog, was at 124th and was never requested. Whoever had just installed
  // an addon had no way to see anything from it.
  //
  // Each addon takes the FIRST row before any takes the second; within the
  // addon, manifest order. Whoever has a saved preference already left in the
  // loop above and doesn't enter this split.
  { int nAd2 = addons_n();
    for (;;) {
      int pegou = 0, i2;
      for (i2 = 0; i2 < nAd2; i2++) {
        const char *b = addons_base(i2);
        if (!b || !b[0]) continue;
        for (j = 0; j < nDecl; j++)
          if (!vistos[j] && decls[j].base && !strcmp(decls[j].base, b)) {
            ordem[nOrdem++] = j; vistos[j] = 1; pegou = 1; break;
          }
      }
      if (!pegou) break;
    } }
  // Leftover: a declaration whose base matches no addon in the current list.
  for (j = 0; j < nDecl; j++) if (!vistos[j]) ordem[nOrdem++] = j;

  // The ACCOUNT's order on top of the local order, and the rule is UNION, not
  // replacement: catordem_unir pulls to the front what the remote knows, in
  // its order, and leaves everything else at the end as it was. Applying the
  // raw remote order would remove the catalogs that came to exist after it was
  // saved — it was the `{"localItems":54,"remoteItems":43}` of every boot on
  // the OLED65C9, with the home rewritten and never converging.
  if (catordem_tem_ordem() && nOrdem > 0) {
    const char *chaves[DECL_MAX];
    int saida[DECL_MAX], antes[DECL_MAX], q;
    for (q = 0; q < nOrdem; q++) chaves[q] = decls[ordem[q]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nOrdem);
    q = catordem_unir(chaves, nOrdem, saida, DECL_MAX);
    for (j = 0; j < q; j++) ordem[j] = antes[saida[j]];
    nOrdem = q;
  }

  // LOCAL ORDER ON TOP OF THE ACCOUNT'S, same union rule and one more reason:
  // catordem.c is READ-ONLY because the TV can't push back (the lock is at the
  // top of catordem.h), so without this precedence the order the person
  // arranges here would be undone by the next sync.
  if (fil_tem_ordem() && nOrdem > 0) {
    const char *chaves[DECL_MAX];
    int saida[DECL_MAX], antes[DECL_MAX], q;
    for (q = 0; q < nOrdem; q++) chaves[q] = decls[ordem[q]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nOrdem);
    q = fil_unir(chaves, nOrdem, saida, DECL_MAX);
    for (j = 0; j < q; j++) ordem[j] = antes[saida[j]];
    nOrdem = q;
  }

  if (registrar) {
    // customTitles beats the manifest's name. Applied to ALL the
    // candidates, and not only those that will be requested: it is this title
    // that the Settings screen shows, and showing the manifest's raw name there
    // while the home shows the renamed one would be the same row with two names.
    for (k = 0; k < nOrdem; k++) {
      Decl *d = &decls[ordem[k]];
      int t;
      for (t = 0; t < nPrefTit; t++)
        if (!strcmp(prefTit[t].chave, d->chave)) {
          snprintf(d->titulo, sizeof d->titulo, "%s", prefTit[t].titulo);
          break;
        }
    }
    // REGISTERS ALL THE CANDIDATES, including the turned-off ones and those that
    // stay below the limit. It is what lets the Settings screen PROMOTE a
    // catalog that doesn't currently get in: if it listed only the requested
    // rows, the limit would become a cage and nothing outside it could be
    // chosen. The registry's cap is fileiras.h's FIL_MAX, not that of the drawn
    // rows.
    // THE ADDON'S NAME AND THE TYPE GO ALONG: it is here, and only here, that
    // they are known — the Settings screen needs them to say where the row
    // comes from. `-1` in items because at this point no catalog has been
    // requested yet; whoever knows the count is home.c.
    for (k = 0; k < nOrdem && k < FIL_MAX; k++)
      fil_registrar(decls[ordem[k]].chave, decls[ordem[k]].titulo,
                    decls[ordem[k]].nomeAddon, decls[ordem[k]].tipo, -1);
    fil_gravar_registro();
  }

  // ROW CAP: the number chosen in Settings (7 by default), limited by the
  // vector's CAT_FIL_MAX. It cuts what will be REQUESTED over the network, and
  // not the drawing: seven rows must cost seven GETs, otherwise the setting
  // saves pixels and not work. `nFil` already counts "Continuar assistindo"
  // and "Amigos assistindo" — they are rows on screen like the others.
  int teto = fil_limite();
  if (teto > CAT_FIL_MAX) teto = CAT_FIL_MAX;
  if (tetoSaida) *tetoSaida = teto;

  // ONE GUARANTEED SLOT PER ADDON, and it comes AFTER the two orders.
  //
  // The per-addon split (up above) only governs what the account doesn't
  // order, and that wasn't enough: MEASURED on the owner's LG with the seven
  // addons, the six rows kept being the account's and FrostView — one catalog,
  // newly installed — stayed invisible. The account's order alone already has
  // more than six catalogs, so the budget runs out before the split is
  // reached. I had said in issue #37 that the split solved it; it didn't, and
  // the fix is published there.
  //
  // Here the rule is stronger and the price is stated: an addon that would end
  // up with ZERO rows takes the slot of the addon that already has more than
  // one, as late as possible within the window. This deliberately touches an
  // order the person arranged in the web app — what is gained is the guarantee
  // that installing an addon shows something from it, which is the question the
  // issue raises. Whoever already appears doesn't lose the slot; who loses is
  // the SECOND row of whoever has two.
  //
  // RESTRICTED ON 24/09, owner's decision (the rule and the whys are in
  // cotacat.h, cota_vaga_garantida): only for a NEW addon, never on top of
  // its own order, never with a turned-off row. On the C9 it put Pluto TV,
  // Minha TV, FrostView and Fenix TV — turned off in the account — and the
  // Meu Futebol he had taken off the home into positions 11 to 13 of a
  // hand-arranged order.
  { int nAd3 = addons_n(), q, c, dadas;
    static int addonDe[DECL_MAX];
    static char deslig[DECL_MAX];
    CotaAddon ad[16];
    int vagaAd[16], vagaCand[16];
    if (nAd3 > 16) nAd3 = 16;
    for (c = 0; c < nDecl; c++) {
      addonDe[c] = -1;
      deslig[c] = (char)desligada(&decls[c]);
      for (q = 0; q < nAd3; q++) {
        const char *b = addons_base(q);
        if (b && b[0] && decls[c].base && !strcmp(decls[c].base, b)) { addonDe[c] = q; break; }
      }
    }
    for (q = 0; q < nAd3; q++) {
      ad[q].ativo = addons_ativo(q);
      // NEW: this profile never saw a row of it (fileiras.c) and none of the
      // ones declared now is turned off — on the TV, in the account or
      // swallowed by a collection. A turned-off one is a decision about the
      // addon.
      ad[q].novo = ad[q].ativo && fil_addon_novo(addons_id_manifesto(q), addons_base(q));
      for (c = 0; c < nDecl && ad[q].novo; c++)
        if (addonDe[c] == q && deslig[c]) ad[q].novo = 0;
    }
    dadas = cota_vaga_garantida(ordem, nOrdem, addonDe, deslig, ad, nAd3,
                                teto - nFixas, fil_tem_ordem(), vagaAd, vagaCand, 16);
    if (registrar)
      for (q = 0; q < dadas && q < 16; q++) {
        int pos = 0;
        while (pos < nOrdem && ordem[pos] != vagaCand[q]) pos++;
        printf("[desc] vaga garantida (addon novo): %s entra em %d (%s)\n",
               addons_nome(vagaAd[q]), pos, decls[vagaCand[q]].titulo);
      }
  }

  // A new manifest response doesn't change the structure the person already
  // accepted. While the owner/profile/language/config signature stays valid,
  // we only request keys present in the snapshot; the user can explicitly add a
  // row in Settings, which invalidates the signature and releases the next
  // assembly. We still register all the declarations in fileiras.c above to
  // allow that choice later.
  if (homeestado_contexto_valido()) {
    int w = 0;
    for (k = 0; k < nOrdem; k++) {
      const Decl *d = &decls[ordem[k]];
      if (homeestado_tem_fileira(d->chave)) ordem[w++] = ordem[k];
    }
    nOrdem = w;
    // The accepted snapshot defines the stable order. The manifest may reorder
    // its declarations between cycles without that representing a user choice.
    for (k = 1; k < nOrdem; k++) {
      int atual = ordem[k];
      int rank = homeestado_ordem_fileira(decls[atual].chave), j = k;
      while (j > 0) {
        int anterior = homeestado_ordem_fileira(decls[ordem[j - 1]].chave);
        if (anterior < 0 || (rank >= 0 && anterior <= rank)) break;
        ordem[j] = ordem[j - 1]; j--;
      }
      ordem[j] = atual;
    }
  }
  return nOrdem;
}

// THE DECLARATIONS OF THE LAST ASSEMBLY, outside montar(). They were `static`
// inside it; they left so estruturaNovaPedeRede can redo the choice at the end
// of the same pass. Only montar() writes, and only on its own thread.
static Decl declsMontagem[DECL_MAX];
static int nDeclsMontagem;
// 1 for each declaration that became a network request in this pass.
static char declPedida[DECL_MAX];

// IS THE SOURCE (owner, profile, language, addons) still the same as when the
// pass started? It is the only thing that makes the fetched data useless.
// homeestado_geracao is called so the log says, right then, what changed.
static int fonteIntacta(const HomeContexto *ini) {
  HomeContexto c;
  (void)homeestado_geracao();
  homeestado_contexto(&c);
  return !(homeestado_mudancas(ini, &c) & HOMEESTADO_MUDOU_FONTE);
}

// WITH THE CURRENT STRUCTURE, WOULD A NEW ASSEMBLY REQUEST SOMETHING THIS ONE
// DIDN'T?
//
// Redoes montar()'s choice — same order (ordenarCandidatos), same filter
// (desligada, which already includes the swallowing collection), same cap —
// and walks the candidates the way the rounds loop walks. A candidate that
// already became a row takes a slot; a requested candidate that didn't answer
// is skipped (the assembly also skipped it and moved on); the first one that
// was NEVER requested is the "yes" answer, with the name in `qual` for the log.
//
// Cases this separates: a new collection swallowing rows (the cap opens a slot
// for catalogs that were left out), a row turned back on or promoted by the
// account's order, a higher limit. Order swapped between rows already fetched,
// a hidden row and a lower limit give "no" — the reassembly without network
// handles it.
static int estruturaNovaPedeRede(const CatFileira *fils, int nFils,
                                 char *qual, size_t tamQual) {
  int ordem[DECL_MAX], nOrdem, teto = 0, nFixas = 0, cheias, k, t;
  if (qual && tamQual) qual[0] = 0;
  if (nDeclsMontagem < 1) return 0;
  for (t = 0; t < nFils; t++)
    if (!strcmp(fils[t].chave, "continue_watching")) nFixas++;
  lerPrefs();
  nOrdem = ordenarCandidatos(declsMontagem, nDeclsMontagem, ordem, nFixas, 0, &teto);
  cheias = nFixas;
  for (k = 0; k < nOrdem && cheias < teto; k++) {
    const Decl *d = &declsMontagem[ordem[k]];
    int repetida = 0;
    if (desligada(d)) continue;
    for (t = 0; t < k && !repetida; t++)
      if (!strcmp(declsMontagem[ordem[t]].chave, d->chave)) repetida = 1;
    if (repetida) continue;
    for (t = 0; t < nFils; t++) if (!strcmp(fils[t].chave, d->chave)) break;
    if (t < nFils) { cheias++; continue; }
    if (declPedida[ordem[k]]) continue;
    if (qual && tamQual) snprintf(qual, tamQual, "%s", d->titulo);
    return 1;
  }
  return 0;
}

static unsigned long long descAgoraMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

// --- TRAKT WATCHLIST AND COLLECTION, IN PARALLEL AND ON SCREEN AS SOON AS THEY ARRIVE ---
//
// They were fetched at the END of montar(), after all the manifests and all the
// catalogs, and only got on screen with the complete publication. MEASURED on
// the owner's C9 (1.4.6-dev): "[trakt] watchlist: 112" and "collection: 98" at
// 360 s, 45 s after choosing the profile — the "Trakt took too long to show up"
// — while both responses depend on no addon at all.
//
// Now a dedicated thread fetches them at the first instant of the pass, and
// montar() puts them on screen at the first point where they are ready: inside
// each publication in pieces (empty/partial screen) or, with a whole home on
// screen, via cat_mesclar_listas — which only marks and appends, without
// swapping rows. At the end they enter the batch as before (same place, same
// order), and the complete publication is what prunes what left the list.
//
// The thread is DETACHED and the request has an owner: a montar() that gives up
// midway (doomed pass) drops the request and whoever finishes last frees it.
#define LISTA_TRAKT_MAX 400
typedef struct {
  CatItem *wl, *col;
  int nWl, nCol;
  int pronto, largado;
} ListasTrakt;
static pthread_mutex_t listasTrava = PTHREAD_MUTEX_INITIALIZER;

static void listasLiberar(ListasTrakt *j) {
  if (!j) return;
  free(j->wl); free(j->col); free(j);
}

static CatItem *listaBuscar(const char *qual, int *n) {
  CatItem *v = malloc(sizeof(CatItem) * LISTA_TRAKT_MAX), *menor;
  *n = 0;
  if (!v) return NULL;
  *n = trakt_lista(qual, v, LISTA_TRAKT_MAX);
  if (*n <= 0) { free(v); *n = 0; return NULL; }
  menor = realloc(v, sizeof(CatItem) * (size_t)*n);
  return menor ? menor : v;
}

static void *fioListas(void *u) {
  ListasTrakt *j = u;
  int nw = 0, nc = 0;
  CatItem *wl = listaBuscar("watchlist", &nw);
  CatItem *col = listaBuscar("collection", &nc);
  pthread_mutex_lock(&listasTrava);
  if (j->largado) {
    pthread_mutex_unlock(&listasTrava);
    free(wl); free(col); free(j);
    return NULL;
  }
  j->wl = wl; j->nWl = nw; j->col = col; j->nCol = nc;
  j->pronto = 1;
  pthread_mutex_unlock(&listasTrava);
  return NULL;
}

// NULL if not even the thread could be created: montar() fetches at the end,
// on its own thread.
static ListasTrakt *listasLargar(void) {
  ListasTrakt *j = calloc(1, sizeof *j);
  pthread_t t;
  if (!j) return NULL;
  if (pthread_create(&t, NULL, fioListas, j) != 0) { free(j); return NULL; }
  pthread_detach(t);
  return j;
}

static int listasProntas(ListasTrakt *j) {
  int r;
  if (!j) return 0;
  pthread_mutex_lock(&listasTrava);
  r = j->pronto;
  pthread_mutex_unlock(&listasTrava);
  return r;
}

// Whoever gives up a pass drops the request: if the thread has already
// finished, it frees here; otherwise it frees when it finishes.
static void listasAbandonar(ListasTrakt *j) {
  int pronto;
  if (!j) return;
  pthread_mutex_lock(&listasTrava);
  pronto = j->pronto;
  if (!pronto) j->largado = 1;
  pthread_mutex_unlock(&listasTrava);
  if (pronto) listasLiberar(j);
}

// PUBLICATION IN PIECES, with the Trakt lists (if they have arrived) at the
// tail. `n` is the size of the real batch; the lists go after it as a draft —
// the next row writes over them, and the following publication copies them
// again. With the batch out of space and out of memory to grow, it publishes
// without the lists: they come back on the next one.
static void publicarParcial(CatItem **lote, int *cap, int n,
                            const CatFileira *fils, int nf, ListasTrakt *j,
                            int *listasNaTela) {
  int extra = 0;
  if (listasProntas(j)) extra = j->nWl + j->nCol;
  if (extra && n + extra > *cap) {
    CatItem *maior = realloc(*lote, sizeof(CatItem) * (size_t)(n + extra));
    if (maior) { *lote = maior; *cap = n + extra; } else extra = 0;
  }
  if (extra) {
    if (j->nWl) memcpy(*lote + n, j->wl, sizeof(CatItem) * (size_t)j->nWl);
    if (j->nCol) memcpy(*lote + n + j->nWl, j->col, sizeof(CatItem) * (size_t)j->nCol);
    if (listasNaTela && !*listasNaTela) {
      *listasNaTela = 1;
      printf("[desc] listas do Trakt na tela junto das fileiras: %d + %d\n", j->nWl, j->nCol);
      marco("listas do trakt na tela");
    }
  }
  cat_definir_tudo(*lote, n + extra, fils, nf);
  parcialNaTela = 1;
}

// Trakt delivers the progress early, but usually brings name and synopsis in
// English. When the same IMDb arrives through the account's catalog, its
// metadata becomes the spotlight's; episode and progress stay Trakt's.
static void mesclarMetaDoCatalogo(CatItem *continuar, int nContinuar,
                                 const unsigned char *localizados,
                                 const CatItem *catalogo, int nCatalogo) {
  int i, j;
  for (i = 0; i < nContinuar; i++) {
    CatItem *alvo = &continuar[i];
    if (localizados && localizados[i]) continue;
    size_t tam = strcspn(alvo->imdb, ":");
    if (tam < 3 || strncmp(alvo->imdb, "tt", 2)) continue;
    for (j = 0; j < nCatalogo; j++) {
      const CatItem *fonte = &catalogo[j];
      if (strcmp(alvo->tipo, fonte->tipo) ||
          strlen(fonte->imdb) != tam ||
          strncmp(alvo->imdb, fonte->imdb, tam)) continue;
      if (fonte->titulo[0]) {
        if (strcmp(alvo->titulo, fonte->titulo)) {
          // An old logo may still say the name in English.
          snprintf(alvo->logo, sizeof alvo->logo, "%s", fonte->logo);
        }
        snprintf(alvo->titulo, sizeof alvo->titulo, "%s", fonte->titulo);
      }
      if (fonte->sinopse[0])
        snprintf(alvo->sinopse, sizeof alvo->sinopse, "%s", fonte->sinopse);
      break;
    }
  }
}

static void *montar(void *u) {
  // The batch also grows: it was sized by CAT_MAX and so inherited the same
  // arbitrary cap.
  int cap = 128;
  CatItem *lote = malloc(sizeof(CatItem) * (size_t)cap);
  int n = 0, i;
  int nContinuar = 0;
  unsigned char cwLocalizados[CONT_MAX] = {0};
  unsigned minhaGeracao = montagemGeracao;
  // THE CONTEXT IN WHICH THIS PASS FETCHES, in pieces (see homeestado.h). The
  // identity holds from the start: Trakt is read just below. The addons are
  // recaptured at the instant the list is read, and the structure at the
  // instant the order is decided — and it is against THOSE instants that the
  // end compares.
  HomeContexto ctxIni;
  char donoIni[64];
  (void)homeestado_geracao();
  homeestado_contexto(&ctxIni);
  snprintf(donoIni, sizeof donoIni, "%s", sessao_usuario() ? sessao_usuario() : "");
  // PUBLISH IN PIECES ONLY WITH AN EMPTY SCREEN.
  //
  // Row-by-row publication exists for the FIRST home to appear early. On a
  // following pass (a sync that brought addons, a requested reassembly, a
  // 5-minute cycle) it is the opposite of that: the home that was whole on
  // screen shrinks to two rows and grows again — MEASURED in this LG's log,
  // "[home] 13 fileiras na tela" followed by "6", "8", "9", "11", "13", "14"...
  // It was the owner's "it keeps reloading". With something on screen, the
  // pass assembles silently and publishes ONCE at the end — and only if it
  // changed (see the signature). A PARTIAL screen (what a doomed pass managed
  // to publish in pieces) counts as empty: see parcialNaTela.
  // The package catalog has items, but no account row. Waiting for all the
  // addons because of it leaves the first Home stuck on the example.
  // A real cache or an already-assembled Home keeps the rows while updating.
  int progressivo = (cat_n_fileiras() == 0) || parcialNaTela;
  // The Trakt lists already went to the screen in this pass (in pieces or merged).
  int listasNaTela = 0;
  // Size of the batch at the last publication in pieces of THIS pass; -1 = none.
  int nPublicado = -1;
  // Where the pass was when it was doomed, for the log line.
  const char *ondeParou = "";
  ListasTrakt *listas = NULL;
  // Version of the addon list that maniLargar saw. See the re-launch in the read.
  unsigned versaoLargada;
  (void)u;
  if (!lote) { buscando = 0; return NULL; }

  // "Continue watching" comes FIRST and from Trakt. The home uses the first
  // positions of the catalog in that row, so the order here is what defines
  // what appears there — and history has to beat recommendations.
  marco("montar: inicio");
  // THE MANIFESTS START ARRIVING NOW, not six seconds from now. See maniLargar's
  // header: they don't depend on Trakt, and they were the 7 s block right after
  // it.
  versaoLargada = addons_versao();
  desc_alvos_busca_zerar();
  maniLargar();
  // And Trakt's watchlist/collection too: see ListasTrakt.
  listas = listasLargar();
  // PASS DOOMED FROM HERE, and not at the end. desc_repetir (credential,
  // language, addons after the list is read) swaps montagemGeracao, and a pass
  // with the old generation was already destined for discard at the end — only
  // it got there after paying for all the manifests and catalogs. MEASURED on
  // the owner's C9: 45 s of a pass that nobody was going to see. The points
  // below are the safe ones: outside a lock, with no catalog thread waiting for
  // whoever leaves.
#define CONDENADA(onde) (minhaGeracao != montagemGeracao ? (ondeParou = (onde), 1) : 0)
  // THE TRAKT LISTS AS SOON AS THEY ARRIVE, at any safe point. With the whole
  // home on screen (silent pass) it only marks and appends; in pieces, they go
  // at the tail of the next publication (or this one, if there was already
  // one).
#define LISTAS_SE_PRONTAS() do { \
    if (!listasNaTela && listasProntas(listas) && listas->nWl + listas->nCol > 0 && \
        minhaGeracao == montagemGeracao && fonteIntacta(&ctxIni)) { \
      if (!progressivo) { \
        listasNaTela = 1; \
        if (listas->nWl) cat_mesclar_listas(listas->wl, listas->nWl); \
        if (listas->nCol) cat_mesclar_listas(listas->col, listas->nCol); \
        marco("listas do trakt na tela"); \
      } else if (n == nPublicado || n == 0) { \
        /* Only with the batch equal to what is on screen: the draft tail must \
           not cover an item that hasn't been published yet. */ \
        if (nPublicado < 0) nFileirasMontadas = 0; \
        nPublicado = n; \
        publicarParcial(&lote, &cap, n, filsMontadas, nFileirasMontadas, \
                        listas, &listasNaTela); \
      } \
    } } while (0)
  // THE TWO SOURCES, MERGED. See montarContinuar's header: with Trakt linked
  // this row ignored the Nuvio account's progress, which is what arrives from
  // the owner's phone.
  pthread_mutex_lock(&contTrava);
  nContinuar = montarContinuar(lote, CONT_MAX, cwLocalizados);
  n += nContinuar;
  marco("trakt continuar assistindo");
  if (CONDENADA("depois do continuar assistindo")) {
    pthread_mutex_unlock(&contTrava);
    goto condenada;
  }
  pthread_mutex_unlock(&contTrava);
  // Trakt's history is the FIRST row of the home and arrives ~1.6 s before the
  // manifests. Publishing here puts content on screen at that instant instead
  // of holding everything until the end.
  // Assembles directly in filsMontadas: the local vector `fil` only exists
  // further below, and creating one here just to copy would be wasted work.
  if (n > 0 && progressivo) {
    int nf = 0;
    if (nContinuar > 0) {
      CatFileira *f0 = &filsMontadas[nf++];
      memset(f0, 0, sizeof *f0);
      snprintf(f0->chave,  sizeof f0->chave,  "continue_watching");
      snprintf(f0->titulo, sizeof f0->titulo, "Continuar assistindo");
      snprintf(f0->tipo,   sizeof f0->tipo,   "movie");
      f0->ini = 0; f0->n = nContinuar;
    }
    nFileirasMontadas = nf;
    nPublicado = n;
    publicarParcial(&lote, &cap, n, filsMontadas, nf, listas, &listasNaTela);
    marco("continuar assistindo na tela");
  }
  LISTAS_SE_PRONTAS();
#define GARANTE(quantos) do { \
    if (n + (quantos) > cap) { \
      int novoCap = cap; \
      CatItem *maior; \
      while (novoCap < n + (quantos)) novoCap *= 2; \
      maior = realloc(lote, sizeof(CatItem) * (size_t)novoCap); \
      if (maior) { lote = maior; cap = novoCap; } \
    } } while (0)

  // The rows come from the CATALOGS declared in the addons' manifests, and not
  // from a fixed list. The order, what is left out and the names follow the
  // web's algorithm (sortAndFilterRowsInternal), with the preferences read from
  // art/fileiras.txt.
  {
    // static: 256 entries exceed 200 KB, and that doesn't fit comfortably in a
    // thread's stack. montar() runs once and in a single thread, so there is
    // no reentrancy for this to break.
    Decl *decls = declsMontagem;
    int nDecl = 0, k;
    CatFileira fil[CAT_FIL_MAX];
    int nFil = 0;
    // Row 0 is "Continuar assistindo", which was already assembled above. It is
    // SYNTHETIC: it isn't in the web's order and can't be turned off by key —
    // in the app it always exists when there is progress.
    if (nContinuar > 0) {
      CatFileira *f0 = &fil[nFil++];
      memset(f0, 0, sizeof *f0);
      snprintf(f0->chave,  sizeof f0->chave,  "continue_watching");
      snprintf(f0->titulo, sizeof f0->titulo, "Continuar assistindo");
      snprintf(f0->tipo,   sizeof f0->tipo,   "movie");
      f0->ini = 0; f0->n = nContinuar;
    }

    lerPrefs();
    pthread_mutex_lock(&discCatsTrava);
    nDiscCats = 0;
    pthread_mutex_unlock(&discCatsTrava);
    // The targets were already zeroed before launching the downloads. Each ready
    // manifest registers them early; lerManifesto only confirms the missing
    // ones.
    foraCotaSoltar();
    nSoBuscaVolta = 0;
    // No `nDecl < DECL_MAX` in the loop: with the vector full, the next addon's
    // manifest wasn't even downloaded, and AIOStreams and Akashi TV became
    // invisible to the whole app just because Xperience, read before, declares
    // 605 catalogs. lerManifesto already stops WRITING on its own when it fills.
    // THE ADDON LIST IS READ HERE. Marking the instant is what lets us say, at
    // the end, whether a reassembly request that arrived midway has already
    // been served by this pass. See geracaoPedida.
    pthread_mutex_lock(&listaTrava);
    geracaoLida = geracaoPedida;
    listaLidaNaVolta = 1;
    { HomeContexto c; homeestado_contexto(&c); ctxIni.addons = c.addons; }
    pthread_mutex_unlock(&listaTrava);
    // THE LIST CHANGED SINCE THE LAUNCH (the sync delivered the profile's addons
    // with the pass already in flight, the profile-choice case): the parallel
    // downloads were of the OLD list's URLs, and each addon of the new one fell
    // into lerManifesto's serial rede_baixar — one at a time, up to 20 s each.
    // MEASURED on the owner's C9: 30 s between "continuar assistindo" and
    // "manifestos lidos" with 12 addons. Launches again with the current list;
    // the URL+version cache is the same, and the threads of the old launch exit
    // on their own (maniGeracao).
    if (addons_versao() != versaoLargada) {
      printf("[desc] lista de addons mudou desde a largada: manifestos da lista "
             "nova em paralelo\n");
      fflush(stdout);
      versaoLargada = addons_versao();
      desc_alvos_busca_zerar();
      maniLargar();
    }
    // EVERY ADDON HAS ITS MANIFEST READ, and the `addons_tem_catalogo(i)` guard
    // that was here was REMOVED on purpose.
    //
    // It was circular: the capability it queries comes out of THIS same
    // manifest. As long as nobody opened the addons screen in Settings the
    // capability stayed at the optimistic assumption (1) forever, so the guard
    // never cut anything and the loop read them all — the right behavior, by
    // accident. When it started learning capabilities at startup
    // (addons_manifesto_lido) the accident ended: from the SECOND pass on, an
    // addon with catalogo=0 would stop having its manifest read.
    //
    // AND THAT WOULD BREAK SEARCH, which is the point. The search targets are
    // registered inside lerManifesto (see desc_alvo_busca there), and
    // desc_alvos_busca_zerar() clears the list at the start of every pass: an
    // addon that declares a searchable catalog without declaring the "catalog"
    // resource — and real addons are sloppy about that — would lose its targets
    // on the second pass and search would get smaller with nothing saying why.
    //
    // A CATALOG THAT DOESN'T APPEAR ON THE HOME STAYS ACTIVE FOR SEARCHING. That
    // is the rule, and it doesn't depend on cap, order or on/off: what filters
    // rows is the rounds loop further below, and it touches `decls`, never the
    // targets. An addon with no catalog at all returns zero Decl and registers
    // no target, so the cost of reading its manifest is one request per pass
    // and nothing more.
    // PER-ADDON QUOTA, and not first-come-takes-all.
    //
    // The DECL_MAX cap was split by order: whoever was read first spent as many
    // slots as it wanted. Xperience declares 605 catalogs and is second on the
    // list, so it alone took all 256 and EVERY addon after it was left with
    // ZERO declarations — manifest read (search works), but no catalog that
    // could become a row. Measured on this TV: the home's 6 catalog rows were
    // all Xperience's; AIOStreams, Akashi TV and Bingecat had none. It was the
    // Bingecat report that exposed this, but the defect is not the addon's nor
    // its manifest's: it's whoever splits the slots.
    //
    // Raising the cap doesn't solve it — 605 from a single addon blows any
    // reasonable number, and the vector is static. Splitting solves it.
    //
    // The math: each addon is entitled to DECL_MAX/n. Whoever declares less than
    // the quota leaves the surplus to the FOLLOWING ones (`folga`), so nothing
    // is lost when there is a small addon — OpenSubtitles declares no catalog
    // at all and passes its entire quota on. A single pass, without rereading
    // manifests: rereading would cost a network request per addon.
    versaoManifestos = addons_versao();
    { int catalogoDeclarado = 0;
      int nAd = addons_n();
      int cota = nAd > 0 ? DECL_MAX / nAd : DECL_MAX;
      int folga = 0;
      if (cota < 1) cota = 1;
      for (i = 0; i < nAd; i++) {
        int teto = cota + folga;
        int lidos, real = 0, promovidos = 0;
        LISTAS_SE_PRONTAS();
        if (CONDENADA("lendo os manifestos")) goto condenada;
        if (teto > DECL_MAX - nDecl) teto = DECL_MAX - nDecl;
        lidos = lerManifesto(i, addons_base(i), decls + nDecl, teto,
                             addons_ativo(i), &real, &promovidos);
        if (addons_ativo(i) && real > 0) catalogoDeclarado = 1;
        nDecl += lidos;
        folga = lidos < cota + folga ? cota + folga - lidos : 0;
        // ISSUE #42(a): the usual line ("N catalogo(s) declarado(s)") didn't say
        // whether N was the addon's TOTAL or only what the quota let through —
        // whoever read the log saw "8 catalogo(s)" and had no way to know the
        // addon declared 40. `real` (the total the manifest really has, counted
        // in lerManifesto even after `saida` fills up) makes the cut visible and
        // says the number that is missing.
        if (!addons_ativo(i))
          printf("[desc]   %s: desligado na conta, nenhum catalogo vira fileira\n",
                 addons_nome(i));
        else if (real > lidos)
          printf("[desc]   %s: %d catalogo(s) declarado(s) (cota %d, "
                 "manifesto tem %d — %d de fora por cota; %d escolhido(s) "
                 "alem da ordem do manifesto)\n",
                 addons_nome(i), lidos, cota, real, real - lidos, promovidos);
        else
          printf("[desc]   %s: %d catalogo(s) declarado(s) (cota %d)\n",
                 addons_nome(i), lidos, cota);
      }
      buscaCinemetaConciliar(catalogoDeclarado);
    }
    // OUT WITH THOSE THAT ONLY ANSWER WITH A SEARCH TERM, before ordering and
    // quota.
    //
    // See exigeBusca(): they answer empty to the only request the home knows
    // how to make. Removing here, and not in the rounds loop, is what keeps
    // them from spending a cap slot — including the addon's "guaranteed slot",
    // which was how a whole addon ended up represented on the home by a row
    // that never had content. The SEARCH targets were already registered inside
    // lerManifesto and don't pass through here: the catalog is still
    // searchable, it just stops pretending to be a row.
    { int r2, w2 = 0, cortados = 0;
      for (r2 = 0; r2 < nDecl; r2++) {
        if (decls[r2].exigeParam) {
          if (cortados < 6)
            printf("[desc]   fora da home (so responde com busca): %s\n", decls[r2].titulo);
          cortados++;
          continue;
        }
        if (w2 != r2) decls[w2] = decls[r2];
        w2++;
      }
      cortados += nSoBuscaVolta;
      if (cortados)
        printf("[desc] %d catalogo(s) so respondem com busca e nao viram fileira\n", cortados);
      nDecl = w2; }
    printf("[desc] %d catalogos declarados pelos addons\n", nDecl);
    // GHOSTS. An addon removed from the account left its catalogs in the rows
    // list — and on the home — until the next login (@rawldon). Here ALL the
    // manifests of this pass have already been read, so the list of live addons
    // is complete and the pruning is safe: only a catalog whose addon is no
    // longer in the account AND that nobody registered in this session falls.
    //
    // AND ONLY WITH A LIST KNOWN TO BE COMPLETE AND THIS PROFILE'S. Three
    // conditions, all measured as failures on the owner's C9 (24/09, "16
    // fileira(s) de addon que ja nao existe sairam da lista" at startup, with 4
    // package addons against the 12 in profile 1's account):
    //   - the list came from the active profile's account (fil_podar_catalogos
    //     compares addons_perfil_da_lista with the profile of the choice);
    //   - and it is the SAME list with which this pass read the manifests:
    //     swapped midway, its ids are still empty and nothing would match;
    //   - every addon has the manifest's id: one that didn't answer in this
    //     pass would have its rows taken for ghosts.
    { const char *ids[16], *bases[16];
      int na = addons_n(), q, semId = 0;
      if (na > 16) na = 16;
      for (q = 0; q < na; q++) {
        ids[q] = addons_id_manifesto(q); bases[q] = addons_base(q);
        if (!ids[q] || !ids[q][0]) semId++;
      }
      if (addons_versao() != versaoManifestos)
        printf("[fileiras] poda adiada: a lista de addons mudou durante a volta\n");
      else if (semId)
        printf("[fileiras] poda adiada: %d addon(s) sem manifesto lido nesta volta\n", semId);
      else if (fil_podar_catalogos(ids, bases, na, addons_perfil_da_lista()))
        fil_gravar_registro(); }

    // SEARCH TARGETS. They are independent of the order/filter of the home's
    // ROWS: a catalog can be deactivated on the home and still be good for
    // searching (Akashi only has search, it has no row worth having).
    printf("[desc] %d alvos de busca\n", desc_busca_n_alvos());
    marco("manifestos lidos");
    LISTAS_SE_PRONTAS();
    if (CONDENADA("depois dos manifestos")) goto condenada;

    // ensureOrderKeysWithPrefs: the saved order first, and the NEW keys
    // appended at the end. A catalog the addon started declaring today goes in
    // last, not in the middle — it's what keeps the home from reorganizing by
    // itself.
    {
      int ordem[DECL_MAX];
      int nOrdem, teto;
      nDeclsMontagem = nDecl;
      memset(declPedida, 0, sizeof declPedida);
      { HomeContexto c; homeestado_contexto(&c);
        ctxIni.ajustes = c.ajustes; ctxIni.fileiras = c.fileiras;
        ctxIni.ordemConta = c.ordemConta; ctxIni.colecoes = c.colecoes; }
      nOrdem = ordenarCandidatos(decls, nDecl, ordem, nFil, 1, &teto);
      // THOSE THE QUOTA DIDN'T READ CAN ALSO BE CHOSEN (#126). They go into the
      // Home Rows list AFTER the candidates and without evicting anyone;
      // choosing one there (turn on/move to the home) is what makes the next
      // pass's quota read it — see prioCatalogo. It costs no network: none of
      // them is requested until chosen.
      if (nForaCota > 0) {
        int q;
        for (q = 0; q < nForaCota; q++)
          fil_registrar_se_couber(foraCota[q].chave, foraCota[q].titulo,
                                  foraCota[q].addon, foraCota[q].tipo);
        fil_gravar_registro();
        printf("[desc] %d catalogo(s) fora da cota listados em Fileiras da Home "
               "para escolha\n", nForaCota);
      }
      foraCotaSoltar();

      int marcouPrimeira = 0;
      // Startup instrumentation. Before, you could see the TOTAL of rows and
      // nothing else: a catalog that didn't answer, an empty catalog and a
      // catalog declared twice all came out as "one row fewer", with no line
      // saying which of the three it was.
      int pedidos = 0, responderam = 0, vazios = 0, duplicados = 0;
      int cursor = 0, rodadas = 0;
      // Reset PER CYCLE. A counter that only grows would say, on the third pass, a
      // number that is the sum of three assemblies — and the [col] line exists to
      // describe the assembly that just happened.
      engolidasNaDeclaracao = 0;
      // IN ROUNDS, and not in a single batch. With a batch of exactly `teto`
      // requests, each catalog that answers EMPTY costs one row fewer on screen:
      // the owner would choose 7 and see 5, with nothing saying why. The next
      // round requests exactly what was missing. The common case — everyone
      // answering — is still ONE round, at the same cost as before.
      while (nFil < teto && cursor < nOrdem) {
        int alvo = teto - nFil;
        RodadaCat *rod;
        TarefaCat *tarefas;
        int nTarefas = 0;
        if (CONDENADA("antes de pedir os catalogos")) goto condenada;
        rod = calloc(1, sizeof *rod);
        tarefas = rod ? calloc((size_t)alvo, sizeof(TarefaCat)) : NULL;
        if (!tarefas) { free(rod); break; }
        rod->t = tarefas;
        rodadas++;
        // STEP 1 — choose THIS round's rows. The filters (desligada,
        // repetida) are local and cheap; doing this first leaves the threads
        // with only the expensive part, which is the network.
        for (; cursor < nOrdem && nTarefas < alvo; cursor++) {
          Decl *d = &decls[ordem[cursor]];
          int t, repetida = 0;
          if (desligada(d)) {
            if (dentroDeColecaoVisivel(d)) engolidasNaDeclaracao++;
            continue;
          }
          // THE SAME KEY TWICE = THE SAME ROW TWICE. It happens when
          // the same addon enters the list twice (`addons.txt` plus the account)
          // or when a manifest declares the catalog repeated: the key is
          // <addonId>_<type>_<catalogId> and stays identical, and the home showed
          // the row duplicated with the SAME titles. Two DIFFERENT addons
          // declaring the same id don't fall here on purpose — they are distinct
          // catalogs, with possibly distinct content.
          for (t = 0; t < nFil; t++)
            if (!strcmp(fil[t].chave, d->chave)) { repetida = 1; break; }
          for (t = 0; !repetida && t < nTarefas; t++)
            if (!strcmp(tarefas[t].d->chave, d->chave)) { repetida = 1; break; }
          if (repetida) { duplicados++; continue; }
          tarefas[nTarefas].d = d;
          // COPIES for the thread: a thread dropped for being slow outlives this pass,
          // and `decls` (static) and the addon list may already be another's.
          snprintf(tarefas[nTarefas].base, sizeof tarefas[nTarefas].base, "%s", d->base ? d->base : "");
          snprintf(tarefas[nTarefas].tipo, sizeof tarefas[nTarefas].tipo, "%s", d->tipo);
          snprintf(tarefas[nTarefas].id, sizeof tarefas[nTarefas].id, "%s", d->id);
          nTarefas++;
          declPedida[ordem[cursor]] = 1;
        }
        if (!nTarefas) { free(tarefas); free(rod); break; }
        pedidos += nTarefas;
        rod->nT = nTarefas;
        rod->refs = 1;                       // quem monta
        rod->inicioMs = rod->ultimoProntoMs = descAgoraMs();

        // STEP 2 — CAT_FIOS working the queue, DETACHED: whoever assembles doesn't
        // wait for any thread at the end of the round (see RodadaCat).
        { int criados = 0, q;
          for (q = 0; q < CAT_FIOS && q < nTarefas; q++) {
            pthread_t tf;
            pthread_mutex_lock(&catTrava); rod->refs++; pthread_mutex_unlock(&catTrava);
            if (pthread_create(&tf, NULL, fioCatalogo, rod) == 0) { pthread_detach(tf); criados++; }
            else { pthread_mutex_lock(&catTrava); rod->refs--; pthread_mutex_unlock(&catTrava); }
          }
          // With NO thread at all (pthread_create failed in all), reads serially on
          // its own thread: worse performance, same result. Better than an empty
          // home.
          if (!criados) {
            pthread_mutex_lock(&catTrava); rod->refs++; pthread_mutex_unlock(&catTrava);
            fioCatalogo(rod);
          }

          // STEP 3 — assemble IN ORDER, publishing each row as soon as its bucket is
          // ready. Waiting for bucket k wastes no time: the threads keep filling
          // k+1, k+2 while this one is consumed.
          for (k = 0; k < nTarefas && nFil < teto; k++) {
            const Decl *d = tarefas[k].d;
            int got, respondeu, largado = 0;
            int estadoLinha = 0;
            const CatItem *origem = tarefas[k].itens;
            // Assembler's draft for the previous row of a DROPPED
            // catalog: its bucket still belongs to the thread, which may write
            // into it. static: 12 CatItem exceed 190 KB, and montar() runs in a
            // single thread.
            static CatItem daLinhaAnterior[MAX_POR_FILEIRA];
            for (;;) {
              int pr;
              unsigned long long agora = descAgoraMs();
              pthread_mutex_lock(&catTrava);
              pr = tarefas[k].pronto;
              // THE SLOW CATALOG DOESN'T HOLD THE ROUND. Queue empty (nothing else
              // to start), no catalog finished in CAT_ESPERA_SILENCIO_MS
              // and this one has been in flight for CAT_ESPERA_MIN_MS: publishes
              // without it. MEASURED on the owner's C9: "[rede] falha 28" (the 8 s
              // of lerCatalogo) was the last line before the round's summary — the
              // others had already arrived. The response, if it comes, the thread
              // throws away.
              if (!pr && tarefas[k].inicioMs && rod->prox >= rod->nT &&
                  agora - rod->ultimoProntoMs >= CAT_ESPERA_SILENCIO_MS &&
                  agora - tarefas[k].inicioMs >= CAT_ESPERA_MIN_MS) {
                tarefas[k].largada = 1;
                largado = 1;
              }
              pthread_mutex_unlock(&catTrava);
              if (pr || largado) break;
              if (CONDENADA("esperando os catalogos")) { rodadaSoltar(rod); goto condenada; }
              LISTAS_SE_PRONTAS();
              SDL_Delay(10);
            }
            if (largado) {
              got = 0; respondeu = 0;
              printf("[desc] catalogo lento: %s (%s); segue sem ele depois de %llu ms\n",
                     d->titulo, d->nomeAddon,
                     (unsigned long long)(descAgoraMs() - tarefas[k].inicioMs));
            } else {
              got = tarefas[k].n;
              respondeu = tarefas[k].respondeu;
            }
            if (respondeu) responderam++;
            if (respondeu && !got) {
              // Answered WITHOUT `metas`: the catalog exists and is empty today. It isn't
              // an error and can't become a dangling title on the home — the next
              // round requests another in its place.
              vazios++;
              printf("[desc] catalogo vazio: %s\n", d->titulo);
              // Valid empty: keeps the row's key in the structure. The next row
              // doesn't change identity because of a feed that correctly answered
              // with no items.
              estadoLinha = 1;
            }
            if (!respondeu && !got) {
              // ISSUE #42(a): before this the log only had the summary at the end of the
              // round ("N pedidos, M responderam") — whoever wanted to know WHICH
              // row vanished had to guess by subtraction. Naming the catalog here,
              // like the "catalogo vazio" above, is what's missing to answer "why
              // didn't this row show up" per requested row, and not just by total.
              if (!largado)
                printf("[desc] catalogo sem resposta a tempo: %s (%s)\n",
                       d->titulo, d->nomeAddon);
              // A timeout preserves this key's last good batch. On the first
              // startup, with no snapshot, it is safely omitted.
              got = linhaAnterior(d->chave, daLinhaAnterior, MAX_POR_FILEIRA, NULL);
              origem = daLinhaAnterior;
              if (!got) continue;
            }
            GARANTE(MAX_POR_FILEIRA + 2);
            if (got > cap - n) got = cap - n;
            if (got > 0) {
              mesclarMetaDoCatalogo(lote, nContinuar, cwLocalizados, origem, got);
              memcpy(lote + n, origem, sizeof(CatItem) * (size_t)got);
            }
          {
            CatFileira *f = &fil[nFil++];
            memset(f, 0, sizeof *f);
            snprintf(f->chave,  sizeof f->chave,  "%s", d->chave);
            snprintf(f->titulo, sizeof f->titulo, "%s", d->titulo);
            snprintf(f->tipo,   sizeof f->tipo,   "%s", d->tipo);
            snprintf(f->base,   sizeof f->base,   "%s", d->base ? d->base : "");
            snprintf(f->catId,  sizeof f->catId,  "%s", d->id);
            f->ini = n; f->n = got; f->estado = estadoLinha;
          }
          n += got;
          printf("[desc] fileira %d: %s (%d)\n", nFil - 1, d->titulo, got);
          // PUBLISHES AT EACH ROW, instead of only at the end.
          //
          // Measured on the Mac: the network catalog only appeared at 12,991 ms, and
          // until then the home showed only the package's static catalog. On the TV
          // it's worse. The reference shows content at 1.7 s — not because its
          // network is faster, but because it shows what it already has.
          //
          // cat_definir_tudo swaps the whole block at once (catalogo.c), so
          // publishing N times is safe for whoever is drawing; the cost is one
          // copy of the vector per row, which happens on the discovery thread and
          // not on the drawing one.
          // Only publishes in pieces with an EMPTY (or partial) screen. On top of
          // the cache — or of the previous pass's home — it would be a visible
          // regression: 16 rows become 1. See `progressivo` at the start of
          // montar().
          // filsMontadas only changes TOGETHER with the publication: without it
          // the screen's block is another one. A structure that changed midway does
          // NOT interrupt: these rows are from the right account/profile/addons,
          // and the end of the pass rearranges them.
          if (progressivo && minhaGeracao == montagemGeracao && fonteIntacta(&ctxIni)) {
            nFileirasMontadas = nFil;
            memcpy(filsMontadas, fil, sizeof(CatFileira) * (size_t)nFil);
            nPublicado = n;
            publicarParcial(&lote, &cap, n, filsMontadas, nFileirasMontadas,
                            listas, &listasNaTela);
          }
          // Own flag: `nFil == 1` never happens here because the "Continuar
          // assistindo" row already took position 0 before the loop.
          if (!marcouPrimeira) { marcouPrimeira = 1;
                                 marco("primeira fileira da rede na tela"); }
          }
          rodadaSoltar(rod);
        }
      }   /* fim da rodada */
      // WHAT THE LIMIT LEFT OUT. `cursor` stopped where the cap filled, so
      // the rest of `ordem` was never even considered. It counts only what is NOT
      // turned off: a row the person turned off by hand is no surprise and
      // shouldn't become an invitation to raise the limit.
      // IT IS NOT THE RAW COUNT OF WHAT WAS LEFT, and the difference matters.
      //
      // The first version of this counted everything the cursor didn't reach and
      // the home said "240 more catalogs available" — true (Xperience declares
      // 605) and useless: it reads as an alarm and promises what raising the
      // limit doesn't deliver, because the rows vector's cap is CAT_FIL_MAX. The
      // number that serves is HOW MANY MORE ROWS the person would see by taking
      // the limit to the maximum, which is what they can do about it.
      { int k, sobraram = 0, cabem = CAT_FIL_MAX - teto;
        for (k = cursor; k < nOrdem; k++)
          if (!desligada(&decls[ordem[k]])) sobraram++;
        if (cabem < 0) cabem = 0;
        catalogosFora = sobraram < cabem ? sobraram : cabem;
        // THE RAW COUNT ALSO SERVES, and for another question. `catalogosFora`
        // is clamped by `cabem` and becomes 0 when the limit is already at the
        // maximum — right for the home's invitation, useless for knowing whether
        // there was a catalog the cap kept from being REQUESTED. Whoever needs
        // that is desc_remontar_fileiras.
        catalogosNaoPedidos = sobraram; }
      nFilsLote = nFil;
      memcpy(filsLote, fil, sizeof(CatFileira) * (size_t)nFil);
      // A LINE THAT ANSWERS "what failed at startup". The four counts are the
      // four possible answers of a catalog, and without separating them the only
      // number available was the total of rows — which stays the same whether
      // the addon is down or the catalog is empty.
      printf("[desc] catalogos: %d pedido(s) em %d rodada(s), %d responderam, "
             "%d sem resposta, %d vazio(s), %d repetido(s); %d de %d fileira(s) "
             "no limite\n",
             pedidos, rodadas, responderam, pedidos - responderam, vazios,
             duplicados, nFil, teto);
      if (nFil < teto)
        printf("[desc] o limite de %d fileiras nao foi preenchido: acabaram os "
               "catalogos disponiveis (%d declarados, %d na ordem)\n",
               teto, nDecl, nOrdem);
      fflush(stdout);
      if (CONDENADA("depois dos catalogos")) goto condenada;
    }
  }

  // Watchlist and collection go AFTER the recommendations, and not before.
  // The home uses the FIRST positions of the catalog in its rows; with Trakt's
  // lists in front (and they exceed 60 items each) the rows became the whole
  // watchlist and the recommendations never appeared. The library scans the
  // whole catalog looking for the marks, so for it it doesn't matter where they
  // are.
  //
  // Fetched at the START of the pass by fioListas (see ListasTrakt); here we
  // only wait for what hasn't arrived yet and copy to the same place as always.
  // Without the thread (pthread_create failed), fetches right here, as it
  // always was.
  if (listas) {
    while (!listasProntas(listas)) SDL_Delay(10);
    if (listas->nWl) {
      GARANTE(listas->nWl);
      if (listas->nWl <= cap - n) {
        memcpy(lote + n, listas->wl, sizeof(CatItem) * (size_t)listas->nWl);
        n += listas->nWl;
      }
    }
    if (listas->nCol) {
      GARANTE(listas->nCol);
      if (listas->nCol <= cap - n) {
        memcpy(lote + n, listas->col, sizeof(CatItem) * (size_t)listas->nCol);
        n += listas->nCol;
      }
    }
    listasLiberar(listas);
    listas = NULL;
  } else {
    GARANTE(400);
    n += trakt_lista("watchlist",  lote + n, cap - n);
    GARANTE(400);
    n += trakt_lista("collection", lote + n, cap - n);
  }
  // SIMKL'S PLAN TO WATCH (issue #110), ONLY WHEN THE "+" SAVES THERE. It is the
  // same naLista mark as Trakt's watchlist, so the Saved panel and the
  // Library's Saved tab show Plan to Watch without knowing where it came from.
  // Whoever only linked Simkl for the Lists tab doesn't see Plan to Watch
  // mixed into Saved without asking — and doesn't pay for the two GETs.
  //
  // A TITLE ALREADY IN THE BATCH (in Trakt's watchlist, or in a row) ONLY GETS
  // THE MARK, it doesn't enter again: two CatItem with the same imdb would put
  // the title twice in the Library.
  if (ajustes_salvos_no_simkl() && simkl_ativo()) {
    // DIRECTLY IN THE BATCH, and not in a separate vector: 300 CatItem are 4.7 MB,
    // and Samsung runs with a 128 MiB cap. The batch already grows by GARANTE;
    // the repeated ones leave in the compaction just below.
    int k, w, np, novos;
    GARANTE(300);
    np = simkl_plantowatch(lote + n, cap - n < 300 ? cap - n : 300);
    for (k = n, w = n; k < n + np; k++) {
      int jj, ja = 0;
      for (jj = 0; jj < n; jj++)
        if (!strcmp(lote[jj].imdb, lote[k].imdb)) { lote[jj].naLista = 1; ja = 1; break; }
      if (ja) continue;
      if (w != k) lote[w] = lote[k];
      w++;
    }
    novos = w - n;
    n = w;
    if (np) printf("[desc] plantowatch do Simkl: %d, %d novo(s) no catalogo\n", np, novos);
  }
  preservarFileirasAusentes(&lote, &n, &cap, filsLote, &nFilsLote);
  // Re-attaching rows without a response happens after the network calls;
  // applying the saved order to the whole set keeps a partial response from
  // shifting those rows to the end of the Home.
  ordenarPorSnapshot(filsLote, nFilsLote);
#undef GARANTE

  if (n || nFilsLote > 0 ||
      ((catordem_tem_configuracao() || col_tem_conta()) && cat_n_fileiras() > 0)) {
    // ONLY PUBLISHES IF IT CHANGED. The same home assembled again (5-min cycle,
    // sync with nothing new) has the same signature as the one on screen;
    // republishing would swap the vector, bump the revision and the home would
    // rebuild itself — focus, scroll and art back to zero — to show exactly what
    // it already showed.
    unsigned long antes = cat_assinatura();
    unsigned long depois = cat_assinatura_de(lote, n, filsLote, nFilsLote);
    // WHAT CHANGED SINCE THIS PASS STARTED, by part. Only the SOURCE (owner,
    // profile, language, addons) discards; see the structure block further below.
    unsigned estadoFim = homeestado_geracao();
    HomeContexto ctxFim;
    int mudou;
    homeestado_contexto(&ctxFim);
    mudou = homeestado_mudancas(&ctxIni, &ctxFim);
    if (minhaGeracao != montagemGeracao || (mudou & HOMEESTADO_MUDOU_FONTE)) {
      // DISCARDED WITHOUT PUBLISHING, and therefore RESTARTS. The generation
      // changes by itself at startup (profile chosen, catordem/collections/addons
      // of the account arriving — everything enters homeestado's signature), and
      // in the LG's log BOTH of the session's assemblies died here: without
      // restarting, nobody assembled any more and the home stayed with the
      // package. The desc_repetir request that swapped montagemGeracao also
      // passed through here and was lost (repetirAoFim was never read). The new
      // pass reads the current context; it only discards again if the context
      // changes AGAIN, so there is no loop.
      //
      // SINCE 1.4.5 ONLY THE SOURCE DISCARDS, and the line says which of the two
      // causes it was: a reassembly request (desc_repetir: credential, addons,
      // language) or the source seen by homeestado. Collections, order and limit
      // arriving midway no longer pass through here.
      { char txt[96];
        if (minhaGeracao != montagemGeracao)
          printf("[desc] montagem descartada: remontagem pedida no meio "
                 "(credencial/addons/idioma); recomecando\n");
        else
          printf("[desc] montagem descartada: %s mudou no meio; recomecando\n",
                 homeestado_mudancas_texto(mudou & HOMEESTADO_MUDOU_FONTE,
                                           txt, sizeof txt)); }
      fflush(stdout);
      free(lote); repetirAoFim = 0; buscando = 0;
      desc_iniciar();
      return NULL;
    }
    // The screen now has the COMPLETE pass (published now, or equal to it).
    parcialNaTela = 0;
    // From here on filsMontadas describes the screen's block in both branches:
    // published now, or equal (same signature) to what was already there.
    nFileirasMontadas = nFilsLote;
    memcpy(filsMontadas, filsLote, sizeof(CatFileira) * (size_t)nFilsLote);
    if (depois != antes || cat_do_cache()) {
      cat_definir_tudo(lote, n, filsMontadas, nFileirasMontadas);
      marco("catalogo da rede publicado");
      printf("[desc] catalogo montado com %d titulos\n", n);
    } else {
      marco("catalogo da rede igual ao da tela: nao republicado");
      printf("[desc] catalogo montado com %d titulos, igual ao que esta na tela; mantido\n", n);
    }
    cat_cache_substituido();
    if (!(mudou & HOMEESTADO_MUDOU_ESTRUTURA))
      homeestado_salvar_se_geracao(filsMontadas, nFileirasMontadas, estadoFim);

    // THE LAST WORD ON COLLECTIONS IS HERE. Issue #18, third attempt, and this
    // time the problem was not the RULE but WHEN it runs.
    //
    // dentroDeColecaoVisivelBase — which decides that a catalog belongs to a
    // collection and doesn't deserve its own row — only exists inside
    // desc_remontar_fileiras(), and the only caller of that function was the
    // sync, at the instant the account's collections arrive. MEASURED on this
    // LG: the collections arrive at around 2 s and the addons' manifests only
    // at 13 s. An account collection source comes with addonId and WITHOUT a
    // URL, and the URL only comes out of the manifest — so, at 2 s, no source
    // matches anything and the swallowing runs at the one moment it can't
    // work. After that nobody called it again, and the collection's catalogs
    // stayed loose on the home forever. That is why the v1.0.21 fix (resolve
    // the base before comparing) was right and never fired, and why the
    // reporter saw the same defect with Xperience AND with Ultra Max: it isn't
    // the addon's, it's the order of arrival.
    //
    // Here the manifests HAVE been read (the "manifestos lidos" milestone always
    // comes before this), so the bases resolve. The call is in memory — no HTTP
    // and no new thread, see the function's own note — and happens once per
    // discovery cycle, not in a loop.
    //
    // BEFORE cat_gravar_cache on purpose: this way the cache stores the rows
    // ALREADY grouped and the next opening is born right, instead of repeating
    // the separation until the network answers again.
    if (!(mudou & HOMEESTADO_MUDOU_ESTRUTURA)) {
      if (col_n() > 0) desc_remontar_fileiras();
    } else {
      // THE STRUCTURE CHANGED MIDWAY, AND WHAT ARRIVED STILL HOLDS.
      //
      // Up to 1.4.4 this was "assembly discarded" and a whole pass of network.
      // MEASURED in @rawldon's log (Tizen 6, 241 collections): the account's
      // collections arrived at 29.6 s, the assembly had already fetched 16 of 16
      // rows at 48.8 s and threw everything away; the account's home only
      // appeared at 85 s, and the cache of that second pass was also refused.
      //
      // The items don't depend on the structure — only the choice and the
      // arrangement of the rows do. So: publish (above), rearrange without
      // network, and only ask for network if the new structure wants a catalog
      // that this pass didn't fetch. Even in that case what arrived stays on
      // screen and in the cache.
      char txt[96], qual[96];
      printf("[desc] estrutura mudou durante a montagem (%s): o que chegou "
             "vale; remontando sem rede\n",
             homeestado_mudancas_texto(mudou & HOMEESTADO_MUDOU_ESTRUTURA,
                                       txt, sizeof txt));
      fflush(stdout);
      desc_remontar_fileiras();
      if (estruturaNovaPedeRede(filsLote, nFilsLote, qual, sizeof qual)) {
        printf("[desc] a estrutura nova pede catalogo que esta volta nao "
               "buscou (%s): ciclo de rede depois deste\n", qual);
        fflush(stdout);
        desc_repetir();
      }
      // With a network cycle requested (here or by the reassembly itself, when a
      // collection swallowed rows and a catalog was left out of the cap) the
      // snapshot is NOT saved: it would filter the next assembly down to the
      // current keys, and the missing one would never be requested.
      if (!repetirAoFim) {
        // Snapshot under the FINAL structure, and with the generation read NOW: the
        // one from before the reassembly is no longer the current one.
        HomeContexto ctxSalvo;
        unsigned estadoSalvo = homeestado_geracao();
        homeestado_contexto(&ctxSalvo);
        if (!(homeestado_mudancas(&ctxIni, &ctxSalvo) & HOMEESTADO_MUDOU_FONTE))
          homeestado_salvar_se_geracao(filsMontadas, nFileirasMontadas, estadoSalvo);
      }
    }
    // Saves only the COMPLETE result, not the partial publications: a cache
    // with three rows would make the next opening be born half-done and only
    // complete when the network answered — exactly what the cache exists to
    // avoid.
    //
    // THE CACHE ONLY ASKS ABOUT THE SOURCE. It stores the screen's block as it
    // is — already rearranged above — and cat_ler_cache only checks owner,
    // profile and language; structure isn't its business. Requiring homeestado's
    // whole generation, as up to 1.4.4, refused the cache for any structure
    // change between start and end — in @rawldon's log, 0.9 s after the home
    // published and registered the collection rows (probable candidate, not
    // measured) — and the next startup was born without a cache.
    // Owner and profile are those from the START of this pass, and cat_gravar_cache_se_
    // identidade checks them against the current ones before and after writing.
    { HomeContexto ctxCache;
      homeestado_contexto(&ctxCache);
      if (!(homeestado_mudancas(&ctxIni, &ctxCache) & HOMEESTADO_MUDOU_FONTE))
        cat_gravar_cache_se_identidade(dirArteDesc, donoIni, ctxIni.perfil);
      else
        printf("[desc] cache descartado: conta/perfil/addons mudou durante a montagem\n");
    }
  } else {
    printf("[desc] nada veio da rede; segue o catalogo do pacote\n");
  }
  fflush(stdout);
  free(lote);
  listasAbandonar(listas);   // only left over if the batch came back empty before using them
  buscando = 0;
  // Continue watching was assembled before this round's catalogs. If one of
  // them brought an anthology arc, there is now local art/metadata to locate
  // the main series' progress that was previously left pending.
  for (int arco = 0; arco < cat_n(); arco++) {
    const CatItem *it = cat_item(arco);
    if (it && it->imdbFonte[0] && it->temporadaFonte > 0) {
      desc_refazer_continuar();
      break;
    }
  }
  // A request that arrived WITH the cycle in flight runs now, with the
  // credentials that came in midway. Zeroing the mark before firing keeps a
  // pthread_create failure from leaving the request stuck forever.
  if (repetirAoFim) {
    repetirAoFim = 0;
    // REQUEST ALREADY SERVED: no other arrived after this pass read the addon
    // list, so repeating would give the same result. See geracaoPedida.
    if (geracaoLida == geracaoPedida)
      printf("[desc] remontagem dispensada: a lista nova entrou nesta volta\n");
    else
      desc_iniciar();
  }
  return NULL;

condenada:
  // DOOMED PASS: see CONDENADA at the start. Nothing from this pass was
  // published since it was doomed (the publications in pieces check the
  // generation), and the new pass reads the current credential, language and
  // addon list. The request that doomed it is served by it, so the "repeat at
  // the end" mark drops.
  printf("[desc] montagem interrompida (%s): remontagem pedida "
         "(credencial/addons/idioma); recomecando ja\n", ondeParou);
  fflush(stdout);
  listasAbandonar(listas);
  free(lote);
  repetirAoFim = 0;
  buscando = 0;
  desc_iniciar();
  return NULL;
#undef CONDENADA
#undef LISTAS_SE_PRONTAS
}

void desc_iniciar(void) {
  if (buscando) { printf("[desc] ja montando; pedido ignorado\n"); fflush(stdout); return; }
  pthread_mutex_lock(&listaTrava);
  buscando = 1;
  listaLidaNaVolta = 0;
  pthread_mutex_unlock(&listaTrava);
  montagemGeracao++;
  if (pthread_create(&fio, NULL, montar, NULL) != 0) {
    // DON'T FAIL SILENTLY. On webOS a pthread_create never failed and the error
    // path was only a flag; on the WASM target the thread is a browser Worker,
    // which IS a limited resource and CAN run out. When it does, the home stays
    // with the package catalog forever and there isn't a line in the log saying
    // why.
    buscando = 0;
    printf("[desc] pthread_create FALHOU: o catalogo nao vai remontar\n");
    fflush(stdout);
  }
  else pthread_detach(fio);
}

// Reassemble after a credential change (linking Trakt, receiving the TMDB key
// through the account). Calling desc_iniciar() directly does NOT solve it: if
// a cycle is in flight it returns silently, and the request is lost precisely
// in the common case — the person links Trakt while the startup sync is still
// running, and Trakt's rows only appear on the next startup. It was the report
// "ativa o trakt e nao atualiza" ("turn on trakt and it doesn't update").
int desc_catalogos_fora(void) { return catalogosFora; }

// REASSEMBLES THE ROWS WITHOUT TOUCHING THE NETWORK.
//
// A change of ORDER (from the account or from here), of COLLECTION or of the
// LIMIT doesn't change a single item: it changes which rows exist and in what
// sequence. Until now all of that went through desc_repetir(), which redoes the
// WHOLE cycle — Trakt, manifests and all the catalogs again. The cost wasn't
// only time: since the second cycle publishes a different set of rows from the
// first, the home loaded one catalog, swapped it for another and only then
// settled in the final order. It is what the owner described, and the fix for
// issue #18 was going to make it MORE visible, because from it the two cycles
// differ even more (in the first the collections haven't arrived yet, so
// their catalogs become loose rows; in the second, not).
//
// Here the list of rows from the last assembly is reordered and filtered in
// memory, and republished by cat_republicar_fileiras. No HTTP, no new thread.
//
// THE SYNTHESIZED ROWS STAY WHERE THEY ARE. "Continuar assistindo" and "Amigos
// assistindo" have no `base` — they aren't an addon catalog and don't take part
// in the order, otherwise the union would throw them to the end as unknown keys.
void desc_remontar_fileiras(void) {
  static CatFileira saidaFil[CAT_FIL_MAX];
  const char *chaves[CAT_FIL_MAX];
  int idxCat[CAT_FIL_MAX], ordem[CAT_FIL_MAX], antes[CAT_FIL_MAX];
  int i, k, q, nCat = 0, nOut = 0, teto, engolidas = 0;
  if (nFileirasMontadas < 1) return;

  // 1. the fixed ones first, in the order they already were in.
  for (i = 0; i < nFileirasMontadas && nOut < CAT_FIL_MAX; i++)
    if (!filsMontadas[i].base[0]) saidaFil[nOut++] = filsMontadas[i];

  // 2. the catalog ones, filtered by the same rules as desligada().
  for (i = 0; i < nFileirasMontadas; i++) {
    const CatFileira *f = &filsMontadas[i];
    if (!f->base[0]) continue;
    if ((catordem_tem_configuracao() || col_tem_conta()) &&
        !catordem_selecionada(f->chave) && !fil_ligada_local(f->chave)) continue;
    if (fil_oculta(f->chave) ||
        (catordem_oculta(f->chave, f->chave) && !fil_ligada_local(f->chave))) continue;
    if (dentroDeColecaoVisivelBase(f->base, f->tipo, f->catId)) { engolidas++; continue; }
    if (nCat < CAT_FIL_MAX) { chaves[nCat] = f->chave; idxCat[nCat] = i; nCat++; }
  }
  // ALWAYS, and not only when it swallowed: the line exists for the case where
  // it should have swallowed and didn't, which is #18. With "colecoes=0" the
  // reporter has no collection; with "colecoes>0 sem-base>0" the collections
  // arrived but the addon's manifest hasn't yet, and so none matches; with
  // "sem-base=0 engolidas=0" the matching failed for another reason and the
  // problem is the comparison, not the order of arrival.
  printf("[col] fileiras de catalogo=%d engolidas=%d (%d na declaracao) | "
         "colecoes=%d fontes-sem-base=%d\n", nCat, engolidas,
         engolidasNaDeclaracao, col_n(), col_fontes_sem_base());
  // WITH engolidas=0 AND colecoes>0, what is missing is seeing BOTH sides of the
  // comparison. The base goes REDACTED by rede_url_publica: Xperience's carries
  // a JWT inside the path, and this log is read and pasted into bug reports.
  // THE BLIND DUMP DIDN'T ANSWER THE QUESTION and was replaced.
  //
  // It printed the first 8 rows and the first 6 sources. With 137 folders the 6
  // all come out of the FIRST folder, and the #18 reporter sent exactly that:
  // six "Streaming/Netflix" sources next to Cinemeta and Xperience rows that
  // have no relation to them. Two sides that don't touch don't say which field
  // failed.
  //
  // Now the question is per row: how far it got (see col_diagnostico). The
  // level separates the causes that look alike today — addon outside the
  // collection, swapped `type`, different `catId`, and the case where the
  // matching worked and what hid the row was the hidden group.
  if (!engolidas && !engolidasNaDeclaracao && col_n() > 0) {
    int i2;
    for (i2 = 0; i2 < nCat && i2 < 12; i2++) {
      const CatFileira *f2 = &filsMontadas[idxCat[i2]];
      char grupo[64];
      int nivel = col_diagnostico(f2->base, f2->tipo, f2->catId,
                                  grupo, sizeof grupo);
      static const char *porque[4] = {
        "nenhuma colecao usa este addon",
        "colecao tem o addon, mas com outro tipo",
        "colecao tem addon e tipo, mas outro id de catalogo",
        "CASOU — nao engoliu porque o grupo esta oculto"
      };
      printf("[col]   %s (%s): nivel=%d %s%s%s\n",
             f2->catId, f2->tipo, nivel, porque[nivel],
             grupo[0] ? " | grupo=" : "", grupo[0] ? grupo : "");
      // LEVEL 3 NEEDS TO SAY WHO HID IT. There are two independent lists with the
      // same effect on screen: the choice made on this TV (fileiras.txt) and the
      // one that came from the account. Without separating them the reporter
      // doesn't know where to undo it, and I already spent a round assuming it
      // was the local one when the file didn't even exist on the device.
      if (nivel == 3) {
        char ch[96];
        col_chave_grupo(grupo, ch, sizeof ch);
        printf("[col]     %s oculto por: %s%s\n", ch,
               fil_oculta(ch) ? "esta TV " : "",
               catordem_oculta(ch, ch) ? "a conta" : "");
      }
    }
  }
  fflush(stdout);

  for (k = 0; k < nCat; k++) ordem[k] = k;
  if (catordem_tem_ordem() && nCat > 0) {
    memcpy(antes, ordem, sizeof(int) * (size_t)nCat);
    q = catordem_unir(chaves, nCat, ordem, CAT_FIL_MAX);
    for (k = 0; k < q; k++) ordem[k] = antes[ordem[k]];
    nCat = q;
  }
  if (fil_tem_ordem() && nCat > 0) {
    const char *c2[CAT_FIL_MAX];
    for (k = 0; k < nCat; k++) c2[k] = filsMontadas[idxCat[ordem[k]]].chave;
    memcpy(antes, ordem, sizeof(int) * (size_t)nCat);
    q = fil_unir(c2, nCat, ordem, CAT_FIL_MAX);
    for (k = 0; k < q; k++) ordem[k] = antes[ordem[k]];
    nCat = q;
  }

  teto = fil_limite();
  if (teto < 1 || teto > CAT_FIL_MAX) teto = CAT_FIL_MAX;
  for (k = 0; k < nCat && nOut < teto && nOut < CAT_FIL_MAX; k++)
    saidaFil[nOut++] = filsMontadas[idxCat[ordem[k]]];

  printf("[desc] fileiras remontadas sem rede: %d de %d%s\n",
         nOut, nFileirasMontadas,
         engolidas ? " (algumas engolidas por colecao)" : "");
  fflush(stdout);
  nFileirasMontadas = nOut;
  memcpy(filsMontadas, saidaFil, sizeof(CatFileira) * (size_t)nOut);
  cat_republicar_fileiras(saidaFil, nOut);

  // THE SLOT THE COLLECTION FREED MUST BE FILLED, and only the network has
  // what to fill it with.
  //
  // The second half of #18 is this: "they still take up the 16-row limit and
  // push other collections". In the assembly the filter runs BEFORE becoming a
  // task, so a catalog inside a collection spends no slot at all — checked in
  // tests/colfileiras.sh. But when the collections arrive AFTER the assembly has
  // finished (slow sync, or a collection created in the web app with the TV on),
  // the cap has already been spent: here the swallowed rows leave and the home
  // ends up with FEWER rows than the limit, with the catalogs the cap had cut
  // lost for good — they were never downloaded, there's nothing to reorder.
  //
  // That is why the republication comes first (the screen improves right away,
  // without waiting for the network) and the cycle is only requested when both
  // conditions hold: some row left because of a collection AND there was a
  // catalog the cap kept from being requested. There is no loop: the new cycle
  // already assembles with the collections loaded, so the next pass through
  // here swallows nothing more. Zeroing the count makes that explicit instead
  // of depending on the value the next assembly will write.
  if (engolidas && catalogosNaoPedidos > 0) {
    printf("[desc] %d fileira(s) sairam por estarem dentro de colecao e %d "
           "catalogo(s) ficaram fora do teto: pedindo ciclo para preencher\n",
           engolidas, catalogosNaoPedidos);
    fflush(stdout);
    catalogosNaoPedidos = 0;
    desc_repetir();
  }
}

void desc_repetir(void) {
  montagemGeracao++;
  geracaoPedida++;
  if (!buscando) { desc_iniciar(); return; }
  repetirAoFim = 1;
  printf("[desc] remontagem pedida; a volta em curso para no proximo ponto seguro e recomeca\n");
  fflush(stdout);
}

// See descoberta.h and listaLidaNaVolta. Only the LIST changed: the pass that
// hasn't read it yet will read the new one, and the Trakt it already fetched
// still holds.
void desc_repetir_addons(void) {
  int atendido;
  pthread_mutex_lock(&listaTrava);
  atendido = buscando && !listaLidaNaVolta;
  if (atendido) { geracaoPedida++; repetirAoFim = 1; }
  pthread_mutex_unlock(&listaTrava);
  if (!atendido) { desc_repetir(); return; }
  printf("[desc] addons novos: a volta em curso ainda nao leu a lista; atendido por ela\n");
  fflush(stdout);
}

// Logout: drops the manifest cache (and that of the account that left) and
// zeroes the discovery state so the next session starts clean. The manifest
// cache is the only persistent allocation between cycles that belongs to this
// module.
void desc_esquecer(void) {
  maniCacheLimpar();
  pthread_mutex_lock(&discCatsTrava);
  nDiscCats = 0;
  capDiscCats = 0;
  free(discCats);
  discCats = NULL;
  pthread_mutex_unlock(&discCatsTrava);
  atomic_store_explicit(&cwPronto, 0, memory_order_release);
}

// --- episodios sob demanda ---------------------------------------------------

// LRU CACHE OF THE SERIES' /meta.
//
// ONE Cinemeta response brings ALL the seasons: `videos` comes whole and the
// per-season filter happens down below, for free. Even so, every season swap
// re-downloaded the whole body — on a long series that is hundreds of
// kilobytes of JSON per pill pressed, and that is what the owner felt as
// "takes a while to update when switching season".
//
// Keeping only the last series made going back to the previous title repeat
// the entire transfer. Four responses cover normal back-and-forth navigation
// without letting memory use grow without bound.
#define META_CACHE_N 4
static struct { char id[40]; char *corpo; unsigned uso; } metaCache[META_CACHE_N];   // "series/tt..."
static unsigned metaRelogio;
static pthread_mutex_t metaTrava = PTHREAD_MUTEX_INITIALIZER;

static char *metaCacheObter(const char *id) {
  char *r = NULL;
  pthread_mutex_lock(&metaTrava);
  for (int i = 0; i < META_CACHE_N; i++)
    if (metaCache[i].corpo && !strcmp(metaCache[i].id, id)) {
      metaCache[i].uso = ++metaRelogio;
      r = strdup(metaCache[i].corpo); /* o fio trabalha em copia estavel */
      break;
    }
  pthread_mutex_unlock(&metaTrava);
  return r;
}

static void metaCacheGuardar(const char *id, const char *corpo) {
  int vaga = 0;
  char *copia = strdup(corpo);
  if (!copia) return;
  pthread_mutex_lock(&metaTrava);
  for (int i = 0; i < META_CACHE_N; i++) {
    if (metaCache[i].corpo && !strcmp(metaCache[i].id, id)) { vaga = i; break; }
    if (!metaCache[i].corpo || metaCache[i].uso < metaCache[vaga].uso) vaga = i;
  }
  free(metaCache[vaga].corpo);
  metaCache[vaga].corpo = copia;
  metaCache[vaga].uso = ++metaRelogio;
  snprintf(metaCache[vaga].id, sizeof metaCache[vaga].id, "%s", id);
  pthread_mutex_unlock(&metaTrava);
}

// Publishes the critical part before any optional enrichment. This way the
// episodes row appears after the first response, without waiting for the two
// TMDB trips used for the cast's photo and character.
// The localized response of /tv/<id>/season/<n> brings the name, synopsis and
// rating of each episode. Cinemeta supplies the list quickly, but its texts
// are in English. Complementing the list by the season/episode pair avoids
// altering another episode when the order of the two sources diverges. The
// `texto` and `notas` options allow using the rule separately; the "Episódios"
// setting asks for both. Pure function for tests/cateps.c; returns how many
// episodes changed.
int desc_tmdb_enriquecer_temporada(const char *json, CatEp *eps, int n,
                                   int temporada, int texto, int notas) {
  const char *p;
  int feitos = 0, i;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "episodes");
  while (p) {
    const char *f = js_fim(p);
    int num = (int)js_num(p, f, "episode_number", -1);
    if (num >= 0) {
      for (i = 0; i < n; i++)
        if (eps[i].temporada == temporada && eps[i].episodio == num) {
          int mudou = 0;
          if (texto) {
            char nome[sizeof eps[i].nome] = "";
            char sinopse[sizeof eps[i].sinopse] = "";
            js_texto_raiz_em(p, f, "name", nome, sizeof nome);
            js_texto_raiz_em(p, f, "overview", sinopse, sizeof sinopse);
            if (nome[0] && strcmp(eps[i].nome, nome)) {
              snprintf(eps[i].nome, sizeof eps[i].nome, "%s", nome);
              mudou = 1;
            }
            if (sinopse[0] && strcmp(eps[i].sinopse, sinopse)) {
              snprintf(eps[i].sinopse, sizeof eps[i].sinopse, "%s", sinopse);
              mudou = 1;
            }
          }
          if (notas) {
            double v = js_num(p, f, "vote_average", 0.0);
            if (v > 0.0) {
              int nota = (int)(v * 10.0 + 0.5);
              if (eps[i].nota != nota) { eps[i].nota = nota; mudou = 1; }
            }
          }
          feitos += mudou;
          break;
        }
    }
    p = js_prox(f);
  }
  return feitos;
}

// The /meta of the account's metadata addon may bring videos[] in the
// profile's language. The base list is still Cinemeta's (season coverage); the
// addon only swaps the texts of the pairs it knows. Do not replace with empty.
int desc_addon_enriquecer_episodios(const char *json, CatEp *eps, int n) {
  const char *p;
  int feitos = 0;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "videos");
  while (p) {
    const char *f = js_fim(p);
    int temporada = (int)js_num(p, f, "season", -1);
    int episodio = (int)js_num(p, f, "episode", -1);
    if (temporada > 0 && episodio > 0)
      for (int i = 0; i < n; i++)
        if (eps[i].temporada == temporada && eps[i].episodio == episodio) {
          char nome[sizeof eps[i].nome] = "";
          char sinopse[sizeof eps[i].sinopse] = "";
          int mudou = 0;
          js_texto_raiz_em(p, f, "name", nome, sizeof nome);
          if (!js_texto_raiz_em(p, f, "overview", sinopse, sizeof sinopse))
            js_texto_raiz_em(p, f, "description", sinopse, sizeof sinopse);
          if (nome[0] && strcmp(eps[i].nome, nome)) {
            snprintf(eps[i].nome, sizeof eps[i].nome, "%s", nome);
            mudou = 1;
          }
          if (sinopse[0] && strcmp(eps[i].sinopse, sinopse)) {
            snprintf(eps[i].sinopse, sizeof eps[i].sinopse, "%s", sinopse);
            mudou = 1;
          }
          feitos += mudou;
          break;
        }
    p = js_prox(f);
  }
  return feitos;
}

static int desc_addon_buscar_episodios(const char *serie, CatEp *eps, int n) {
  int addon = addonMetaPreferido(), feitos = 0;
  char url[900], id[64] = "";
  char *corpo;
  const char *meta, *obj, *fim;
  if (addon < 0 || !serie || !serie[0] || !eps || n < 1) return 0;
  if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
               addons_base(addon), serie) >= (int)sizeof url) return 0;
  corpo = rede_baixar(url, 5);
  if (!corpo) return 0;
  meta = strstr(corpo, "\"meta\"");
  obj = meta ? strchr(meta, '{') : NULL;
  fim = obj ? js_fim(obj) : NULL;
  if (obj && fim) {
    js_texto_raiz_em(obj, fim, "id", id, sizeof id);
    if (!id[0] || !strcmp(id, serie))
      feitos = desc_addon_enriquecer_episodios(obj, eps, n);
  }
  free(corpo);
  return feitos;
}

static void desc_nome_episodio_atual(CatItem *item, const CatEp *eps, int n,
                                    const char *nomeAntes) {
  if (!item || !eps || item->temporada < 1 || item->episodio < 1) return;
  for (int i = 0; i < n; i++)
    if (eps[i].temporada == item->temporada &&
        eps[i].episodio == item->episodio && eps[i].nome[0] &&
        strcmp(eps[i].nome, nomeAntes ? nomeAntes : "")) {
      snprintf(item->nomeEpisodio, sizeof item->nomeEpisodio, "%s", eps[i].nome);
      break;
    }
}

// Fetches the open season before the others, without repeating requests. The
// complete list stays in memory in the caller so that each publication
// preserves the translations already received from the previous seasons.
static int desc_tmdb_buscar_temporadas(CatEp *eps, int n, long tmdbId,
                                      const char *chave, int temporadaAberta,
                                      int apenasAberta) {
  int feitos = 0, i, j;
  for (i = 0; i < n; i++) {
    int s = eps[i].temporada, jaFoi = 0;
    if ((s == temporadaAberta) != apenasAberta) continue;
    for (j = 0; j < i; j++)
      if (eps[j].temporada == s) { jaFoi = 1; break; }
    if (jaFoi) continue;
    { char url[400];
      char *corpo;
      snprintf(url, sizeof url, "%s/tv/%ld/season/%d?api_key=%s&language=%s",
               TMDB, tmdbId, s, chave, desc_tmdb_idioma());
      corpo = rede_baixar(url, 15);
      if (corpo) {
        feitos += desc_tmdb_enriquecer_temporada(corpo, eps, n, s, 1, 1);
        free(corpo);
      } }
  }
  return feitos;
}

// In which type(s) to ask Cinemeta's /meta, in order. Movie and series are
// certain: a single request. Any other ("anime" from AIOMetadata's catalogs,
// empty from a source that didn't say) is uncertain: series first — anime is
// almost always a series, and only the series answer has a way to PROVE the
// type (seasons); the movie one is accepted without proof, and that is how an
// anime became "My Way Home".
int desc_meta_tipos(const char *tipo, const char *saida[2]) {
  if (tipo && !strcmp(tipo, "series")) { saida[0] = "series"; return 1; }
  if (tipo && !strcmp(tipo, "movie"))  { saida[0] = "movie";  return 1; }
  saida[0] = "series";
  saida[1] = "movie";
  return 2;
}

// /meta cache key: type + id, never just the id.
void desc_meta_chave(char *dst, size_t n, const char *tipo, const char *id) {
  snprintf(dst, n, "%s/%s", tipo ? tipo : "", id ? id : "");
}

// Does the /meta response have at least one video with season > 0?
int desc_meta_tem_temporadas(const char *corpo) {
  const char *v = corpo ? js_array(corpo, NULL, "videos") : NULL;
  while (v) {
    const char *f = js_fim(v);
    if ((int)js_num(v, f, "season", -1) > 0) return 1;
    v = js_prox(f);
  }
  return 0;
}

static int publicarEpisodios(const char *corpo, int alvoItem, const char *titulo) {
// Paired with CAT_EP_MAX (catalogo.c): a title that fits in the store must not
// be truncated at parse, and one that doesn't fit truncates here instead of
// zeroing the others.
#define VIDEOS_MAX 1200
  CatEp *eps = malloc(sizeof(CatEp) * VIDEOS_MAX);
  int n = 0;
  if (!eps) return 0;
  const char *p = js_array(corpo, NULL, "videos");
  while (p && n < VIDEOS_MAX) {
    const char *f = js_fim(p);
    int t = (int)js_num(p, f, "season", -1);
    if (t > 0) {
      CatEp *e = &eps[n];
      char d[24] = "";
      memset(e, 0, sizeof *e);
      e->temporada = t;
      e->episodio = (int)js_num(p, f, "episode", 0);
      js_texto(p, f, "name", e->nome, sizeof e->nome);
      js_texto(p, f, "overview", e->sinopse, sizeof e->sinopse);
      js_texto(p, f, "thumbnail", e->thumb, sizeof e->thumb);
      js_texto(p, f, "released", d, sizeof d);
      desc_data_extenso(d, e->data, sizeof e->data);
      n++;
    }
    p = js_prox(f);
  }
  for (int i = 1; i < n; i++) {
    CatEp k = eps[i];
    int j;
    for (j = i - 1; j >= 0 &&
         (eps[j].temporada > k.temporada ||
          (eps[j].temporada == k.temporada && eps[j].episodio > k.episodio)); j--)
      eps[j + 1] = eps[j];
    eps[j + 1] = k;
  }
  if (n) cat_definir_episodios(alvoItem, eps, n);
  free(eps);
  marco("episodios na tela");
  printf("[desc] %s: %d episodios publicados antes dos extras\n", titulo, n);
  fflush(stdout);
  return n;
}

// For add-ons' own IDs (tmdb:, tvdb:, kitsu:...), the episode sheet must come
// from whoever declares /meta/series. Cinemeta only accepts IMDb IDs.
// Validating the response's ID avoids using another title's sheet if an add-on
// reuses the same route or answers with a generic fallback.
static char *metaSerieDosAddons(const char *id) {
  int preferido = addonMetaPreferido();
  for (int passo = -1; passo < addons_n(); passo++) {
    int i = passo < 0 ? preferido : passo;
    char url[ADD_URL_MAX + 96], respostaId[64] = "";
    char *corpo;
    const char *meta, *obj, *fim;
    if (i < 0 || (passo >= 0 && i == preferido) || !addons_tem_meta(i) ||
        contemSemCaixa(addons_base(i), "cinemeta.strem.io")) continue;
    if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
                 addons_base(i), id) >= (int)sizeof url) continue;
    corpo = rede_baixar(url, 8);
    if (!corpo) continue;
    meta = strstr(corpo, "\"meta\"");
    obj = meta ? strchr(meta, '{') : NULL;
    fim = obj ? js_fim(obj) : NULL;
    if (obj && fim) js_texto_raiz_em(obj, fim, "id", respostaId, sizeof respostaId);
    if (obj && respostaId[0] && !strcmp(respostaId, id) &&
        desc_meta_tem_temporadas(corpo)) return corpo;
    free(corpo);
  }
  return NULL;
}

static void *buscarEps(void *u) {
  int alvoItem = epItem;
  const CatItem *orig = cat_item(alvoItem);
  CatItem base;
  const CatItem *it;
  char url[600], *corpo = NULL;
  char serie[64];
  (void)u;
  if (!orig || !cat_id_fonte(orig)[0]) { fioEpVivo = 0; return NULL; }
  // CHANNEL DOESN'T PASS HERE. Cinemeta only knows movie/series by IMDb id
  // ("tt..."); a channel id is "cs:channel:<hash>". "ehFilme = tipo != series"
  // treated a channel as a movie, asked for /meta/movie/<id> with an id that
  // Cinemeta never had, AND the cut at the first ':' (below, when building
  // `serie`) reduced EVERY channel to "cs" — the same cache key for all of
  // them, so the first channel opened "leaked" cast/genre/rating into the
  // following ones. Measured: no channel has type "movie" or "series" (#37).
  if (ehCanal(orig->tipo)) { fioEpVivo = 0; return NULL; }
  // MOVIE PASSES HERE TOO. /meta/movie brings cast, direction, genres and
  // rating — before, only the titles enriched in the catalog had cast, and
  // the movie page opened without the row. What is series-only (episodes,
  // seasons) is skipped below.
  //
  // Cinemeta only knows IMDb IDs. The addons' own IDs go on to their
  // /meta/series route; the prefix up to ':' is neither a title nor a cache key.
  // UNCERTAIN TYPE ("anime" from an AIOMetadata catalog, or any other that is
  // neither movie nor series) DOES NOT BECOME A MOVIE BY DEFAULT: it asks as
  // series and, with no season at all, as movie. What /meta answers decides,
  // and the resolved type is stored in the item (the page, the extras and TMDB
  // read it from there). See desc_meta_tipos.
  const char *tipos[2];
  int nTipos = desc_meta_tipos(orig->tipo, tipos), ti, ehFilme = 1;
  base = *orig;
  it = &base;
  { const char *dp;
    snprintf(serie, sizeof serie, "%s", cat_id_fonte(it));
    dp = !strncmp(serie, "tt", 2) ? strchr(serie, ':') : NULL;
    if (dp) *(char *)dp = 0; }

  for (ti = 0; !strncmp(serie, "tt", 2) && ti < nTipos; ti++) {
    char chave[40];
    int ultimo = ti == nTipos - 1;
    // THE CACHE KEY CARRIES THE TYPE. It used to be just the id, and
    // /meta/movie/tt13293588 and /meta/series/tt13293588 are DIFFERENT titles
    // on Cinemeta: opened once as a movie, the wrong body stayed in the cache
    // and the next opening, already as a series, read "meta do cache" with 0
    // episodes (log 2043).
    desc_meta_chave(chave, sizeof chave, tipos[ti], serie);
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, tipos[ti], serie);
    free(corpo);
    corpo = metaCacheObter(chave);
    marco(corpo ? "episodios: meta do cache" : "episodios: baixando meta");
    if (!corpo) {
      corpo = rede_baixar(url, 25);
      if (!corpo) { if (ultimo) break; continue; }
      metaCacheGuardar(chave, corpo);
    }
    ehFilme = strcmp(tipos[ti], "series") != 0;
    if (ultimo || desc_meta_tem_temporadas(corpo)) break;
  }
  if (strcmp(base.tipo, "movie") &&
      (!corpo || !desc_meta_tem_temporadas(corpo))) {
    free(corpo);
    corpo = metaSerieDosAddons(serie);
    if (corpo) { ehFilme = 0; nTipos = 1; }
  }
  if (!corpo) { fioEpVivo = 0; return NULL; }
  if (!base.imdbFonte[0]) {
    const char *m = strstr(corpo, "\"meta\"");
    const char *obj = m ? strchr(m, '{') : NULL;
    const char *fim = obj ? js_fim(obj) : NULL;
    char imdbReal[sizeof base.imdbFonte] = "";
    if (obj && fim &&
        js_texto_raiz_em(obj, fim, "imdb_id", imdbReal, sizeof imdbReal) &&
        imdbReal[0] == 't' && imdbReal[1] == 't')
      snprintf(base.imdbFonte, sizeof base.imdbFonte, "%s", imdbReal);
  }
  if (nTipos > 1) {
    const char *resolvido = ehFilme ? "movie" : "series";
    printf("[desc] %s: tipo '%s' do catalogo resolvido como '%s' pelo /meta\n",
           it->titulo, orig->tipo, resolvido);
    snprintf(base.tipo, sizeof base.tipo, "%s", resolvido);
    // A TMDB id is only valid with the right type (/movie/94664 and /tv/94664 are
    // different works); the /find below resolves it again by the new type.
    base.tmdb = 0;
  }
  if (!ehFilme) {
    publicarEpisodios(corpo, alvoItem, it->titulo);
    // Season and date of each episode for the still fallback: when
    // TMDB splits the series into other seasons (One Piece), it is by them that
    // TMDB's still is found (artereserva.h).
    arte_reserva_episodios(serie, corpo);
  }
  // THE MAP OF WATCHED EPISODES IS NOT REQUESTED HERE, and this line exists to
  // say why: extras.c ALREADY downloads /shows/<id>/progress/watched when the
  // title opens, and now feeds vistoep from there. A version of this file once
  // requested it again — two identical requests per title, for the second to
  // overwrite the first with the same data.
  // The SAME response brings cast, direction and the list of seasons. Fetching
  // again for each one would be three trips to the same place.
  {
    CatItem edit = *it;
    const char *c = js_array(corpo, NULL, "cast");
    int k = 0;
    while (c && k < CAT_ELENCO_MAX) {
      size_t n2 = 0;
      const char *p2 = c;
      if (*p2 != '"') break;
      p2++;
      while (*p2 && *p2 != '"' && n2 + 1 < sizeof edit.elenco[k].nome)
        edit.elenco[k].nome[n2++] = *p2++;
      edit.elenco[k].nome[n2] = 0;
      edit.elenco[k].papel[0] = 0;   // Cinemeta doesn't say the character
      edit.elenco[k].foto[0] = 0;
      k++;
      p2++;
      while (*p2 == ' ') p2++;
      c = (*p2 == ',') ? p2 + 1 : NULL;
      while (c && *c == ' ') c++;
    }
    edit.nElenco = k;
    { const char *dr = js_array(corpo, NULL, "director");
      if (dr && *dr == '"') {
        size_t n2 = 0;
        dr++;
        while (*dr && *dr != '"' && n2 + 1 < sizeof edit.direcao)
          edit.direcao[n2++] = *dr++;
        edit.direcao[n2] = 0;
      } }
    // GENRES, RATING AND COUNTRY. They only came from the CATALOG, and Cinemeta's
    // catalog brings none of the three: the meta line was left with the TYPE
    // ("Programa de TV") in place of the genres, with no IMDb badge and no
    // country. /meta brings all three, and this function already has the
    // response in hand — not reading it was wasting a trip that had already
    // been paid for.
    { const char *g = js_array(corpo, NULL, "genres");
      char lista[160]; size_t n3 = 0;
      lista[0] = 0;
      while (g && *g == '"' && n3 + 1 < sizeof lista) {
        const char *p2 = g + 1;
        if (n3) { // separador do web: espaco, ponto medio, espaco
          if (n3 + 4 >= sizeof lista) break;
          lista[n3++] = ' '; lista[n3++] = '\xc2'; lista[n3++] = '\xb7'; lista[n3++] = ' ';
        }
        while (*p2 && *p2 != '"' && n3 + 1 < sizeof lista) lista[n3++] = *p2++;
        lista[n3] = 0;
        if (*p2 == '"') p2++;
        while (*p2 == ' ') p2++;
        g = (*p2 == ',') ? p2 + 1 : NULL;
        while (g && *g == ' ') g++;
      }
      if (lista[0]) snprintf(edit.genero, sizeof edit.genero, "%s", lista); }
    { double nota = js_num(corpo, NULL, "imdbRating", 0.0);
      // The field comes as "8.1" (string or number); we store it times 10 to fit
      // in an int without losing the decimal place, as the rest of the catalog
      // already does.
      if (nota > 0.0) {
        int n10 = (int)(nota * 10.0 + 0.5);
        if (n10 > 99) n10 /= 10;      // ja veio multiplicado
        edit.nota = n10;
      } }
    js_texto(corpo, NULL, "country", edit.pais, sizeof edit.pais);
    // Seasons present, without repeats and in order.
    { const char *v = js_array(corpo, NULL, "videos");
      edit.nTemporadas = 0;
      while (v) {
        const char *fv = js_fim(v);
        int t2 = (int)js_num(v, fv, "season", -1);
        if (t2 > 0) {
          int j, achou = 0;
          for (j = 0; j < edit.nTemporadas; j++)
            if (edit.temporadas[j] == t2) { achou = 1; break; }
          if (!achou && edit.nTemporadas < CAT_TEMP_MAX) edit.temporadas[edit.nTemporadas++] = t2;
        }
        v = js_prox(fv);
      }
      { int i2, j2, tmp;
        for (i2 = 0; i2 < edit.nTemporadas; i2++)
          for (j2 = i2 + 1; j2 < edit.nTemporadas; j2++)
            if (edit.temporadas[j2] < edit.temporadas[i2]) {
              tmp = edit.temporadas[i2];
              edit.temporadas[i2] = edit.temporadas[j2];
              edit.temporadas[j2] = tmp;
            } } }
    // Publishes text, genres and seasons before the image enrichment.
    cat_atualizar_item(alvoItem, &edit);
    marco("detalhe: meta basico na tela");
    // Cinemeta supplies the base list. First it tries the texts from this
    // profile's metadata addon (with no need for a TMDB key); then it
    // complements the open season with TMDB. The other seasons wait for the
    // series sheet, so as not to delay its title and its art.
    CatEp *epsLocalizados = NULL;
    int nEpsLocalizados = 0, tmdbIdResolvido = 0;
    long tmdbIdSerie = 0;
    char nomeAntes[sizeof edit.nomeEpisodio] = "";
    const char *chaveEps = desc_chave_tmdb();
    if (!ehFilme) {
      nEpsLocalizados = cat_n_episodios(alvoItem);
      if (nEpsLocalizados > 0)
        epsLocalizados = malloc(sizeof(CatEp) * (size_t)nEpsLocalizados);
      if (epsLocalizados) {
        for (int i2 = 0; i2 < nEpsLocalizados; i2++) {
          const CatEp *e0 = cat_episodio(alvoItem, i2);
          if (e0) epsLocalizados[i2] = *e0;
          else memset(&epsLocalizados[i2], 0, sizeof epsLocalizados[i2]);
          if (epsLocalizados[i2].temporada == edit.temporada &&
              epsLocalizados[i2].episodio == edit.episodio)
            snprintf(nomeAntes, sizeof nomeAntes, "%s", epsLocalizados[i2].nome);
        }
        int mudaram = desc_addon_buscar_episodios(serie, epsLocalizados,
                                                  nEpsLocalizados);
        if (mudaram) {
          cat_definir_episodios(alvoItem, epsLocalizados, nEpsLocalizados);
          desc_nome_episodio_atual(&edit, epsLocalizados, nEpsLocalizados,
                                   nomeAntes);
          printf("[desc] %s: addon complementou %d episodios\n",
                 edit.titulo, mudaram);
          fflush(stdout);
        }
      }
    }
    if (epsLocalizados && ajustes_tmdb_eps() && chaveEps[0]) {
      // An arc card may have that arc's TMDB, while Cinemeta's episodes
      // belong to the main series. Resolve the TMDB through the canonical
      // IMDb before complementing the season.
      long tmdbId = edit.imdbFonte[0] ? 0 : edit.tmdb;
      if (tmdbId <= 0) {
        char urlFind[400];
        char *respFind;
        snprintf(urlFind, sizeof urlFind,
                 "%s/find/%s?api_key=%s&external_source=imdb_id",
                 TMDB, serie, chaveEps);
        respFind = rede_baixar(urlFind, 20);
        if (respFind) {
          const char *p3 = js_array(respFind, NULL, "tv_results");
          if (p3) tmdbId = (long)js_num(p3, js_fim(p3), "id", 0.0);
          free(respFind);
        }
      }
      if (tmdbId > 0) {
        tmdbIdSerie = tmdbId;
        if (!edit.imdbFonte[0]) edit.tmdb = tmdbId;
        tmdbIdResolvido = 1;
        int mudaram = desc_tmdb_buscar_temporadas(
            epsLocalizados, nEpsLocalizados, tmdbId, chaveEps, epTemp, 1);
        if (mudaram) {
          cat_definir_episodios(alvoItem, epsLocalizados, nEpsLocalizados);
          desc_nome_episodio_atual(&edit, epsLocalizados, nEpsLocalizados,
                                   nomeAntes);
        }
      }
    }
    { char idBase[24];
      const char *dp;
      snprintf(idBase, sizeof idBase, "%s", cat_id_fonte(it));
      dp = strchr(idBase, ':');
      if (dp) *(char *)dp = 0;
      fotosDoElenco(&edit, idBase, !strcmp(it->tipo, "series")); }
    cat_atualizar_item(alvoItem, &edit);
    printf("[desc] %s: %d atores, dir='%s', %d temporadas\n",
           edit.titulo, edit.nElenco, edit.direcao, edit.nTemporadas);
    fflush(stdout);
    if (epsLocalizados && tmdbIdResolvido) {
      int mudaram = desc_tmdb_buscar_temporadas(
          epsLocalizados, nEpsLocalizados, tmdbIdSerie, chaveEps, epTemp, 0);
      if (mudaram) {
        cat_definir_episodios(alvoItem, epsLocalizados, nEpsLocalizados);
        desc_nome_episodio_atual(&edit, epsLocalizados, nEpsLocalizados,
                                 nomeAntes);
        cat_atualizar_item(alvoItem, &edit);
        printf("[desc] %s: TMDB complementou %d episodios adicionais\n",
               edit.titulo, mudaram);
        fflush(stdout);
      }
    }
    free(epsLocalizados);
  }

  free(corpo);
  fioEpVivo = 0;
  return NULL;
}

// Request NOT YET SERVED, when one arrives with a thread in flight. Before
// this was `if (fioEpVivo) return;` — the request was dropped on the floor,
// and switching season while the previous one loaded left the list on the
// WRONG season forever, with no retry. Keeping the last one (not queuing all) is
// right: the owner wants the season where he STOPPED, not the ones he passed
// through.
static int pendItem = -1, pendTemp;

// --- SEE ALL -----------------------------------------------------------------
//
// A SEPARATE list from the home's catalog, on purpose: the home keeps 12 per
// row and it is what the library and search scan. Dumping 200 items of a
// catalog in there would change what those two screens see because of a
// navigation the owner may close in the next second.
#define VT_PASSO 100        // the web's default `skipStep` when the addon doesn't say

static CatItem  vtItens[VT_MAX];
static int      vtN;
static char     vtBase[ADD_URL_MAX], vtTipo[8], vtCat[96], vtGenre[96];
static int      vtPagina, vtFim, vtFioVivo, vtErro;
static unsigned vtGeracao;
// Non-addon source opened by desc_vertudo_fonte (issue #44): vtProvedor 1 is
// TMDB, 2 is Trakt; vtFonte is a zeroed copy of the ColSource so the memcmp of
// "same source" is safe (the struct has padding).
static ColSource vtFonte;
static int      vtProvedor;
static pthread_mutex_t vtTrava = PTHREAD_MUTEX_INITIALIZER;

// A TMDB result item (results[], items[], cast[], crew[], parts[]) becomes a
// CatItem. The id stays "tmdb:<n>" — it isn't imdb, and whoever opens it
// resolves through desc_pedir_titulo_tmdb (vertudo checks the prefix). The
// type comes from the item's media_type when it exists (combined_credits mixes
// movie and series); without it the source's default type applies.
static int deMetaTmdb(const char *p, const char *f, const char *tipoPadrao,
                      CatItem *d) {
  char v[512];
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_texto(p, f, "title", d->titulo, sizeof d->titulo) &&
      !js_texto(p, f, "name", d->titulo, sizeof d->titulo)) return 0;
  if (!js_texto(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, "https://image.tmdb.org/t/p/w342%s", v);
  if (js_texto(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    // w1280 and not original: see the math in the same passage of deMeta — 33 MB
    // decoded per art on the TV's weak core.
    snprintf(d->backdrop, sizeof d->backdrop, "https://image.tmdb.org/t/p/w1280%s", v);
  else snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (js_texto(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
             "https://image.tmdb.org/t/p/w1280%s", v);
  { char mt[12] = "";
    js_texto(p, f, "media_type", mt, sizeof mt);
    snprintf(d->tipo, sizeof d->tipo, "%s",
             !strcmp(mt, "tv") ? "series" : mt[0] ? "movie" : tipoPadrao); }
  snprintf(d->imdb, sizeof d->imdb, "tmdb:%ld", id);
  d->tmdb = id;
  { char dt[16] = "";
    if (!js_texto(p, f, "release_date", dt, sizeof dt))
      js_texto(p, f, "first_air_date", dt, sizeof dt);
    snprintf(d->meta, sizeof d->meta, "%.4s", dt); }
  snprintf(d->genero, sizeof d->genero, "%s", i18n(rotuloTipoSing(d->tipo)));
  d->nota = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_texto(p, f, "overview", d->sinopse, sizeof d->sinopse);
  seriealias_aplicar(d);
  return 1;
}

// Trakt list entry ({type, movie:{...}} / {type, show:{...}}). Only what has
// ids.imdb gets in — without it there's no way to resolve the title in any
// catalog. The poster does NOT come in the list response (the web reads
// entity.images, which only arrives with extended=full; even so not every list
// brings them) — whoever fills it in is trakt_enfeitar_lote after the page
// parse.
static int deMetaTrakt(const char *p, const char *f, const char *midia,
                       CatItem *d) {
  char bruto[1400], ids[400], v[64];
  const char *e, *fe;
  int serie;
  memset(d, 0, sizeof *d);
  // The title object is under "movie" or "show"; the source's media says which,
  // but it accepts both because mixed lists exist. js_bruto returns the raw
  // object, with the keys — the parse happens over this copy.
  serie = !strcasecmp(midia, "TV");
  if (!js_bruto(p, f, serie ? "show" : "movie", bruto, sizeof bruto)) {
    serie = !serie;
    if (!js_bruto(p, f, serie ? "show" : "movie", bruto, sizeof bruto))
      return 0;
  }
  e = bruto; fe = bruto + strlen(bruto);
  if (!js_bruto(e, fe, "ids", ids, sizeof ids) ||
      !js_texto(ids, ids + strlen(ids), "imdb", v, sizeof v) || !v[0])
      return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", v);
  if (!js_texto(e, fe, "title", d->titulo, sizeof d->titulo) &&
      !js_texto(e, fe, "name", d->titulo, sizeof d->titulo)) return 0;
  { long ano = (long)js_num(e, fe, "year", 0.0);
    if (ano) snprintf(d->meta, sizeof d->meta, "%ld", ano); }
  snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
  snprintf(d->genero, sizeof d->genero, "%s", i18n(rotuloTipoSing(d->tipo)));
  return 1;
}

// Translates the site editor's "filters" object into parameters for TMDB's
// /discover — same list of keys as the web's applyTmdbDiscoverFilters.
static void tmdbFiltros(char *q, size_t n, const char *filtros, int isTv) {
  const char *fim = filtros ? filtros + strlen(filtros) : NULL;
  static const struct { const char *js, *url; int soTv; } M[] = {
    {"withGenres","with_genres",0}, {"withoutGenres","without_genres",0},
    {"voteAverageGte","vote_average.gte",0}, {"voteAverageLte","vote_average.lte",0},
    {"voteCountGte","vote_count.gte",0},
    {"withOriginalLanguage","with_original_language",0},
    {"withOriginCountry","with_origin_country",0},
    {"withKeywords","with_keywords",0}, {"withoutKeywords","without_keywords",0},
    {"withCompanies","with_companies",0}, {"withoutCompanies","without_companies",0},
    {"withNetworks","with_networks",1},
    {"withRuntimeGte","with_runtime.gte",0}, {"withRuntimeLte","with_runtime.lte",0},
  };
  char v[128];
  size_t u;
  if (!filtros || *filtros != '{') return;
  for (u = 0; u < sizeof M / sizeof *M; u++) {
    if (M[u].soTv && !isTv) continue;
    if (js_texto(filtros, fim, M[u].js, v, sizeof v) && v[0])
      snprintf(q + strlen(q), n - strlen(q), "&%s=%s", M[u].url, v);
  }
  if (js_texto(filtros, fim, "releaseDateGte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.gte=%s",
             isTv ? "first_air_date" : "release_date", v);
  if (js_texto(filtros, fim, "releaseDateLte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.lte=%s",
             isTv ? "first_air_date" : "release_date", v);
  { long ano = (long)js_num(filtros, fim, "year", 0.0);
    if (ano > 0)
      snprintf(q + strlen(q), n - strlen(q), "&%s=%ld",
               isTv ? "first_air_date_year" : "year", ano); }
  if (js_texto(filtros, fim, "withWatchProviders", v, sizeof v) && v[0]) {
    char reg[8] = "";
    js_texto(filtros, fim, "watchRegion", reg, sizeof reg);
    snprintf(q + strlen(q), n - strlen(q), "&watch_region=%s&with_watch_providers=%s",
             reg[0] ? reg : "US", v);
  }
}

// Builds the URL of page `pagina` of the TMDB source. Mirrors the web's
// fetchTmdbSourceItems: COLLECTION, LIST, PERSON/DIRECTOR and discover.
// Returns the name of the items array in the response via `vetor` ("results",
// "items", "cast", "crew" or "parts") and 0 when the API key is missing.
static const char *tmdbMontarUrl(const ColSource *f, int pagina,
                                 char *url, size_t n) {
  int isTv = !strcasecmp(f->midia, "TV") || !strcasecmp(f->tmdbTipo, "NETWORK");
  const char *mt = isTv ? "tv" : "movie";
  const char *chave = desc_chave_tmdb();
  if (!chave[0]) return NULL;
  if (!strcasecmp(f->tmdbTipo, "COLLECTION") && f->tmdbId > 0) {
    snprintf(url, n, "%s/collection/%ld?api_key=%s&language=%s",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma());
    return "parts";
  }
  if (!strcasecmp(f->tmdbTipo, "LIST") && f->tmdbId > 0) {
    snprintf(url, n, "%s/list/%ld?api_key=%s&language=%s&page=%d",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma(), pagina);
    return "items";
  }
  if ((!strcasecmp(f->tmdbTipo, "PERSON") || !strcasecmp(f->tmdbTipo, "DIRECTOR"))
      && f->tmdbId > 0) {
    snprintf(url, n, "%s/person/%ld/combined_credits?api_key=%s&language=%s",
             TMDB, f->tmdbId, chave, desc_tmdb_idioma());
    return !strcasecmp(f->tmdbTipo, "DIRECTOR") ? "crew" : "cast";
  }
  { char q[1400] = "";
    snprintf(q, sizeof q, "&sort_by=%s",
             f->ordenar[0] ? f->ordenar
                           : isTv ? "first_air_date.desc" : "popularity.desc");
    tmdbFiltros(q, sizeof q, f->filtros, isTv);
    if (!strcasecmp(f->tmdbTipo, "COMPANY") && f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&with_companies=%ld", f->tmdbId);
    else if (!strcasecmp(f->tmdbTipo, "NETWORK") && f->tmdbId > 0) {
      // Network: same as the web — only what has already come out, and with_status
      // excludes cancelled pilots and productions with no date.
      char hoje[12] = "";
      { time_t t = time(NULL); struct tm tmv;
        if (localtime_r(&t, &tmv))
          snprintf(hoje, sizeof hoje, "%04d-%02d-%02d",
                   tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
      snprintf(q + strlen(q), sizeof q - strlen(q),
               "&with_networks=%ld&first_air_date.lte=%s&with_status=0|3|4",
               f->tmdbId, hoje[0] ? hoje : "9999-12-31");
    } else if (f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&%s=%ld",
               isTv ? "with_networks" : "with_companies", f->tmdbId);
    snprintf(url, n, "%s/discover/%s?api_key=%s&language=%s&page=%d%s",
             TMDB, mt, chave, desc_tmdb_idioma(), pagina, q);
    return "results";
  }
}

static void *fioVerTudo(void *u) {
  (void)u;
  for (;;) {
  char url[ADD_REQUEST_URL_MAX], base[ADD_URL_MAX], type[8], id[96], genre[96], encoded[290], *corpo;
  int raw=0, skip, cap, prov;unsigned generation;
  ColSource fonte;
  pthread_mutex_lock(&vtTrava);
  skip=vtPagina;generation=vtGeracao;prov=vtProvedor;
  memset(&fonte,0,sizeof fonte);fonte=vtFonte;
  snprintf(base,sizeof base,"%s",vtBase);snprintf(type,sizeof type,"%s",vtTipo);
  snprintf(id,sizeof id,"%s",vtCat);snprintf(genre,sizeof genre,"%s",vtGenre);
  pthread_mutex_unlock(&vtTrava);

  // NON-ADDON SOURCE (issue #44): a site collection folder whose content
  // comes from TMDB or Trakt, not from an addon catalog. vtPagina here is the
  // page NUMBER (starts at 1), not the item skip.
  if (prov) {
    CatItem lote[48]; int nl=0, semMais=0, ok=0;
    corpo=NULL;
    if (prov==1) {
      const char *vetor=tmdbMontarUrl(&fonte,skip,url,sizeof url);
      if (vetor) corpo=rede_baixar(url,12);
      if (corpo) {
        const char *padrao=!strcasecmp(fonte.midia,"TV")?"series":"movie";
        const char *p=js_array(corpo,NULL,vetor);
        for(;p&&nl<48;p=js_prox(js_fim(p))) {
          const char *f=js_fim(p);raw++;
          // DIRECTOR: the response is the whole crew[] and only those with
          // job=Director get in — the web filters the same way.
          if (!strcasecmp(fonte.tmdbTipo,"DIRECTOR")) {
            char job[48]="";
            js_texto(p,f,"job",job,sizeof job);
            if (strcasecmp(job,"director")) continue;
          }
          if (deMetaTmdb(p,f,padrao,&lote[nl])) nl++;
        }
        if (!strcasecmp(fonte.tmdbTipo,"COLLECTION")||
            !strcasecmp(fonte.tmdbTipo,"PERSON")||
            !strcasecmp(fonte.tmdbTipo,"DIRECTOR")) semMais=1;
        else {
          long tp=(long)js_num(corpo,NULL,"total_pages",0);
          long pg=(long)js_num(corpo,NULL,"page",skip);
          if (!tp||pg>=tp||!nl) semMais=1;
        }
        ok=1;
      }
    } else {
      // Public Trakt list: only needs the app's client id, not the person's
      // token (the web does the same — buildTraktHeaders).
      const char *cli=nuvem_trakt_cliente();
      if (cli[0]) {
        char chave[160];
        const char *cab[]={"trakt-api-version: 2",NULL,NULL};
        snprintf(chave,sizeof chave,"trakt-api-key: %s",cli);
        cab[1]=chave;
        snprintf(url,sizeof url,
          "https://api.trakt.tv/lists/%ld/items/%s?page=%d&limit=40&sort_by=%s&sort_how=%s",
          fonte.traktLista,!strcasecmp(fonte.midia,"TV")?"show":"movie",
          skip,fonte.ordenar[0]?fonte.ordenar:"rank",
          fonte.ordem[0]?fonte.ordem:"asc");
        corpo=rede_baixar_com(url,12,cab);
        if (corpo) {
          const char *p=*corpo=='['?js_raiz_array(corpo):NULL;
          for(;p&&nl<48;p=js_prox(js_fim(p))) {
            const char *f=js_fim(p);raw++;
            if (deMetaTrakt(p,f,fonte.midia,&lote[nl])) nl++;
          }
          // rede_baixar doesn't return headers; fewer than a full page is the
          // end of the list (the web reads X-Pagination-Page-Count, same effect).
          if (raw<40) semMais=1;
          ok=1;
        }
      }
    }
    free(corpo);
    // Trakt items arrive without a poster: the whole batch gets art through
    // Cinemeta at once, as the "Continuar assistindo" row already does.
    if (prov==2&&nl) trakt_enfeitar_lote(lote,nl);
    pthread_mutex_lock(&vtTrava);
    if(generation!=vtGeracao){pthread_mutex_unlock(&vtTrava);continue;}
    { int added=0;
      for(int i=0;i<nl&&vtN<VT_MAX;i++){
        int dup=0;
        for(int j=0;j<vtN;j++)
          if(lote[i].imdb[0]&&!strcmp(vtItens[j].imdb,lote[i].imdb)
             &&!strcmp(vtItens[j].tipo,lote[i].tipo)){dup=1;break;}
        if(!dup){vtItens[vtN++]=lote[i];added++;}
      }
      vtErro=!ok;
      if(ok){if(semMais||!added||vtN>=VT_MAX)vtFim=1;else vtPagina=skip+1;}
      vtFioVivo=0; }
    pthread_mutex_unlock(&vtTrava);
    return NULL;
  }

  int z=0;
  for(const unsigned char *c=(const unsigned char *)genre;*c&&z<(int)sizeof encoded-4;c++) {
    if((*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||(*c>='0'&&*c<='9')||*c=='-'||*c=='_')encoded[z++]=*c;
    else {snprintf(encoded+z,4,"%%%02X",*c);z+=3;}
  }encoded[z]=0;
  char recurso[512];
  if(genre[0])snprintf(recurso,sizeof recurso,"/catalog/%s/%s/genre=%s&skip=%d.json",type,id,encoded,skip);
  else if(skip)snprintf(recurso,sizeof recurso,"/catalog/%s/%s/skip=%d.json",type,id,skip);
  else snprintf(recurso,sizeof recurso,"/catalog/%s/%s.json",type,id);
  int montou = 0;
  for (int a = 0; a < addons_n(); a++)
    if (!strcmp(addons_base(a), base)) {
      montou = addons_montar_url(a, recurso, url, sizeof url);
      break;
    }
  if (!montou) montou = snprintf(url, sizeof url, "%s%s", base, recurso) < (int)sizeof url;
  if (!montou) { pthread_mutex_lock(&vtTrava); vtErro=1; vtFioVivo=0; pthread_mutex_unlock(&vtTrava); return NULL; }
  corpo=rede_baixar(url,10);
  cap=strstr(id,"top100")?100:strstr(id,"top250")?250:VT_MAX;
  pthread_mutex_lock(&vtTrava);
  if(generation!=vtGeracao){pthread_mutex_unlock(&vtTrava);free(corpo);continue;}
  pthread_mutex_unlock(&vtTrava);
  const char *first=corpo?js_array(corpo,NULL,"metas"):NULL;
  int valid=corpo&&strstr(corpo,"\"metas\"");
  int added=0;
  for(const char *p=first;p;p=js_prox(js_fim(p))) {
    const char *f=js_fim(p);raw++;
    CatItem it;
    if (deMeta(p, f, type, &it)) {
      pthread_mutex_lock(&vtTrava);
      int duplicate=0;
      for(int i=0;i<vtN;i++)if(it.imdb[0]&&!strcmp(vtItens[i].imdb,it.imdb)&&!strcmp(vtItens[i].tipo,it.tipo)){duplicate=1;break;}
      if(generation==vtGeracao&&vtN<cap&&!duplicate){vtItens[vtN++]=it;added++;}
      pthread_mutex_unlock(&vtTrava);
    }
  }
  free(corpo);
  pthread_mutex_lock(&vtTrava);
  if(generation!=vtGeracao){pthread_mutex_unlock(&vtTrava);continue;}
  vtErro=!valid;
  // Skip uses the quantity received, not 100 presumed. Many addons deliver
  // 20/50 per page. Repetition with no new ids also ends the pagination.
  if(valid){vtPagina+=raw;if(!raw||!added||vtN>=cap)vtFim=1;}
  vtFioVivo=0;
  pthread_mutex_unlock(&vtTrava);
  return NULL;
  }
}

static void vtDisparar(void) {
  pthread_t t;
  pthread_attr_t at;
  pthread_mutex_lock(&vtTrava);
  if (vtFioVivo || vtFim || (!vtBase[0] && !vtProvedor)) {pthread_mutex_unlock(&vtTrava);return;}
  vtFioVivo = 1;
  vtErro=0;
  // fioVerTudo stacks big buffers; on macOS the default pthread stack
  // overflows (collections.sh: Bus error in ___chkstk_darwin).
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 2u * 1024u * 1024u);
  if (pthread_create(&t, &at, fioVerTudo, NULL) != 0) vtFioVivo = 0;
  else pthread_detach(t);
  pthread_attr_destroy(&at);
  pthread_mutex_unlock(&vtTrava);
}

void desc_vertudo_abrir(const char *base, const char *tipo, const char *catId) {
  desc_vertudo_filtro(base,tipo,catId,"");
}
void desc_vertudo_filtro(const char *base, const char *tipo, const char *catId,const char *genre) {
  if (!base || !tipo || !catId) return;
  pthread_mutex_lock(&vtTrava);
  // The same catalog that is already open: keeps what was already read instead
  // of starting over from zero (the owner may have gone back and come in again).
  if (!vtProvedor && !strcmp(vtBase, base) && !strcmp(vtTipo, tipo) && !strcmp(vtCat, catId)
      && !strcmp(vtGenre,genre?genre:"") && vtN > 0) {
    pthread_mutex_unlock(&vtTrava);
    return;
  }
  snprintf(vtBase, sizeof vtBase, "%s", base);
  snprintf(vtTipo, sizeof vtTipo, "%s", tipo);
  snprintf(vtCat,  sizeof vtCat,  "%s", catId);
  snprintf(vtGenre,sizeof vtGenre,"%s",genre?genre:"");
  vtProvedor=0;
  vtN = 0; vtPagina = 0; vtFim = 0;vtErro=0;vtGeracao++;
  pthread_mutex_unlock(&vtTrava);
  vtDisparar();
}

// Opens a non-addon collection-folder source (issue #44): "tmdb" or
// "trakt". Same protocol as the addon catalog — new generation, memory kept
// between openings of the same source — only who answers changes.
void desc_vertudo_fonte(const ColSource *s) {
  ColSource copia;
  if (!s || !s->prov[0]) return;
  memset(&copia, 0, sizeof copia); copia = *s;
  pthread_mutex_lock(&vtTrava);
  if (vtProvedor && !memcmp(&vtFonte, &copia, sizeof copia) && vtN > 0) {
    pthread_mutex_unlock(&vtTrava); return;
  }
  vtFonte = copia;
  vtProvedor = !strcmp(s->prov, "trakt") ? 2 : 1;
  vtBase[0] = 0;
  vtN = 0; vtPagina = 1; vtFim = 0; vtErro = 0; vtGeracao++;
  pthread_mutex_unlock(&vtTrava);
  vtDisparar();
}

void desc_vertudo_mais(void) { vtDisparar(); }
int  desc_vertudo_n(void) { pthread_mutex_lock(&vtTrava);int n=vtN;pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_carregando(void) { pthread_mutex_lock(&vtTrava);int n=vtFioVivo;pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_fim(void) { pthread_mutex_lock(&vtTrava);int n=vtFim;pthread_mutex_unlock(&vtTrava);return n; }
int  desc_vertudo_erro(void) { pthread_mutex_lock(&vtTrava);int n=vtErro;pthread_mutex_unlock(&vtTrava);return n; }
void desc_vertudo_fechar(void) { /* keeps what it read; see desc_vertudo_abrir */ }

int desc_vertudo_item(int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&vtTrava);
  if (dst && i >= 0 && i < vtN) { memcpy(dst, &vtItens[i], sizeof *dst); ok = 1; }
  pthread_mutex_unlock(&vtTrava);
  return ok;
}

void desc_episodios(int indiceItem, int temporada) {
  if (fioEpVivo) { pendItem = indiceItem; pendTemp = temporada; return; }
  // The list is now SINGLE and covers all the seasons, so having any episode of
  // this title is enough — switching tabs requests nothing.
  (void)temporada;
  if (cat_n_episodios(indiceItem) > 0) return;
  epItem = indiceItem; epTemp = temporada;
  fioEpVivo = 1;
  if (pthread_create(&fioEp, NULL, buscarEps, NULL) != 0) fioEpVivo = 0;
  else pthread_detach(fioEp);
}

int desc_episodios_carregando(int indiceItem) {
  return (fioEpVivo && epItem == indiceItem) || pendItem == indiceItem;
}

// Called per frame by whoever draws, so the stored request goes out as soon as
// the previous thread frees up.
void desc_episodios_pendente(void) {
  int i, t;
  if (fioEpVivo || pendItem < 0) return;
  i = pendItem; t = pendTemp;
  pendItem = -1;
  desc_episodios(i, t);
}

// --- TITLE ON DEMAND ----------------------------------------------------------
//
// Opening an actor's filmography credit, or a "More like this" item, requires
// the meta of a title that the owner's catalog does NOT have. Before, those
// items were grayed out and didn't open, which left the filmography decorative.
//
// The meta comes from Cinemeta, the same source as the rest of the catalog, and
// the item goes at the END of the vector (cat_acrescentar). The type isn't
// known in advance — TMDB says "movie"/"tv" on the credit, but Trakt's related
// doesn't — so it tries movie and, if there is none, series. Two calls in the
// worst case, one in the common case.
static char sobId[24];
static long sobTmdb;          // when > 0, the IMDb id still needs to be resolved
static char sobTipo[8];
static int  sobIndice = -1;   // resultado, consumido por desc_titulo_pronto
static int  sobFioVivo;
static pthread_t sobFio;

static void *buscarTitulo(void *arg) {
  char url[200], id[24], *corpo;
  int achou = -1, passo;
  (void)arg;
  snprintf(id, sizeof id, "%s", sobId);

  // An actor's credit arrives with the TMDB id, not the IMDb one — the
  // combined_credits doesn't bring imdb_id. `external_ids` does the translation,
  // and it's a single call, made only when the owner opens the credit.
  if (sobTmdb > 0) {
    const char *chave = desc_chave_tmdb();
    id[0] = 0;
    if (chave && chave[0]) {
      snprintf(url, sizeof url, "%s/%s/%ld/external_ids?api_key=%s", TMDB,
               strcmp(sobTipo, "tv") ? "movie" : "tv", sobTmdb, chave);
      corpo = rede_baixar(url, 15);
      if (corpo) { js_texto(corpo, NULL, "imdb_id", id, sizeof id); free(corpo); }
    }
    if (!id[0] || id[0] != 't') {
      printf("[desc] sob demanda tmdb %ld -> sem imdb\n", sobTmdb); fflush(stdout);
      sobIndice = -1; sobFioVivo = 0; return NULL;
    }
    // Do we already have it? Then just open it.
    { int j = cat_indice_por_imdb(id);
      if (j >= 0) { sobIndice = j; sobFioVivo = 0; return NULL; } }
  }

  for (passo = 0; passo < 2 && achou < 0; passo++) {
    // TMDB has already said whether the credit is TV. Asking movie first can
    // bring a different work with the same number in the movie catalog.
    const char *tipo = sobTmdb > 0 && !strcmp(sobTipo, "tv") ?
                       (passo ? "movie" : "series") :
                       (passo ? "series" : "movie");
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, tipo, id);
    corpo = rede_baixar(url, 20);
    if (!corpo) continue;
    { const char *m = strstr(corpo, "\"meta\"");
      CatItem it;
      if (m && deMeta(m, NULL, tipo, &it)) {
        if (it.imdb[0] && strcmp(it.imdb, id)) { free(corpo); continue; }
        // The request's own id rules: Cinemeta sometimes returns the field
        // empty, and without it the title would enter the catalog with no key and
        // couldn't be reopened or match progress.
        if (!it.imdb[0]) snprintf(it.imdb, sizeof it.imdb, "%s", id);
        achou = cat_acrescentar(&it);
      } }
    free(corpo);
  }
  printf("[desc] sob demanda %s -> indice %d\n", id, achou); fflush(stdout);
  sobIndice = achou;
  sobFioVivo = 0;
  return NULL;
}

void desc_pedir_titulo_tmdb(long tmdbId, const char *tipo) {
  if (tmdbId <= 0 || sobFioVivo) return;
  sobTmdb = tmdbId;
  snprintf(sobTipo, sizeof sobTipo, "%s", tipo ? tipo : "movie");
  sobId[0] = 0;
  sobIndice = -1;
  sobFioVivo = 1;
  if (pthread_create(&sobFio, NULL, buscarTitulo, NULL) != 0) sobFioVivo = 0;
  else pthread_detach(sobFio);
}

void desc_pedir_titulo(const char *imdb) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || sobFioVivo) return;
  // Cuts the episode suffix, if present: the meta is of the TITLE.
  dp = strchr(imdb, ':');
  if (dp) { size_t k = (size_t)(dp - imdb);
            if (k >= sizeof id) k = sizeof id - 1;
            memcpy(id, imdb, k); id[k] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  if (cat_indice_por_imdb(id) >= 0) return;   // ja temos
  snprintf(sobId, sizeof sobId, "%s", id);
  sobTmdb = 0;
  sobIndice = -1;
  sobFioVivo = 1;
  if (pthread_create(&sobFio, NULL, buscarTitulo, NULL) != 0) sobFioVivo = 0;
  else pthread_detach(sobFio);
}

int desc_titulo_pronto(void) { int v = sobIndice; sobIndice = -1; return v; }
int desc_titulo_buscando(void) { return sobFioVivo; }

// Language of TMDB's texts. Before, it was only the interface language; now
// the account can choose another in Settings -> Integrations (tmdb_language),
// and "Da interface" ("From the interface") remains the default — see
// ajustes_tmdb_idioma().
const char *desc_tmdb_idioma(void) { return ajustes_tmdb_idioma(); }
