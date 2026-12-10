#include "extras.h"
#include "marco.h"
#include "vistoep.h"
#include "trakt.h"
#include "rede.h"
#include "js.h"
#include "descoberta.h"
#include "ajustes.h"
#include "agenda.h"
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static int  notaTrakt, votosTrakt;
static int  notas[EX_NFONTES];
static char mdbChave[80];
static char dirArteEx[512];

// Provider name in the mdbList api AND name of the brand file in art/marcas.
// The order is the enum's, which is that of the web's renderExternalRatingsRow.
static const char *FONTE[EX_NFONTES] = {
  "trakt", "imdb", "tmdb", "tomatoes", "audience", "metacritic", "letterboxd"
};

// THE SCALE CHANGES PER PROVIDER, and not the way it seems. CHECKED on the api
// with tt9737326: imdb=6.2 (0..10), but trakt=66 and tmdb=70 — both in
// PERCENTAGE, along with tomatoes=59, audience=46 and metacritic=53. I had
// assumed trakt and tmdb came in 0..10 like imdb, and the result was "10.0" on
// both (66 x 10 blew past the cap and stuck at the maximum).
//
// We store the RAW value multiplied by 10, so imdb fits in an integer without
// losing the decimal place; whoever draws divides again according to the
// provider.
//
// NOTED DIVERGENCE: the web rescales nothing — formatMdbListRating
// (metaDetailsScreen.js:732) prints the number as it came, so there TMDB shows
// as "70.0" beside an IMDb "6.2". Here TMDB becomes "70%", which is what the
// number actually is.
static int emDecimos(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 1000) n = 1000;
  return n;
}

// 1 when the source's rating is a PERCENTAGE; 0 when it is a 0 to 10 rating.
int extras_fonte_percentual(int fonte) {
  return fonte != EX_IMDB && fonte != EX_LETTERBOXD;
}

void extras_definir_chave(const char *chave) {
  if (!chave || !*chave) return;
  snprintf(mdbChave, sizeof mdbChave, "%s", chave);
  printf("[extras] mdblist: chave da conta\n");
  fflush(stdout);
}

int extras_mdblist_tem_chave(void) { return mdbChave[0] != 0; }

void extras_carregar(const char *dirArte) {
  char caminho[600];
  FILE *f;
  snprintf(dirArteEx, sizeof dirArteEx, "%s", dirArte ? dirArte : ".");
  snprintf(caminho, sizeof caminho, "%s/mdblist.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[extras] mdblist ausente\n"); fflush(stdout); return; }
  if (fgets(mdbChave, sizeof mdbChave, f)) {
    char *fim = mdbChave + strlen(mdbChave);
    while (fim > mdbChave && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
  }
  fclose(f);
  printf("[extras] mdblist %s\n", mdbChave[0] ? "ok" : "vazio"); fflush(stdout);
}

int extras_nota(int fonte) {
  // mdblist_show_* hides the source at READ time, not at fetch time: the card
  // disappears on the very first setting change, without waiting for the title
  // to be reopened.
  if (fonte < 0 || fonte >= EX_NFONTES) return 0;
  if (!ajustes_mdblist_fonte(fonte)) return 0;
  return notas[fonte];
}
const char *extras_fonte_marca(int fonte) {
  return (fonte >= 0 && fonte < EX_NFONTES) ? FONTE[fonte] : "";
}

const char *extras_caminho_marca(int fonte) {
  // ABSOLUTE. The texture cache calls IMG_Load with the path as it came, and the
  // app's working directory is not the art folder — with a relative
  // "marcas/x.png" the file simply wasn't found and the card came out without a
  // logo, with no error at all. The catalog already does it this way
  // (catalogo.c:79).
  static char cam[600];
  if (fonte < 0 || fonte >= EX_NFONTES) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArteEx, FONTE[fonte]);
  return cam;
}

// Path of a brand that is NOT a rating source — the Trakt wordmark, today. It
// exists for the same absolute-path reason as above: a relative path makes
// IMG_Load fail silently, and the drawing disappears with no error at all.
const char *extras_caminho_marca_nome(const char *nome) {
  static char cam[600];
  if (!nome || !nome[0]) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArteEx, nome);
  return cam;
}
// `nota` is Trakt's user_rating (0..10); 0 when the commenter didn't rate.
// The reference shows "10/10  17 curtidas" in the card's footer, and without the
// rating the footer had only the number of likes — half the information.
static struct { char user[40]; char texto[420]; int curtidas; int nota; } coment[EX_COMENT_MAX];

// EPISODE COMMENTS, the other side of the "Série | Episódio" selector that the
// reference puts above the cards. They are a DIFFERENT query
// (/shows/<id>/seasons/<t>/episodes/<e>/comments/likes), not a filter of the
// series' list: Trakt keeps the two separate, and an episode comment never
// appears in the series list.
//
// It comes on demand — only when the owner chooses "Episódio" —, because the
// cost is one trip per episode and most visits never switch tabs.
static struct { char user[40]; char texto[420]; int curtidas; int nota; } comentEp[EX_COMENT_MAX];
static int  nComentEp;
static int  epTempAtual, epNumAtual;    // which episode the list above belongs to
static int  epFioVivo;
static char epShow[24];
static int  epPedTemp, epPedNum;
static int  nComent;
static struct { char titulo[120], ano[8], imdb[16], poster[200]; } rel[EX_REL_MAX];
// Watched: one bit per episode, up to 40 episodes in 20 seasons. Fixed vector
// because the query happens in the DRAWING of each card, every frame — a list
// search there would cost more than the answer.
#define EX_VIS_T 20
#define EX_VIS_E 40
static unsigned char vistos[EX_VIS_T][EX_VIS_E];
static int progressoPronto, proximoT, proximoE;
// HOW MANY EPISODES HAVE AIRED AND HOW MANY WERE WATCHED, the two numbers at
// the TOP of the /progress/watched response. They are not derivable from the
// `vistos` matrix: it is [EX_VIS_T][EX_VIS_E] and a series larger than that
// falls out of it silently — and Trakt's "aired" already discounts an episode
// that hasn't aired yet, which is precisely the right denominator for a
// percentage.
static int epsExibidos, epsVistos;
static int  nRel;
static struct { int numero; int nEps; struct { int ep, nota; } eps[EX_EP_MAX]; }
            temps[EX_TEMP_MAX];
static int  nTemps;
static char colNome[80];
// Tech sheet and trailers: the same /movie/<id> trip as the collection.
static char fichaStatus[32], fichaPaises[160], fichaCert[12], fichaLanc[16];
// ORIGINAL LANGUAGE of the title, from TMDB's `original_language`. It comes in
// the SAME body of /movie/<id> and /tv/<id> that this file already downloads —
// no extra trip. Empty when TMDB doesn't answer, and empty is a state to
// handle, not an error: whoever reads falls back to the earlier behavior.
//
// Cinemeta does NOT have this field. Checked on 17/09 on tt0118799 (La vita e
// bella): it returns `country` = "Italy", which is the PRODUCTION country.
// Deducing language from country is wrong for every co-production and every
// multilingual country, so the deduction doesn't exist here.
static char fichaIdiomaOrig[8];
static int  fichaDur;
// THE SERIES' SCHEDULE — next episode and status, from the SAME /tv/<id> body.
// See agenda.h for why it isn't Trakt. The fields were always in this body; the
// old parse threw them away, as it threw away the movie's status and runtime
// before the tech sheet existed.
static char agStatus[32], agDataProx[16], agDataUlt[16], agNomeEp[120];
static int  agTemp, agEp;
static struct { char yt[16], nome[80], mini[80]; } trailer[EX_TRAILER_MAX];
static int  nTrailer;
// The hero needs a trailer before the person opens the detail page, but loading
// the whole `extras_pedir` at that point would make credits, sheet, related
// and images compete with the art. We keep a separate queue that queries only
// /videos. The thread is single; new requests replace the pending generation
// and an old response is discarded.
typedef struct { char yt[16]; } HeroTrailer;
static HeroTrailer heroTrailer[EX_TRAILER_MAX];
static int nHeroTrailer;
static char heroTrailerPedido[24];
static int heroTrailerSerie;
static long heroTrailerTmdb;
static unsigned long heroTrailerGer, heroTrailerExecutada;
static int heroTrailerVivo, heroTrailerFio;
static int heroTrailerTentativas;
static time_t heroTrailerTentativaEm;
static pthread_t heroTrailerThread;
static pthread_cond_t heroTrailerCv = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t heroTrailerTrava = PTHREAD_MUTEX_INITIALIZER;
// An empty may be a passing failure (timeout, 5xx, Wi-Fi waking up). The same
// title may try again after this interval; a valid result remains idempotent
// and doesn't repeat the trip.
#define HERO_TRAILER_RETRY_S 30
static struct { char titulo[120], ano[8]; long tmdb; } col[EX_COL_MAX];
static int  nCol;
// PRODUCTION COMPANIES AND NETWORKS, for the detail page's logo row. On the web
// they are two sections ("Production", "Network"); here they become a single
// list — the network comes first on series, as in the reference's
// renderCompanySections.
// `rede` decides the type of the TMDB source that the OK opens (NETWORK x
// COMPANY).
#define EX_EST_MAX 10
static struct { char nome[80], logo[220]; long tmdb; int rede; }
            estudio[EX_EST_MAX];
static int  nEstudio;
static long tmdbEmCurso;

static char idPedido[24], idEmCurso[24];
static int  serieEmCurso, seriePedido, fioVivo;
// TWO PERMANENT THREADS, ONE GENERATION PER REQUEST (19/09).
//
// Before, each opened title created a new thread that made 7 to 9 requests IN
// SERIES — Trakt (progress, ratings, sheet, comments, seasons, related) and
// TMDB (find, sheet with images and videos, collection) — and died. A new
// thread is a new libcurl handle (rede.c keeps one per thread), that is, a TLS
// handshake again with Trakt and with TMDB for every title: MEASURED on the
// C9, ~30 s between "basic meta on screen" and the ratings appearing. Now two
// threads stay alive for the whole session, one with the Trakt part and another
// with the TMDB part, running in PARALLEL with warm connections; the last one
// to finish a generation does the related ones (which depend on both) and
// publishes. A new request in the middle only raises the generation: the
// threads abandon what they were doing at the checkpoints (pedidoAindaAtual)
// and start over.
static pthread_cond_t cvTrabalho = PTHREAD_COND_INITIALIZER;
static int gerPedida, gerFeita[2], fiosProntos;
static void *lacoParte(void *arg);
static long tmdbPedido;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
// Season posters, see extras_poster_temporada.
#define EX_TPOSTER_MAX 64
static int tPosterNum[EX_TPOSTER_MAX], nTPoster;
static char tPoster[EX_TPOSTER_MAX][64];
static void *buscar(void *arg);

static int pedidoAindaAtual(const char *id) {
  int atual;
  pthread_mutex_lock(&trava);
  atual = !strcmp(id, idPedido);
  pthread_mutex_unlock(&trava);
  return atual;
}

// Trakt returns the rating as a fraction from 0 to 10 with decimals
// ("7.83521"); the rest of the app stores ratings as an integer 0..100, like
// the catalog's `nota` field.
static int para100(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 100) n = 100;
  return n;
}

// A comment may have line breaks and escaped quotes; the drawing is a running
// text box, so everything is swapped for a space. js_texto already resolves the
// quote escape and turns \\uXXXX into a space.
static void numaLinha(char *s) {
  for (; *s; s++) if (*s == '\n' || *s == '\r' || *s == '\t') *s = ' ';
}

// --- TMDB VIDEOS (trailers of the page and of the hero) ---------------------
//
// YouTube id: [A-Za-z0-9_-]{6,15}. It goes into the thumbnail URL and into
// window.open/luna-send; anything else is left out.
static int heroTrailerIdValido(const char *id) {
  size_t n, i;
  if (!id) return 0;
  n = strlen(id);
  if (n < 6 || n > 15) return 0;
  for (i = 0; i < n; i++)
    if (!((id[i] >= 'A' && id[i] <= 'Z') ||
          (id[i] >= 'a' && id[i] <= 'z') ||
          (id[i] >= '0' && id[i] <= '9') || id[i] == '_' || id[i] == '-')) return 0;
  return 1;
}

typedef struct { char yt[16], nome[80], pub[32]; int peso, ordem, serie; } VideoTmdb;

// VIDEO LANGUAGES. With `language=pt-BR` alone, TMDB returns in /videos ONLY
// the videos marked as Portuguese — and a series trailer is almost always in
// English or without a language (iso_639_1 null). That was the empty list of
// #123. `include_video_language` widens to the interface language, English and
// those without a language: "pt,en,null"; in English, "en,null".
static void idiomasDeVideo(const char *idioma, char *dst, size_t cap) {
  char iso[3] = "";
  if (idioma && ((idioma[0] | 32) >= 'a' && (idioma[0] | 32) <= 'z') &&
      ((idioma[1] | 32) >= 'a' && (idioma[1] | 32) <= 'z')) {
    iso[0] = (char)(idioma[0] | 32); iso[1] = (char)(idioma[1] | 32);
  }
  if (!iso[0] || !strcmp(iso, "en")) snprintf(dst, cap, "en,null");
  else snprintf(dst, cap, "%s,en,null", iso);
}

// URL of the /movie|tv/<id> sheet with the append that the toggles ask for.
// `videos` applies to both types: the series didn't ask for it (the trailers
// row didn't exist in its layout) and was left without a TMDB trailer — on the
// Samsung, where YouTube is the source that is left, without any trailer at
// all (#123).
static void urlFicha(char *dst, size_t cap, int serie, long idT,
                     const char *chave, const char *idioma,
                     int datas, int trailers, int mais) {
  char append[80] = "", langs[24] = "", extra[48] = "";
  if (!serie && datas) snprintf(append, sizeof append, "release_dates");
  if (trailers) {
    snprintf(append + strlen(append), sizeof append - strlen(append), "%svideos", append[0] ? "," : "");
    idiomasDeVideo(idioma, langs, sizeof langs);
    snprintf(extra, sizeof extra, "&include_video_language=%s", langs);
  }
  if (mais) snprintf(append + strlen(append), sizeof append - strlen(append), "%srecommendations", append[0] ? "," : "");
  snprintf(dst, cap, "%s/%s/%ld?api_key=%s&language=%s%s%s%s",
           "https://api.themoviedb.org/3", serie ? "tv" : "movie", idT,
           chave, idioma, append[0] ? "&append_to_response=" : "", append, extra);
}

// Standalone /videos: the hero's (season 0 = the work's) and the sheet's
// fallback to the most recent season (/tv/<id>/season/<n>/videos).
static void urlVideos(char *dst, size_t cap, int serie, long idT, int temp,
                      const char *chave, const char *idioma) {
  char langs[24], seg[24] = "";
  idiomasDeVideo(idioma, langs, sizeof langs);
  if (serie && temp > 0) snprintf(seg, sizeof seg, "/season/%d", temp);
  snprintf(dst, cap,
           "https://api.themoviedb.org/3/%s/%ld%s/videos?api_key=%s&language=%s"
           "&include_video_language=%s",
           serie ? "tv" : "movie", idT, seg, chave, idioma, langs);
}

// An episode promo is not the series' trailer ("Episode 4 Preview",
// "Episódio 3 | Prévia"). They are left out on series only.
static int nomeDeEpisodio(const char *nm) {
  static const char *const M[] = { "episode", "episodio", "episódio", NULL };
  char low[80];
  size_t i;
  int k;
  for (i = 0; nm[i] && i + 1 < sizeof low; i++)
    low[i] = (nm[i] >= 'A' && nm[i] <= 'Z') ? (char)(nm[i] | 32) : nm[i];
  low[i] = 0;
  for (k = 0; M[k]; k++) if (strstr(low, M[k])) return 1;
  return 0;
}

// Order: movie — the interface language first, then TMDB's order (the earlier
// behavior, when only the interface language came). Series — the NEWEST first:
// the most recent season's trailer is what is wanted in the hero and in
// autoplay; tie, interface language, then Trailer > Teaser. The type goes in
// each element, and not in a global: the hero's thread and the page's sort at
// the same time.
static int cmpVideo(const void *pa, const void *pb) {
  const VideoTmdb *a = pa, *b = pb;
  int c;
  if (a->serie && (c = strcmp(b->pub, a->pub)) != 0) return c;
  if (a->peso != b->peso) return b->peso - a->peso;
  return a->ordem - b->ordem;
}

// videos.results[] -> YouTube only, Trailer/Teaser only. `v` is the first
// element of results (js_array). Reads ALL of them before cutting at `max`: the
// series' sort needs to see the newest, which TMDB doesn't put first.
#define VIDEOS_LIDOS 40
static int parsearVideos(const char *v, int serie, const char *idioma,
                         VideoTmdb *saida, int max) {
  VideoTmdb todos[VIDEOS_LIDOS];
  char iso[3] = "";
  int n = 0, i;
  if (idioma && idioma[0] && idioma[1]) {
    iso[0] = (char)(idioma[0] | 32); iso[1] = (char)(idioma[1] | 32);
  }
  while (v && n < VIDEOS_LIDOS) {
    const char *vf = js_fim(v);
    char site[24] = "", tipo[24] = "", key[16] = "", nm[80] = "", lg[8] = "";
    js_texto(v, vf, "site", site, sizeof site);
    js_texto(v, vf, "type", tipo, sizeof tipo);
    js_texto(v, vf, "key",  key,  sizeof key);
    js_texto(v, vf, "name", nm,   sizeof nm);
    js_texto(v, vf, "iso_639_1", lg, sizeof lg);
    if (heroTrailerIdValido(key) && !strcmp(site, "YouTube") &&
        (!strcmp(tipo, "Trailer") || !strcmp(tipo, "Teaser")) &&
        !(serie && nomeDeEpisodio(nm))) {
      VideoTmdb *o = &todos[n];
      memset(o, 0, sizeof *o);
      snprintf(o->yt, sizeof o->yt, "%s", key);
      snprintf(o->nome, sizeof o->nome, "%s", nm[0] ? nm : "Trailer");
      js_texto(v, vf, "published_at", o->pub, sizeof o->pub);
      // weight: 2 interface language, +1 Trailer (series tiebreak).
      o->peso = (iso[0] && !strcmp(lg, iso) ? 2 : 0) +
                (serie && !strcmp(tipo, "Trailer") ? 1 : 0);
      o->ordem = n;
      o->serie = serie;
      n++;
    }
    v = js_prox(vf);
  }
  qsort(todos, (size_t)n, sizeof todos[0], cmpVideo);
  if (n > max) n = max;
  for (i = 0; i < n; i++) saida[i] = todos[i];
  return n;
}

// The trailers inside the sheet's body (append videos).
static int trailersDaFicha(const char *corpo, const char *fim, int serie,
                           const char *idioma, VideoTmdb *saida, int max) {
  const char *vid;
  if (!corpo) return 0;
  // `results` appears more than once in the body (release_dates, videos,
  // recommendations); search from the videos block.
  vid = strstr(corpo, "\"videos\"");
  if (!vid) return 0;
  return parsearVideos(js_array(vid, fim, "results"), serie, idioma, saida, max);
}

// Copies to the page's row (call with `trava`).
static void publicarTrailers(const VideoTmdb *vt, int nv) {
  int k;
  for (k = 0; k < nv && k < EX_TRAILER_MAX; k++) {
    snprintf(trailer[k].yt,   sizeof trailer[k].yt,   "%s", vt[k].yt);
    snprintf(trailer[k].nome, sizeof trailer[k].nome, "%s", vt[k].nome);
    snprintf(trailer[k].mini, sizeof trailer[k].mini,
             "https://img.youtube.com/vi/%s/hqdefault.jpg", vt[k].yt);
  }
  nTrailer = k;
}

#ifdef NUVIO_TRAILER_TEST
void extras_teste_url_ficha(char *dst, unsigned cap, int serie, long id,
                            const char *idioma, int trailers) {
  urlFicha(dst, cap, serie, id, "K", idioma, 1, trailers, 1);
}
int extras_teste_trailers_ficha(const char *corpo, int serie, const char *idioma,
                                char yt[][16], int max) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (max > EX_TRAILER_MAX) max = EX_TRAILER_MAX;
  n = trailersDaFicha(corpo, corpo ? corpo + strlen(corpo) : NULL, serie, idioma, v, max);
  for (i = 0; i < n; i++) snprintf(yt[i], 16, "%s", v[i].yt);
  return n;
}
#endif

// `parte` 0 = Trakt, 1 = TMDB/MDBList, 2 = both in series (no thread). The
// related ones and the final publication stay with whoever finishes last
// (relacionadosEPublicar), because they depend on both parts.
static void relacionadosEPublicar(const char *id, int serie, int temTrakt);
static void *buscar(void *arg) {
  const char *cab[4];
  char aut[200], chave[140], url[200], id[24];
  const char *tipo;
  char *corpo;
  int serie;
  long tmdbId;
  int parte = (int)(intptr_t)arg;

  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", idEmCurso);
  serie = serieEmCurso;
  tmdbId = tmdbEmCurso;
  tipo = serie ? "shows" : "movies";
  pthread_mutex_unlock(&trava);

  // TRAKT IS OPTIONAL. The blocks that depend on it (watched, Trakt rating,
  // comments, per-episode ratings, leftover related) run only when there is a
  // session; the TMDB sheet, MDBList and the recommendations don't need it.
  // Before this, an unlinked Trakt killed the whole thread — and with it died
  // the TMDB related ones, which don't query Trakt at all.
  int temTrakt = trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave);
  // HEADERS WITHOUT AN ACCOUNT, for the only block here that doesn't need one.
  // MEASURED on 16/09/2026: `seasons?extended=episodes,full` answers 200 with
  // `trakt-api-key` alone — the token was never needed there, and it was only
  // because it was tied to trakt_cabecalhos() that whoever hadn't linked Trakt
  // was left without ANY per-episode rating (the "Avaliações" tab fell back to
  // the movie's cards) and without the audience charts, which read the same
  // list.
  // They are their OWN vectors and not a patch on `cab`: `cab` holds for the
  // rest of the function, which still demands a real token.
  const char *cabPub[3];
  char chavePub[140];
  int temChave = trakt_cabecalhos_publicos(cabPub, chavePub, sizeof chavePub);

  // WHAT WAS ALREADY WATCHED COMES FIRST.
  //
  // It was LAST, after ratings, comments and a
  // `seasons?extended=episodes,full` that brings the whole series — four trips
  // before the watched mark showed on the episode card. And it is the most
  // visible data on the screen and what decides the primary button's label
  // ("Retomar"/"Próximo"), so it was exactly the last to arrive and the first
  // one the owner notices missing.
  // --- already watched episodes (series only) ---
  if (parte != 1 && serie && temTrakt) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/progress/watched", id);
    corpo = rede_baixar_com(url, 20, cab);
    if (corpo) {
      unsigned char novo[EX_VIS_T][EX_VIS_E];
      const char *p = js_array(corpo, NULL, "seasons");
      // THE TWO COUNTERS COME FROM THE HEADER, before the array — and it has to be
      // before, REALLY: "completed" reappears as a BOOLEAN in each episode, and
      // searching the whole body would find the first episode's instead of the
      // total. js_num over the slice that ends where the array begins solves it.
      int exib = 0, vist = 0;
      { const char *cab = strstr(corpo, "\"seasons\"");
        const char *fimCab = cab ? cab : corpo + strlen(corpo);
        exib = (int)js_num(corpo, fimCab, "aired", 0.0);
        vist = (int)js_num(corpo, fimCab, "completed", 0.0); }
      memset(novo, 0, sizeof novo);
      while (p) {
        const char *f = js_fim(p);
        int t = (int)js_num(p, f, "number", -1.0);
        // THE MATRIX'S CAP MUST NOT PRUNE THE MAP. This `if` was
        // `t >= 0 && t < EX_VIS_T` and wrapped the whole loop: a series with 21
        // seasons silently lost the 21st. The [20][40] matrix remains limited —
        // it is a fixed vector —, but vistoep stores by key and has no reason to
        // inherit its limit.
        if (t >= 0) {
          const char *q = js_array(p, f, "episodes");
          while (q) {
            const char *qf = js_fim(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            // "completed" is a boolean; js_num doesn't read true/false, so the reading
            // is by text — that is how the first version marked everything as
            // not watched with no error at all.
            const char *c = strstr(q, "\"completed\"");
            int visto = 0;
            if (c && c < qf) { const char *v = c + 12;
                               while (*v == ' ' || *v == ':') v++;
                               visto = (*v == 't'); }
            if (visto && t < EX_VIS_T && en > 0 && en < EX_VIS_E) novo[t][en] = 1;
            // THE UNCAPPED MAP receives the whole episode, watched or not. The matrix
            // above only stores the "yes" and doesn't distinguish "didn't watch"
            // from "don't know"; vistoep does, and the batch-marking actions rely on
            // that. The matrix stays because extras_ep_visto has a caller in the
            // drawing, and swapping both in the same step would be too much.
            if (en > 0) vistoep_definir(id, t, en, visto);
            q = js_prox(qf);
          }
        }
        p = js_prox(f);
      }
      // ONE LINE, and it exists because silence can't be diagnosed. This is the
      // only point that fills the map of watched episodes; without the log, "the
      // mark doesn't show in the list" doesn't distinguish an empty response from
      // a wrong parser from a blown cap. It was exactly that doubt that cost three
      // deploys on the day the map was born.
      printf("[vistoep] %s: %d episodios no mapa (%d vistos)\n",
             id, vistoep_conhecido(id) ? vistoep_n() : 0, vistoep_contar(id));
      fflush(stdout);
      int pt = 0, pe = 0;
      const char *prox = strstr(corpo, "\"next_episode\"");
      if (prox && (prox = strchr(prox, ':'))) {
        prox++;
        while (*prox == ' ' || *prox == '\n' || *prox == '\r' || *prox == '\t') prox++;
        if (*prox == '{') {
          const char *fim = js_fim(prox);
          pt = (int)js_num(prox, fim, "season", 0);
          pe = (int)js_num(prox, fim, "number", 0);
        }
      }
      int valido = strstr(corpo, "\"seasons\"") != NULL;
      free(corpo);
      pthread_mutex_lock(&trava);
      if (!strcmp(id, idPedido) && valido) {
        memcpy(vistos, novo, sizeof vistos);
        proximoT = pt; proximoE = pe; progressoPronto = 1;
        epsExibidos = exib; epsVistos = vist;
      }
      pthread_mutex_unlock(&trava);
    }
  }

  // The user already opened another title. Don't spend several optional trips on
  // a screen that no longer exists; hand the thread to the pending request.
  if (!pedidoAindaAtual(id)) return NULL;

  // --- nota ---
  if (parte != 1 && temTrakt) {
  snprintf(url, sizeof url, "https://api.trakt.tv/%s/%s/ratings", tipo, id);
  corpo = rede_baixar_com(url, 12, cab);
  if (corpo) {
    int n = para100(js_num(corpo, NULL, "rating", 0.0));
    int v = (int)js_num(corpo, NULL, "votes", 0.0);
    free(corpo);
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido)) {
      notaTrakt = n; votosTrakt = v;
      // Without an mdbList key this is the ONLY Trakt rating we'll have; with a
      // key, the next step overwrites it with the one mdbList returns, which is
      // the same source the web shows.
      // notaTrakt is in 0..100 (Trakt's api returns 0..10). In the vector the
      // scale is "raw x 10" and the trakt source is a percentage, so 6.7 -> 67%
      // -> 670. Without this conversion the card showed 6.7% when there was no
      // mdbList.
      if (!notas[EX_TRAKT]) notas[EX_TRAKT] = n * 10;
    }
    pthread_mutex_unlock(&trava);
  }
  }

  // --- series status (Trakt; TMDB already brought its own in the sheet) ---
  if (parte != 1 && serie && temTrakt && pedidoAindaAtual(id)) {
    snprintf(url,sizeof url,"https://api.trakt.tv/shows/%s?extended=full",id);
    corpo=rede_baixar_com(url,8,cab);
    if(corpo) {
      char estado[32]="";
      js_texto(corpo,NULL,"status",estado,sizeof estado);
      free(corpo);
      pthread_mutex_lock(&trava);
      if(!strcmp(id,idPedido)) snprintf(fichaStatus,sizeof fichaStatus,"%s",estado);
      pthread_mutex_unlock(&trava);
    }
  }

  //
  // One POST per provider, as the web does (fetchProviderRating): the api
  // accepts "ids" in batch but only one provider per call. They are seven short
  // calls; the thread is already its own, so it doesn't get in the way of the
  // drawing.
  // mdblist_enabled cuts the QUERY — the ratings the app has on its own (Trakt
  // direct, the catalog's IMDb) don't depend on this key.
  if (parte != 0 && mdbChave[0] && ajustes_mdblist_ligado()) {
    const char *cabJ[3];
    char kj[64];
    char corpoPost[80];
    int k;
    snprintf(kj, sizeof kj, "content-type: application/json");
    cabJ[0] = kj; cabJ[1] = NULL; cabJ[2] = NULL;
    snprintf(corpoPost, sizeof corpoPost,
             "{\"ids\":[\"%s\"],\"provider\":\"imdb\"}", id);
    for (k = 0; k < EX_NFONTES; k++) {
      char u[300], *rp;
      snprintf(u, sizeof u, "https://api.mdblist.com/rating/%s/%s?apikey=%s",
               serie ? "show" : "movie", FONTE[k], mdbChave);
      rp = rede_postar(u, 12, cabJ, corpoPost);
      if (!rp) continue;
      { double v = js_num(rp, NULL, "rating", -1.0);
        free(rp);
        if (v >= 0.0) {
          int c = emDecimos(v);
          pthread_mutex_lock(&trava);
          if (!strcmp(id, idPedido)) notas[k] = c;
          pthread_mutex_unlock(&trava);
        } }
    }
  }

  // --- comentarios, os mais curtidos primeiro ---
  if (parte != 1 && temTrakt) {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/comments/likes?limit=%d", tipo, id,
           EX_COMENT_MAX);
  corpo = rede_baixar_com(url, 12, cab);
  if (corpo) {
    struct { char u[40]; char t[420]; int c; int nota; } achado[EX_COMENT_MAX];
    int n = 0;
    // p+1 and not js_prox: js_prox receives the END of the previous element, and
    // here there is no previous one yet. With js_prox the first item was skipped
    // and, in a three-item response, garbage was left over — both lists came
    // out empty.
    const char *p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_COMENT_MAX) {
      const char *f = js_fim(p);
      achado[n].u[0] = achado[n].t[0] = 0;
      js_texto(p, f, "comment", achado[n].t, sizeof achado[n].t);
      // "username" is inside the `user` object; js_texto scans the whole range and
      // the only occurrence of that key in the item is this one.
      js_texto(p, f, "username", achado[n].u, sizeof achado[n].u);
      achado[n].c = (int)js_num(p, f, "likes", 0.0);
      achado[n].nota = (int)js_num(p, f, "user_rating", 0.0);
      numaLinha(achado[n].t);
      if (achado[n].t[0]) n++;
      p = js_prox(f);
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido)) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(coment[k].user, sizeof coment[k].user, "%s", achado[k].u);
        snprintf(coment[k].texto, sizeof coment[k].texto, "%s", achado[k].t);
        coment[k].curtidas = achado[k].c;
        coment[k].nota = achado[k].nota;
      }
      nComent = n;
    }
    pthread_mutex_unlock(&trava);
  }
  }

  // --- per-episode ratings, series only ---
  // WITHOUT AN ACCOUNT TOO. See the cabPub note up above: the application's key
  // is enough for this call, so the condition is "there is some credential",
  // and not "there is a token". With a token the header is still the complete
  // one — there is no reason to ask anonymously for someone who is logged in.
  if (parte != 1 && serie && (temTrakt || temChave)) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/seasons?extended=episodes,full", id);
    corpo = rede_baixar_com(url, 20, temTrakt ? cab : cabPub);
    if (corpo) {
      int nt = 0;
      const char *p = strchr(corpo, '[');
      p = p ? p + 1 : NULL;
      while (p && nt < EX_TEMP_MAX) {
        const char *f = js_fim(p);
        int num = (int)js_num(p, f, "number", -1.0);
        // Season 0 is "specials"; the web filters `value > 0`.
        if (num > 0) {
          const char *q = js_array(p, f, "episodes");
          int ne = 0;
          while (q && ne < EX_EP_MAX) {
            const char *qf = js_fim(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            double r = js_num(q, qf, "rating", 0.0);
            if (en > 0) {
              temps[nt].eps[ne].ep = en;
              temps[nt].eps[ne].nota = (int)(r * 10.0 + 0.5);
              ne++;
            }
            q = js_prox(qf);
          }
          if (ne > 0) { temps[nt].numero = num; temps[nt].nEps = ne; nt++; }
        }
        p = js_prox(f);
      }
      free(corpo);
      pthread_mutex_lock(&trava);
      if (!strcmp(id, idPedido)) nTemps = nt;
      pthread_mutex_unlock(&trava);
    }
  }

  // --- TMDB: sheet, trailers, companies, recommendations (movie AND series) ---
  //
  // Before, only the movie came in here — the series was left without the
  // network logos, without TMDB's "Mais como este" and without anything from the
  // append. What changes per type: the endpoint (movie x tv), the /find
  // (movie_results x tv_results) and the append's extras (release_dates only
  // exists on movies; on series the rating is content_ratings, and there is no
  // place to show it yet — Detalhes is movie-only).
  if (parte != 0) {
    const char *chave = desc_chave_tmdb();
    long idCol = 0, idT = tmdbId;
    char nome[80] = "";
    int tNums[EX_TEMP_MAX], nTNum = 0;
    int ultTemp = 0;   // > 0: trailer fallback to this season
    // The TMDB id only stays in the catalog AFTER the cast enrichment; on the
    // FIRST opening of a title it is still 0, and the tab wouldn't show up
    // precisely on the visit when the owner is looking. /find resolves it on the
    // spot.
    if (chave[0] && idT <= 0) {
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", id, chave);
      corpo = rede_baixar(url, 15);
      if (corpo) {
        const char *v = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
        if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
        free(corpo);
      }
    }
    // Don't fetch when NOTHING is on that comes out of this trip: saves the
    // request when the owner turned off sheet, trailers, companies and
    // recommendations all at once — each one's toggle already says it isn't
    // worth going.
    // THE SERIES NOW ALWAYS ASKS, and the movie stays under the toggles.
    //
    // This body brings `status`, `next_episode_to_air` and `last_episode_to_air`,
    // which are the series' SCHEDULE — base information of the page, of the same
    // standing as status and runtime on the movie, and not an optional extra.
    // Tying it to "Produtoras"/"Redes"/"Mais como este"/"Episodios" would make
    // the premiere date vanish because of a toggle that talks about something
    // else.
    //
    // WHAT THIS COSTS, stated in full: in the default configuration, NOTHING —
    // the four toggles come on and the request already happened. For whoever
    // turned off all four, it is one GET /tv/<id> per opened series that didn't
    // exist before.
    if (chave[0] && idT > 0 &&
        (serie ||
         (ajustes_tmdb_ficha() || ajustes_tmdb_datas() ||
          ajustes_tmdb_trailers() || ajustes_tmdb_col() ||
          ajustes_tmdb_prod()))) {
      // `append_to_response` makes TMDB return extras INSIDE this same
      // body. The set follows the account toggles: release_dates answers to
      // tmdb_use_release_dates, videos to tmdb_use_trailers, recommendations to
      // tmdb_use_more_like_this. The body always carries status, runtime and the
      // producers/networks — reading them costs no extra trip.
      urlFicha(url, sizeof url, serie, idT, chave, desc_tmdb_idioma(),
               ajustes_tmdb_datas(), ajustes_tmdb_trailers(), ajustes_tmdb_mais());
      corpo = rede_baixar(url, 15);
      if (corpo) {
        // The sheet below writes several global fields. Hold the same lock
        // used by extras_pedir so that a title switch does not clear the
        // fields in the middle of the parse and then receive half of the old sheet.
        pthread_mutex_lock(&trava);
        if (strcmp(id, idPedido)) {
          pthread_mutex_unlock(&trava);
          free(corpo);
          return NULL;
        }
        const char *fimC = corpo + strlen(corpo);
        // One line, in the body that is already at hand. See the note on
        // fichaIdiomaOrig.
        js_texto(corpo, fimC, "original_language",
                 fichaIdiomaOrig, sizeof fichaIdiomaOrig);
        // --- SERIES SCHEDULE (no extra trips) -----------------------------
        //
        // `status`, `next_episode_to_air` and `last_episode_to_air` were already
        // in this body and were being discarded. They are the three fields the
        // title screen and the calendar need to say WHEN the next episode
        // airs — or to say the series has ended, instead of inventing a
        // date. See agenda.h.
        //
        // `null` is a legitimate value for both blocks: an ended series has no
        // next episode. The guard compares the position of the "null" with that of
        // the first key; without it, the search for '{' would jump to the next
        // object in the body and the ended series would inherit the date of something else.
        if (serie) {
          const char *b = strstr(corpo, "\"next_episode_to_air\"");
          agTemp = agEp = 0;
          agDataProx[0] = agNomeEp[0] = agDataUlt[0] = 0;
          js_texto(corpo, fimC, "status", agStatus, sizeof agStatus);
          if (b) {
            const char *o = strchr(b, '{');
            const char *nulo = strstr(b, "null");
            if (o && (!nulo || nulo > o)) {
              const char *of = js_fim(o);
              agTemp = (int)js_num(o, of, "season_number", 0.0);
              agEp   = (int)js_num(o, of, "episode_number", 0.0);
              js_texto(o, of, "air_date", agDataProx, sizeof agDataProx);
              js_texto(o, of, "name", agNomeEp, sizeof agNomeEp);
            }
          }
          b = strstr(corpo, "\"last_episode_to_air\"");
          if (b) {
            const char *o = strchr(b, '{');
            const char *nulo = strstr(b, "null");
            if (o && (!nulo || nulo > o))
              js_texto(o, js_fim(o), "air_date", agDataUlt, sizeof agDataUlt);
          }
        }
        if (!serie) {
          const char *b = strstr(corpo, "\"belongs_to_collection\"");
          if (b) {
            const char *o = strchr(b, '{');
            if (o) { const char *of = js_fim(o);
                     idCol = (long)js_num(o, of, "id", 0.0);
                     js_texto(o, of, "name", nome, sizeof nome); }
          }
        }

        // --- technical sheet (movies only: a series has no Details section) ---
        if (!serie && ajustes_tmdb_ficha()) {
        js_texto(corpo, fimC, "status", fichaStatus, sizeof fichaStatus);
        js_texto(corpo, fimC, "release_date", fichaLanc, sizeof fichaLanc);
        fichaDur = (int)js_num(corpo, fimC, "runtime", 0.0);

        // production_countries is an array of objects; joins the names with
        // a comma, as the reference shows ("United States of America,
        // Canada"). Stops appending when the field fills up, instead of cutting
        // a name in half.
        { const char *p2 = js_array(corpo, fimC, "production_countries");
          fichaPaises[0] = 0;
          while (p2) {
            char pn[80] = "";
            const char *pf = js_fim(p2);
            js_texto(p2, pf, "name", pn, sizeof pn);
            if (pn[0]) {
              size_t usado = strlen(fichaPaises);
              size_t cabe  = sizeof fichaPaises - usado;
              size_t quer  = strlen(pn) + (usado ? 2 : 0) + 1;
              if (quer > cabe) break;
              snprintf(fichaPaises + usado, cabe, "%s%s", usado ? ", " : "", pn);
            }
            p2 = js_prox(pf);
          } }
        }

        // Age rating: release_dates.results[] has one block per country,
        // and each block has release_dates[] with `certification`. We prefer BR;
        // failing that, US; failing both, the first non-empty one that shows up.
        // Many countries carry the key with an EMPTY string, and accepting the first
        // occurrence without looking at the content filled the badge with nothing.
        if (!serie && ajustes_tmdb_datas())
        { const char *res = js_array(corpo, fimC, "results");
          char br[12] = "", us[12] = "", qq[12] = "";
          while (res) {
            const char *rf = js_fim(res);
            char pais[8] = "", c[12] = "";
            js_texto(res, rf, "iso_3166_1", pais, sizeof pais);
            { const char *d = js_array(res, rf, "release_dates");
              while (d && !c[0]) {
                const char *df = js_fim(d);
                js_texto(d, df, "certification", c, sizeof c);
                d = js_prox(df);
              } }
            if (c[0]) {
              if      (!strcmp(pais, "BR")) snprintf(br, sizeof br, "%s", c);
              else if (!strcmp(pais, "US")) snprintf(us, sizeof us, "%s", c);
              else if (!qq[0])              snprintf(qq, sizeof qq, "%s", c);
            }
            res = js_prox(rf);
          }
          snprintf(fichaCert, sizeof fichaCert, "%s",
                   br[0] ? br : us[0] ? us : qq); }

        // Trailers: videos.results[] (trailersDaFicha).
        if (ajustes_tmdb_trailers())
        { VideoTmdb vt[EX_TRAILER_MAX];
          int nv = trailersDaFicha(corpo, fimC, serie, desc_tmdb_idioma(),
                                      vt, EX_TRAILER_MAX);
          publicarTrailers(vt, nv);
          // Series with no video on the title: the fallback below tries the most
          // recent season. `seasons` comes in the same body; season 0 is Specials.
          if (serie && !nv) {
            const char *p2 = js_array(corpo, fimC, "seasons");
            while (p2) {
              const char *pf = js_fim(p2);
              int sn = (int)js_num(p2, pf, "season_number", -1.0);
              if (sn > ultTemp) ultTemp = sn;
              p2 = js_prox(pf);
            }
          } }

        // PRODUCERS AND NETWORKS — the row of logos on the detail page. On the web
        // (renderCompanySections) there are two sections, network first for a series;
        // here there is a single list, same order. The toggle separates the two: turning off
        // "Produtoras" (Producers) does not drop the series' networks.
        { int ne = 0, passo;
          static const char *CAMPO[2] = { "production_companies", "networks" };
          // Series: networks first, like the web; movie: producers only (/movie
          // has no networks field).
          for (passo = 0; passo < 2; passo++) {
            int rede = (passo == 1);
            const char *p2;
            if (!serie && rede) break;
            if (rede && !ajustes_tmdb_redes()) continue;
            if (!rede && !ajustes_tmdb_prod()) continue;
            p2 = js_array(corpo, fimC, CAMPO[passo]);
            while (p2 && ne < EX_EST_MAX) {
              const char *pf = js_fim(p2);
              char nm[80] = "", lg[220] = "", lp[160] = "";
              long tid;
              js_texto(p2, pf, "name", nm, sizeof nm);
              tid = (long)js_num(p2, pf, "id", 0.0);
              // logo_path is usually .svg — the package's SDL_image cannot decode it.
              // Keep it only when it is raster (png/jpg); the card falls back to the name.
              if (js_texto(p2, pf, "logo_path", lp, sizeof lp) &&
                  lp[0] == '/' && !strstr(lp, ".svg"))
                snprintf(lg, sizeof lg,
                         "https://image.tmdb.org/t/p/w185%s", lp);
              if (nm[0] || tid > 0) {
                snprintf(estudio[ne].nome, sizeof estudio[ne].nome, "%s", nm);
                snprintf(estudio[ne].logo, sizeof estudio[ne].logo, "%s", lg);
                estudio[ne].tmdb = tid;
                estudio[ne].rede = rede;
                ne++;
              }
              p2 = js_prox(pf);
            }
          }
          nEstudio = ne; }

        // TMDB's "MORE LIKE THIS" — recommendations.results[]. Fills rel[]
        // with the TMDB id (no imdb yet); the detail page opens by the prefix
        // "tmdb:", as the actor credit already does. Trakt remains the
        // answer when this append fails or comes back empty — see the guard
        // `!nRel` in the related-titles query right below.
        if (ajustes_tmdb_mais()) {
          const char *rec = strstr(corpo, "\"recommendations\"");
          const char *p2 = rec ? js_array(rec, fimC, "results") : NULL;
          int nr = 0;
          while (p2 && nr < EX_REL_MAX) {
            const char *pf = js_fim(p2);
            char t[120] = "", dt[16] = "", pp[200] = "";
            long tid;
            js_texto(p2, pf, serie ? "name" : "title", t, sizeof t);
            js_texto(p2, pf, serie ? "first_air_date" : "release_date",
                     dt, sizeof dt);
            if (js_texto(p2, pf, "poster_path", pp, sizeof pp) && pp[0] == '/') {
              char url2[230];
              snprintf(url2, sizeof url2,
                       "https://image.tmdb.org/t/p/w342%s", pp);
              snprintf(pp, sizeof pp, "%s", url2);
            } else pp[0] = 0;
            tid = (long)js_num(p2, pf, "id", 0.0);
            if (t[0] && tid > 0) {
              snprintf(rel[nr].titulo, sizeof rel[nr].titulo, "%s", t);
              if (strlen(dt) >= 4) { memcpy(rel[nr].ano, dt, 4); rel[nr].ano[4] = 0; }
              else rel[nr].ano[0] = 0;
              // The "tmdb:" marker is what detail.c checks on OK — the item has
              // no imdb until the title is opened.
              snprintf(rel[nr].imdb, sizeof rel[nr].imdb, "tmdb:%ld", tid);
              snprintf(rel[nr].poster, sizeof rel[nr].poster, "%s", pp);
              nr++;
            }
            p2 = js_prox(pf);
          }
          nRel = nr;
        }

        if (serie)
        { const char *p2 = js_array(corpo, fimC, "seasons");
          nTPoster = 0;
          while (p2 && nTPoster < EX_TPOSTER_MAX) {
            const char *pf = js_fim(p2);
            char pp[64] = "";
            int sn = (int)js_num(p2, pf, "season_number", -1.0);
            if (sn >= 0 && js_texto(p2, pf, "poster_path", pp, sizeof pp) &&
                pp[0] == '/') {
              tPosterNum[nTPoster] = sn;
              snprintf(tPoster[nTPoster], sizeof tPoster[nTPoster], "%s", pp);
              nTPoster++;
            }
            p2 = js_prox(pf);
          } }

        // Declared seasons — the list of numbers that the episode enrichment
        // (below, outside the body) will request one by one.
        if (serie && ajustes_tmdb_eps())
        { const char *p2 = js_array(corpo, fimC, "seasons");
          while (p2 && nTNum < EX_TEMP_MAX) {
            const char *pf = js_fim(p2);
            int sn = (int)js_num(p2, pf, "season_number", -1.0);
            if (sn > 0) tNums[nTNum++] = sn;
            p2 = js_prox(pf);
          } }

        pthread_mutex_unlock(&trava);
        free(corpo);
        // OUTSIDE THE LOCK on purpose: agenda_registrar writes to disk and has
        // its own lock. Holding this module's lock during a file write
        // would make drawing wait for the disk on the main thread.
        if (serie && (agStatus[0] || agDataProx[0]))
          agenda_registrar(id, NULL, NULL, agStatus, agTemp, agEp, agNomeEp,
                           agDataProx, agDataUlt);
        // TRAILER OF THE MOST RECENT SEASON, when the title has none
        // (#123). One extra GET only in that case; the season trailer belongs to the
        // series, not to an episode.
        if (ultTemp > 0 && pedidoAindaAtual(id)) {
          char *cs;
          urlVideos(url, sizeof url, 1, idT, ultTemp, chave, desc_tmdb_idioma());
          cs = rede_baixar(url, 15);
          if (cs) {
            VideoTmdb vt[EX_TRAILER_MAX];
            int nv = parsearVideos(js_array(cs, NULL, "results"), 1,
                                      desc_tmdb_idioma(), vt, EX_TRAILER_MAX);
            pthread_mutex_lock(&trava);
            if (!strcmp(id, idPedido) && !nTrailer) {
              publicarTrailers(vt, nv);
            }
            pthread_mutex_unlock(&trava);
            free(cs);
          }
        }
      }
    }

    // TMDB EPISODE RATINGS — one request per season, like the web's
    // fetchEpisodeEnrichment. The votes go into temps[], filling in what
    // Trakt lacks (rating 0 or missing episode); the per-episode ratings row
    // does not need to know where they came from.
    if (serie && ajustes_tmdb_eps() && idT > 0) {
      int sn[EX_TEMP_MAX], nsn = 0, t2;
      // Union of the seasons Trakt already gave with those TMDB declared.
      for (t2 = 0; t2 < nTemps && nsn < EX_TEMP_MAX; t2++)
        sn[nsn++] = temps[t2].numero;
      for (t2 = 0; t2 < nTNum && nsn < EX_TEMP_MAX; t2++) {
        int k, tem = 0;
        for (k = 0; k < nsn; k++) if (sn[k] == tNums[t2]) tem = 1;
        if (!tem) sn[nsn++] = tNums[t2];
      }
      for (t2 = 0; t2 < nsn; t2++) {
        // A season Trakt already gave COMPLETE (all episodes with a rating)
        // does not need a trip to TMDB — it was the longest tail of the chain:
        // a 12-season series made 12 GETs to fill no gap at all.
        { int t3, completa = 0, e3;
          pthread_mutex_lock(&trava);
          for (t3 = 0; t3 < nTemps; t3++)
            if (temps[t3].numero == sn[t2]) break;
          if (t3 < nTemps && temps[t3].nEps > 0) {
            completa = 1;
            for (e3 = 0; e3 < temps[t3].nEps; e3++)
              if (!temps[t3].eps[e3].nota) { completa = 0; break; }
          }
          pthread_mutex_unlock(&trava);
          if (completa) continue; }
        snprintf(url, sizeof url,
                 "%s/tv/%ld/season/%d?api_key=%s&language=%s",
                 "https://api.themoviedb.org/3", idT, sn[t2], chave,
                 desc_tmdb_idioma());
        corpo = rede_baixar(url, 15);
        if (!corpo) continue;
        { struct { int ep, nota; } eps[EX_EP_MAX];
          int ne = 0;
          const char *p2 = js_array(corpo, NULL, "episodes");
          while (p2 && ne < EX_EP_MAX) {
            const char *pf = js_fim(p2);
            int en = (int)js_num(p2, pf, "episode_number", -1.0);
            double r = js_num(p2, pf, "vote_average", 0.0);
            if (en > 0 && r > 0.0) {
              eps[ne].ep = en;
              eps[ne].nota = (int)(r * 10.0 + 0.5);
              ne++;
            }
            p2 = js_prox(pf);
          }
          free(corpo);
          if (!ne) continue;
          pthread_mutex_lock(&trava);
          if (!strcmp(id, idPedido)) {
            int t3;
            for (t3 = 0; t3 < nTemps; t3++)
              if (temps[t3].numero == sn[t2]) break;
            if (t3 == nTemps && nTemps < EX_TEMP_MAX) {
              temps[t3].numero = sn[t2];
              temps[t3].nEps = 0;
              nTemps++;
            }
            if (t3 < nTemps) {
              int e2;
              for (e2 = 0; e2 < ne; e2++) {
                int k;
                for (k = 0; k < temps[t3].nEps; k++)
                  if (temps[t3].eps[k].ep == eps[e2].ep) break;
                if (k < temps[t3].nEps) {
                  // A Trakt rating of 0 gets TMDB's; a real rating
                  // stays — Trakt's reflects the community the app already uses.
                  if (!temps[t3].eps[k].nota)
                    temps[t3].eps[k].nota = eps[e2].nota;
                } else if (temps[t3].nEps < EX_EP_MAX) {
                  temps[t3].eps[k].ep = eps[e2].ep;
                  temps[t3].eps[k].nota = eps[e2].nota;
                  temps[t3].nEps++;
                }
              }
            }
          }
          pthread_mutex_unlock(&trava);
        }
      }
    }
    if (!serie && ajustes_tmdb_col() && idCol > 0) {
      snprintf(url, sizeof url, "%s/collection/%ld?api_key=%s&language=%s",
               "https://api.themoviedb.org/3", idCol, chave, desc_tmdb_idioma());
      corpo = rede_baixar(url, 15);
      if (corpo) {
        struct { char t[120], a[8]; long id; } ach[EX_COL_MAX];
        int nc = 0;
        const char *p = js_array(corpo, NULL, "parts");
        while (p && nc < EX_COL_MAX) {
          const char *f = js_fim(p);
          char data[16] = "";
          ach[nc].t[0] = ach[nc].a[0] = 0;
          js_texto(p, f, "title", ach[nc].t, sizeof ach[nc].t);
          js_texto(p, f, "release_date", data, sizeof data);
          if (strlen(data) >= 4) { memcpy(ach[nc].a, data, 4); ach[nc].a[4] = 0; }
          ach[nc].id = (long)js_num(p, f, "id", 0.0);
          if (ach[nc].t[0] && ach[nc].id > 0) nc++;
          p = js_prox(f);
        }
        free(corpo);
        pthread_mutex_lock(&trava);
        if (!strcmp(id, idPedido)) {
          int k;
          snprintf(colNome, sizeof colNome, "%s", nome);
          for (k = 0; k < nc; k++) {
            snprintf(col[k].titulo, sizeof col[k].titulo, "%s", ach[k].t);
            snprintf(col[k].ano, sizeof col[k].ano, "%s", ach[k].a);
            col[k].tmdb = ach[k].id;
          }
          nCol = nc;
        }
        pthread_mutex_unlock(&trava);
      }
    }
  }

  marco(parte == 0 ? "extras: parte trakt pronta" : parte == 1 ? "extras: parte tmdb pronta" : "extras: partes prontas");
  // The two parts in series (no threads): the related titles come right here.
  if (parte == 2) relacionadosEPublicar(id, serie, temTrakt);
  return NULL;
}

static void relacionadosEPublicar(const char *id, int serie, int temTrakt) {
  const char *cab[4];
  char aut[200], chave[140], url[200];
  const char *tipo = serie ? "shows" : "movies";
  char *corpo;
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) temTrakt = 0;
  // Related titles are optional and may cost one more trip. If the user
  // has already opened another title, don't even start.
  if (!pedidoAindaAtual(id)) return;

  // --- related ---
  // "More like this": when TMDB has already filled rel[] through the
  // recommendations append (tmdb_use_more_like_this), Trakt is not queried —
  // the web makes the same choice (TMDB first, Trakt as the leftover).
  // When the append failed or came back empty, Trakt answers as usual.
  if (nRel == 0 && temTrakt)
  {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/related?limit=%d&extended=images",
           tipo, id, EX_REL_MAX);
  corpo = rede_baixar_com(url, 15, cab);
  if (corpo) {
    struct { char t[120], a[8], i[16], po[200]; } achado[EX_REL_MAX];
    int n = 0;
    // p+1 and not js_prox: js_prox takes the END of the previous element, and here
    // there is no previous one yet. With js_prox the first item was skipped and, in a
    // three-item response, garbage was left over — both lists came back empty.
    const char *p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_REL_MAX) {
      const char *f = js_fim(p);
      double ano;
      achado[n].t[0] = achado[n].i[0] = 0;
      js_texto(p, f, "title", achado[n].t, sizeof achado[n].t);
      js_texto(p, f, "imdb", achado[n].i, sizeof achado[n].i);
      // Searching for "poster" in the whole item grabs the WRONG field: Trakt sends
      // `"colors":{"poster":["#D8D5CB",...]}` BEFORE
      // `"images":{"poster":[...]}`, and the first version's log showed
      // `poster=https://#D8D5CB` — the average color of the art, not the art. The search
      // starts inside the `images` object.
      { const char *img = strstr(p, "\"images\"");
        const char *v = (img && img < f) ? js_array(img, f, "poster") : NULL;
        achado[n].po[0] = 0;
        if (v && *v == '"') {
          const char *e = strchr(v + 1, '"');
          size_t k = e ? (size_t)(e - v - 1) : 0;
          // Trakt returns the path WITHOUT a scheme ("media.trakt.tv/..."); without
          // https the texture cache treats it as a local file and finds nothing.
          if (k > 0 && k + 9 < sizeof achado[n].po) {
            memcpy(achado[n].po, "https://", 8);
            memcpy(achado[n].po + 8, v + 1, k);
            achado[n].po[8 + k] = 0;
            // .webp OUT. MEASURED on the TV: this package's SDL_image has no WebP
            // and every Trakt poster arrives as `...jpg.webp` — 19 lines of
            // "decode falhou (Unsupported image format)" in a single startup, and
            // the symptom on screen was the empty card in the related titles, both on the
            // title page and at the end of playback.
            //
            // The server keeps the ORIGINAL under the same path without the suffix:
            // checked with curl, `...jpg.webp` returns image/webp and `...jpg`
            // returns image/jpeg of the same art bytes. Stripping five
            // characters costs less than shipping libwebp in the package.
            { size_t t = strlen(achado[n].po);
              if (t > 5 && !strcmp(achado[n].po + t - 5, ".webp"))
                achado[n].po[t - 5] = 0; }
          }
        } }
      ano = js_num(p, f, "year", 0.0);
      if (ano > 1800.0) snprintf(achado[n].a, sizeof achado[n].a, "%d", (int)ano);
      else achado[n].a[0] = 0;
      if (achado[n].t[0] && achado[n].i[0]) n++;
      p = js_prox(f);
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    if (!strcmp(id, idPedido)) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(rel[k].titulo, sizeof rel[k].titulo, "%s", achado[k].t);
        snprintf(rel[k].ano, sizeof rel[k].ano, "%s", achado[k].a);
        snprintf(rel[k].imdb, sizeof rel[k].imdb, "%s", achado[k].i);
        snprintf(rel[k].poster, sizeof rel[k].poster, "%s", achado[k].po);
      }
      nRel = n;
    }
    pthread_mutex_unlock(&trava);
  }
  }

  { int k, q = 0;
    for (k = 0; k < EX_NFONTES; k++) if (notas[k]) q++;
    printf("[extras] %s -> notas=%d/%d coment=%d rel=%d temps=%d\n", id, q,
           EX_NFONTES, nComent, nRel, nTemps); }
  printf("[extras] colecao \"%s\" -> %d | rel[0] poster=%s\n", colNome, nCol,
         nRel ? rel[0].poster : "(sem)"); fflush(stdout);
  fflush(stdout);
  marco("extras: publicados");
}

// THE LOOP OF EACH PERMANENT THREAD. Waits for a new generation, does its part,
// marks it done; whoever closes the generation (both parts done and no newer
// one requested) does the related titles and releases `fioVivo`.
static void *lacoParte(void *arg) {
  int parte = (int)(intptr_t)arg;
  pthread_mutex_lock(&trava);
  for (;;) {
    int g, serie, temTrakt;
    char id[24];
    while (gerFeita[parte] == gerPedida) pthread_cond_wait(&cvTrabalho, &trava);
    g = gerPedida;
    snprintf(id, sizeof id, "%s", idEmCurso);
    serie = serieEmCurso;
    pthread_mutex_unlock(&trava);
    buscar((void *)(intptr_t)parte);
    pthread_mutex_lock(&trava);
    gerFeita[parte] = g;
    if (gerFeita[0] == g && gerFeita[1] == g && g == gerPedida) {
      pthread_mutex_unlock(&trava);
      { const char *cab[4]; char aut[200], chave[140];
        temTrakt = trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave); }
      relacionadosEPublicar(id, serie, temTrakt);
      pthread_mutex_lock(&trava);
      if (g == gerPedida) fioVivo = 0;
    }
  }
  return NULL;
}

// CLEARS WHAT THE SCREEN SHOWS, with the lock. It is what every new request does before
// fetching — and what a request that WILL NOT FETCH must also do.
// SEASON POSTERS (1.6.22, official Nuvio webOS 1.5 "season posters in the
// season tabs"): TMDB's /tv body already lists every season with its
// poster_path, so this costs no extra request.
int extras_poster_temporada(int numero, char *url, size_t n) {
  int k, ok = 0;
  pthread_mutex_lock(&trava);
  for (k = 0; k < nTPoster; k++)
    if (tPosterNum[k] == numero && tPoster[k][0]) {
      snprintf(url, n, "https://image.tmdb.org/t/p/w185%s", tPoster[k]);
      ok = 1;
      break;
    }
  pthread_mutex_unlock(&trava);
  return ok;
}
static void zerarPublicado(void) {
  nTPoster = 0;
  notaTrakt = votosTrakt = nComent = nRel = nTemps = nCol = 0;
  colNome[0] = 0;
  nTrailer = fichaDur = nEstudio = 0;
  fichaStatus[0] = fichaPaises[0] = fichaCert[0] = fichaLanc[0] = 0;
  fichaIdiomaOrig[0] = 0;
  agStatus[0] = agDataProx[0] = agDataUlt[0] = agNomeEp[0] = 0;
  agTemp = agEp = 0;
  memset(vistos, 0, sizeof vistos);
  progressoPronto = proximoT = proximoE = 0;
  epsExibidos = epsVistos = 0;
  memset(notas, 0, sizeof notas);
}

// A title with no id these sources know: nothing to fetch, and NOTHING TO SHOW.
//
// ISSUE #60: "trailers of one movie show up on another; recommendations, studios
// and sheet too". A title with no imdb (own-catalog item, id "kitsu:",
// "xperience:"...) made this function return on the first line WITHOUT clearing what
// the previous title left published — and the detail page drew the trailers, the
// "More like this", the producers and the sheet of the movie opened before. With the thread
// still running, an empty idPedido makes each publishing block (strcmp with
// idPedido) refuse whatever arrives.
static void esquecerPedido(void) {
  pthread_mutex_lock(&trava);
  idPedido[0] = 0;
  zerarPublicado();
  pthread_mutex_unlock(&trava);
}

void extras_pedir(const char *imdb, int serie, long tmdbId) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) { esquecerPedido(); return; }
  // With no online source there is nothing to fetch: Trakt supplies watched, rating,
  // comments and related in abundance; the TMDB key supplies the sheet,
  // producers and "More like this"; MDBList supplies the per-source ratings.
  // Before, the test was only trakt_ativo — and an account without Trakt lost even
  // what does not depend on it.
  if (!trakt_ativo() && !desc_chave_tmdb()[0] &&
      !(mdbChave[0] && ajustes_mdblist_ligado())) { esquecerPedido(); return; }
  // The catalog field may come with an episode ("tt9737326:2:1"), which is the
  // format source addons use. Trakt only knows the TITLE id —
  // with the suffix it answers 404 and the three tabs were empty for every series.
  dp = strchr(imdb, ':');
  if (dp) { size_t n = (size_t)(dp - imdb);
            if (n >= sizeof id) n = sizeof id - 1;
            memcpy(id, imdb, n); id[n] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  imdb = id;
  pthread_mutex_lock(&trava);
  // The same id with a DIFFERENT type is another request: a title of uncertain type
  // ("anime") opens as a movie and /meta resolves it as a series — then the extras
  // must be redone via /tv and /shows (detail.c re-requests).
  if (!strcmp(idPedido, imdb) && seriePedido == serie) {
    pthread_mutex_unlock(&trava); return; }
  snprintf(idPedido, sizeof idPedido, "%s", imdb);
  seriePedido = serie;
  tmdbPedido = tmdbId;
  zerarPublicado();
  snprintf(idEmCurso, sizeof idEmCurso, "%s", imdb);
  serieEmCurso = serie;
  tmdbEmCurso = tmdbId;
  if (!fiosProntos) {
    pthread_t t;
    int k, ok = 1;
    for (k = 0; k < 2 && ok; k++)
      if (pthread_create(&t, NULL, lacoParte, (void *)(intptr_t)k) == 0) pthread_detach(t);
      else ok = 0;
    fiosProntos = ok ? 1 : -1;
  }
  fioVivo = 1;
  gerPedida++;
  pthread_cond_broadcast(&cvTrabalho);
  pthread_mutex_unlock(&trava);
  if (fiosProntos < 0) {
    // No threads: the two parts in series on a throwaway thread, as before.
    if (pthread_create(&fio, NULL, buscar, (void *)(intptr_t)2) == 0) pthread_detach(fio);
    else { pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava); }
  }
}

int extras_nota_trakt(void)  { return notaTrakt; }
int extras_votos_trakt(void) { return votosTrakt; }

int extras_n_comentarios(void) { return nComent; }
const char *extras_comentario_usuario(int i) {
  return (i >= 0 && i < nComent) ? coment[i].user : "";
}
const char *extras_comentario_texto(int i) {
  return (i >= 0 && i < nComent) ? coment[i].texto : "";
}
int extras_comentario_curtidas(int i) {
  return (i >= 0 && i < nComent) ? coment[i].curtidas : 0;
}

// --- comentarios do EPISODIO --------------------------------------------------

static void *buscarEpComent(void *arg) {
  const char *cab[4];
  char aut[200], chave[140], url[260], show[24];
  char *corpo;
  int t, e;
  (void)arg;

  pthread_mutex_lock(&trava);
  snprintf(show, sizeof show, "%s", epShow);
  t = epPedTemp; e = epPedNum;
  pthread_mutex_unlock(&trava);

  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave)) {
    pthread_mutex_lock(&trava); epFioVivo = 0; pthread_mutex_unlock(&trava);
    return NULL;
  }
  snprintf(url, sizeof url,
           "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/comments/likes?limit=%d",
           show, t, e, EX_COMENT_MAX);
  corpo = rede_baixar_com(url, 12, cab);
  if (corpo) {
    struct { char u[40]; char t[420]; int c; int nota; } achado[EX_COMENT_MAX];
    int n = 0;
    // p+1 and not js_prox, for the same reason as the series list: there is no
    // previous element yet to start from.
    const char *p = strchr(corpo, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_COMENT_MAX) {
      const char *f = js_fim(p);
      achado[n].u[0] = achado[n].t[0] = 0;
      js_texto(p, f, "comment", achado[n].t, sizeof achado[n].t);
      js_texto(p, f, "username", achado[n].u, sizeof achado[n].u);
      achado[n].c = (int)js_num(p, f, "likes", 0.0);
      achado[n].nota = (int)js_num(p, f, "user_rating", 0.0);
      numaLinha(achado[n].t);
      if (achado[n].t[0]) n++;
      p = js_prox(f);
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    // Only publish if the owner is still on the same episode: switching episodes
    // while this comes back would make the old list appear under the new label.
    if (t == epPedTemp && e == epPedNum) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(comentEp[k].user, sizeof comentEp[k].user, "%s", achado[k].u);
        snprintf(comentEp[k].texto, sizeof comentEp[k].texto, "%s", achado[k].t);
        comentEp[k].curtidas = achado[k].c;
        comentEp[k].nota = achado[k].nota;
      }
      nComentEp = n;
      epTempAtual = t; epNumAtual = e;
    }
    pthread_mutex_unlock(&trava);
  } else {
    // Failed: mark the episode as answered (empty list) for the same
    // reason as the test in extras_pedir_comentarios_ep — otherwise it would be a
    // request per frame until the network came back.
    pthread_mutex_lock(&trava);
    if (t == epPedTemp && e == epPedNum) { epTempAtual = t; epNumAtual = e; }
    pthread_mutex_unlock(&trava);
  }
  pthread_mutex_lock(&trava); epFioVivo = 0; pthread_mutex_unlock(&trava);
  return NULL;
}

void extras_pedir_comentarios_ep(const char *imdbSerie, int temporada, int episodio) {
  pthread_t f;
  if (!imdbSerie || !imdbSerie[0] || temporada <= 0 || episodio <= 0) return;
  pthread_mutex_lock(&trava);
  // Same episode already loaded (or in flight): don't repeat the trip.
  // Without the `nComentEp > 0` that used to be here: an episode with NO comments
  // (t/e published, empty list) was requested again on every frame, one thread
  // per frame against Trakt, for as long as focus stayed on the section.
  if (epFioVivo || (temporada == epTempAtual && episodio == epNumAtual)) {
    pthread_mutex_unlock(&trava);
    return;
  }
  // The id may come as "tt123:2:4" from the episode list; Trakt wants only the
  // series.
  { const char *dp;
    snprintf(epShow, sizeof epShow, "%s", imdbSerie);
    dp = strchr(epShow, ':');
    if (dp) *(char *)dp = 0; }
  epPedTemp = temporada; epPedNum = episodio;
  nComentEp = 0;                 // clear: the old list belongs to another episode
  epTempAtual = epNumAtual = 0;
  epFioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&f, NULL, buscarEpComent, NULL) != 0) {
    pthread_mutex_lock(&trava); epFioVivo = 0; pthread_mutex_unlock(&trava);
  } else {
    pthread_detach(f);
  }
}

int extras_n_comentarios_ep(void) { return nComentEp; }
int extras_comentarios_ep_carregando(void) { return epFioVivo; }

// The extras thread is still running. It separates "hasn't arrived yet" from
// "there are none", which are the same empty list — without it the movie page showed
// a hole where the recommendations will go, until they arrived.
int extras_carregando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}
const char *extras_comentario_ep_usuario(int i) {
  return (i >= 0 && i < nComentEp) ? comentEp[i].user : "";
}
const char *extras_comentario_ep_texto(int i) {
  return (i >= 0 && i < nComentEp) ? comentEp[i].texto : "";
}
int extras_comentario_ep_curtidas(int i) {
  return (i >= 0 && i < nComentEp) ? comentEp[i].curtidas : 0;
}
int extras_comentario_ep_nota(int i) {
  return (i >= 0 && i < nComentEp) ? comentEp[i].nota : 0;
}

int extras_comentario_nota(int i) {
  return (i >= 0 && i < nComent) ? coment[i].nota : 0;
}

const char *extras_ficha_status(void)        { return fichaStatus; }
const char *extras_agenda_status(void)       { return agStatus; }
const char *extras_agenda_data(void)         { return agDataProx; }
const char *extras_agenda_data_ultimo(void)  { return agDataUlt; }
const char *extras_agenda_nome_ep(void)      { return agNomeEp; }
int         extras_agenda_temporada(void)    { return agTemp; }
int         extras_agenda_episodio(void)     { return agEp; }
int         extras_ficha_duracao(void)       { return fichaDur; }
const char *extras_ficha_paises(void)        { return fichaPaises; }
const char *extras_ficha_classificacao(void) { return fichaCert; }
const char *extras_ficha_lancamento(void)    { return fichaLanc; }

int extras_n_trailers(void) { return nTrailer; }
const char *extras_trailer_yt(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].yt : "";
}
const char *extras_trailer_nome(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].nome : "";
}
const char *extras_trailer_miniatura(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].mini : "";
}

static void normalizarHeroId(const char *imdb, char *dst, size_t cap) {
  const char *p;
  size_t n;
  if (!dst || !cap) return;
  dst[0] = 0;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) return;
  p = strchr(imdb, ':');
  n = p ? (size_t)(p - imdb) : strlen(imdb);
  if (n >= cap) n = cap - 1;
  memcpy(dst, imdb, n);
  dst[n] = 0;
}

// The response is the same selection (and the same order) used by the page's
// extras: parsearVideos. The hero only stores the id.
static int parsearHeroVideos(const char *corpo, int serie, const char *idioma,
                             HeroTrailer *saida) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (!corpo || !saida) return 0;
  n = parsearVideos(js_array(corpo, NULL, "results"), serie, idioma, v, EX_TRAILER_MAX);
  for (i = 0; i < n; i++) snprintf(saida[i].yt, sizeof saida[i].yt, "%s", v[i].yt);
  return n;
}

#ifdef NUVIO_TRAILER_TEST
// Small test hook for the parser used by the real worker. The normal target
// does not export this helper; the harness compiles with NUVIO_TRAILER_TEST and so
// exercises the same site/type/key filter without simulating the JSON in JavaScript.
int extras_hero_trailer_parse(const char *corpo, char *dst, unsigned cap) {
  HeroTrailer encontrados[EX_TRAILER_MAX];
  int n = parsearHeroVideos(corpo, 0, "", encontrados);
  if (dst && cap) {
    dst[0] = 0;
    if (n > 0) snprintf(dst, cap, "%s", encontrados[0].yt);
  }
  return n;
}
int extras_teste_hero_serie(const char *corpo, const char *idioma, char *dst, unsigned cap) {
  HeroTrailer encontrados[EX_TRAILER_MAX];
  int n = parsearHeroVideos(corpo, 1, idioma, encontrados);
  dst[0] = 0;
  if (n > 0) snprintf(dst, cap, "%s", encontrados[0].yt);
  return n;
}
void extras_teste_url_hero(char *dst, unsigned cap, int serie, long id, const char *idioma) {
  urlVideos(dst, cap, serie, id, 0, "K", idioma);
}
#endif

static void *lacoHeroTrailer(void *ignorado) {
  (void)ignorado;
  for (;;) {
    char id[24], chave[140], url[640];
    int serie;
    long tmdb;
    unsigned long ger;
    HeroTrailer encontrados[EX_TRAILER_MAX];
    int n = 0;
    pthread_mutex_lock(&heroTrailerTrava);
    while (heroTrailerExecutada == heroTrailerGer)
      pthread_cond_wait(&heroTrailerCv, &heroTrailerTrava);
    ger = heroTrailerGer;
    snprintf(id, sizeof id, "%s", heroTrailerPedido);
    serie = heroTrailerSerie;
    tmdb = heroTrailerTmdb;
    heroTrailerExecutada = ger;
    pthread_mutex_unlock(&heroTrailerTrava);

    snprintf(chave, sizeof chave, "%s", desc_chave_tmdb());
    if (chave[0]) {
      long idT = tmdb;
      if (idT <= 0) {
        snprintf(url, sizeof url,
                 "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
                 id, chave);
        { char *corpo = rede_baixar(url, 4);
          if (corpo) {
            const char *v = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
            if (v) idT = (long)js_num(v, js_fim(v), "id", 0.0);
            free(corpo);
          } }
      }
      if (idT > 0) {
        urlVideos(url, sizeof url, serie, idT, 0, chave, desc_tmdb_idioma());
        { char *corpo = rede_baixar(url, 4);
          if (corpo) {
            n = parsearHeroVideos(corpo, serie, desc_tmdb_idioma(), encontrados);
            free(corpo);
          } }
      }
    }

    pthread_mutex_lock(&heroTrailerTrava);
    // The person may have changed the featured title during rede_baixar. In that case
    // do not publish even an empty result: the new request keeps being
    // processed in the next cycle of the same thread.
    if (ger == heroTrailerGer && !strcmp(id, heroTrailerPedido)) {
      int i;
      nHeroTrailer = n;
      for (i = 0; i < n; i++) heroTrailer[i] = encontrados[i];
      heroTrailerVivo = 0;
    }
    pthread_mutex_unlock(&heroTrailerTrava);
  }
  return NULL;
}

void extras_hero_trailer_pedir(const char *imdb, int serie, long tmdbId) {
  char id[24];
  time_t agora = time(NULL);
  normalizarHeroId(imdb, id, sizeof id);
  if (!id[0] || !desc_chave_tmdb()[0] || !ajustes_tmdb_trailers()) return;
  pthread_mutex_lock(&heroTrailerTrava);
  if (!strcmp(heroTrailerPedido, id) && heroTrailerSerie == serie &&
      heroTrailerTmdb == tmdbId) {
    if (heroTrailerVivo || nHeroTrailer > 0 ||
        agora - heroTrailerTentativaEm < HERO_TRAILER_RETRY_S) {
      pthread_mutex_unlock(&heroTrailerTrava);
      return;
    }
  } else {
    heroTrailerTentativas = 0;
  }
  snprintf(heroTrailerPedido, sizeof heroTrailerPedido, "%s", id);
  heroTrailerSerie = serie;
  heroTrailerTmdb = tmdbId;
  nHeroTrailer = 0;
  heroTrailerVivo = 1;
  heroTrailerTentativas++;
  heroTrailerTentativaEm = agora;
  heroTrailerGer++;
  if (!heroTrailerFio) {
    if (pthread_create(&heroTrailerThread, NULL, lacoHeroTrailer, NULL) == 0) {
      pthread_detach(heroTrailerThread);
      heroTrailerFio = 1;
    } else {
      heroTrailerVivo = 0;
      pthread_mutex_unlock(&heroTrailerTrava);
      return;
    }
  }
  pthread_cond_signal(&heroTrailerCv);
  pthread_mutex_unlock(&heroTrailerTrava);
}

int extras_hero_trailer_obter(const char *imdb, char *dst, unsigned cap) {
  char id[24];
  int ok = 0;
  if (dst && cap) dst[0] = 0;
  normalizarHeroId(imdb, id, sizeof id);
  if (!id[0] || !dst || cap < 2) return 0;
  pthread_mutex_lock(&heroTrailerTrava);
  if (!strcmp(heroTrailerPedido, id) && !heroTrailerVivo &&
      heroTrailerExecutada == heroTrailerGer && nHeroTrailer > 0) {
    snprintf(dst, cap, "%s", heroTrailer[0].yt);
    ok = 1;
  }
  pthread_mutex_unlock(&heroTrailerTrava);
  return ok;
}

// Opens the trailer in the platform's native app. The app has no embedded
// YouTube player; instead of promising and not delivering, it hands the video to the
// component each platform already has: the webOS browser (via luna-send)
// or the desktop browser (open). On Samsung, nothing (see below).
void extras_trailer_abrir(int i) {
  const char *yt = extras_trailer_yt(i);
  if (!yt[0]) return;
  char url[128];
  snprintf(url, sizeof url, "https://www.youtube.com/watch?v=%s", yt);
#if defined(__EMSCRIPTEN__)
  // SAMSUNG: no longer opens anything (#136). On the wgt, window.open replaced the
  // app's own page with youtube.com/watch — the video played, but
  // Back had no Nuvio left to go back to. The Samsung trailer
  // plays inside the app (detail.c, SEC_TRAILERS); reaching here is a defect
  // of the caller, and gets logged.
  printf("[trailer] extras_trailer_abrir na Samsung ignorado (%s)\n", url);
  fflush(stdout);
#elif defined(__ANDROID__)
  SDL_OpenURL(url);
#elif defined(__APPLE__)
  char cmd[160];
  snprintf(cmd, sizeof cmd, "open '%s'", url);
  system(cmd);
#else
  // webOS: luna-send launches the browser with the URL. The app runs as root and
  // /usr/bin/luna-send is accessible inside the jail.
  char cmd[512];
  snprintf(cmd, sizeof cmd,
    "luna-send -n 1 luna://com.webos.applicationManager/launch "
    "'{\"id\":\"com.webos.app.browser\",\"params\":{\"target\":\"%s\"}}'",
    url);
  system(cmd);
#endif
}

const char *extras_colecao_nome(void) { return colNome; }
int extras_n_colecao(void) { return nCol; }
const char *extras_colecao_titulo(int i) {
  return (i >= 0 && i < nCol) ? col[i].titulo : "";
}
const char *extras_colecao_ano(int i) {
  return (i >= 0 && i < nCol) ? col[i].ano : "";
}
long extras_colecao_tmdb(int i) { return (i >= 0 && i < nCol) ? col[i].tmdb : 0; }

// PRODUCERS/NETWORKS — see the declaration of `estudio` up above.
int extras_n_estudios(void) { return nEstudio; }
// The original language of the title that is in the sheet, or "" when unknown.
const char *extras_idioma_original(void) { return fichaIdiomaOrig; }

const char *extras_estudio_nome(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].nome : "";
}
const char *extras_estudio_logo(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].logo : "";
}
long extras_estudio_tmdb(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].tmdb : 0;
}
int extras_estudio_rede(int i) {
  return (i >= 0 && i < nEstudio) ? estudio[i].rede : 0;
}

int extras_n_temporadas(void) { return nTemps; }
int extras_temporada_numero(int t) {
  return (t >= 0 && t < nTemps) ? temps[t].numero : 0;
}
int extras_n_eps(int t) { return (t >= 0 && t < nTemps) ? temps[t].nEps : 0; }
int extras_ep_numero(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].ep : 0;
}
int extras_ep_nota(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].nota : 0;
}

int extras_n_relacionados(void) { return nRel; }
const char *extras_relacionado_titulo(int i) {
  return (i >= 0 && i < nRel) ? rel[i].titulo : "";
}
const char *extras_relacionado_ano(int i) {
  return (i >= 0 && i < nRel) ? rel[i].ano : "";
}
const char *extras_relacionado_imdb(int i) {
  return (i >= 0 && i < nRel) ? rel[i].imdb : "";
}
const char *extras_relacionado_poster(int i) {
  return (i >= 0 && i < nRel) ? rel[i].poster : "";
}

int extras_ep_visto(int temporada, int episodio) {
  if (temporada < 0 || temporada >= EX_VIS_T) return 0;
  if (episodio < 0 || episodio >= EX_VIS_E) return 0;
  pthread_mutex_lock(&trava);
  int visto = vistos[temporada][episodio];
  pthread_mutex_unlock(&trava);
  return visto;
}

int extras_progresso_pronto(void) {
  pthread_mutex_lock(&trava);
  int pronto = progressoPronto;
  pthread_mutex_unlock(&trava);
  return pronto;
}
// Returns 1 only when the history arrived AND the series has an aired episode. Zero
// aired is not "0% watched": it is a series that has not premiered yet, and 0% there would be
// a statement about nothing.
int extras_progresso_serie(int *vistosEp, int *exibidos) {
  int pronto, v, e;
  pthread_mutex_lock(&trava);
  pronto = progressoPronto; v = epsVistos; e = epsExibidos;
  pthread_mutex_unlock(&trava);
  if (!pronto || e <= 0) return 0;
  if (v > e) v = e;      // Trakt counts rewatches; the percentage does not exceed 100
  if (vistosEp) *vistosEp = v;
  if (exibidos) *exibidos = e;
  return 1;
}

int extras_proximo_episodio(int *t, int *e) {
  pthread_mutex_lock(&trava);
  int ok = progressoPronto && proximoT > 0 && proximoE > 0;
  if (ok) { *t = proximoT; *e = proximoE; }
  pthread_mutex_unlock(&trava);
  return ok;
}
