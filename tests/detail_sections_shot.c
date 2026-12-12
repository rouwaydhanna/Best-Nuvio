// CAPTURE OF THE TITLE PAGE WITH THE TWO NEW SECTIONS — audience (serieaud) and
// quotes + production sheet (seriefrases) —, with no network at all.
//
// WHY THIS CAPTURE EXISTS, and tests/series_audio_shot.c and
// tests/series_quotes_shot.c aren't enough: those draw the panels ALONE, in a
// hand-picked rectangle. What this one answers is something else, and it's what
// decides whether the wiring is any good:
//
//   does the section appear in the right place INSIDE the scrollable document?
//   does it push what comes after (comments, studios) instead of falling on
//     top, as the Trakt section once fell over the cast avatars?
//   does what you see BEFORE someone enters it not lie?
//   does the highlight move with the D-pad?
//   does the EMPTY case — which is the common one for series, see the coverage
//     measured in series_quotes.h — read as information or as a defect?
//
// NO NETWORK AND NO CREDENTIAL, on purpose, and through two paths:
//
//   extras.h is INTERCEPTED by #define before the include of detail.c (the same
//     recipe as tests/series_audio.c). What answers for seasons and per-episode
//     ratings is this file's table. That way the capture doesn't depend on Trakt
//     being up, on the owner's token being alive, nor does it bring into the
//     frame the third-party content the comments section would show.
//
//   serieaud and seriefrases read the DISK CACHE, and this file writes the cache
//     before opening the page. It's the real path of both modules
//     (applyCache), with zero requests — the same as a second visit does.
//
// THE QUOTE TEXTS ARE FILLER AND THAT IS DELIBERATE. They aren't here to be
// read, but to EXERCISE THE PANEL'S LIMITS: a quote that breaks into three
// lines, one of a single line, one WITHOUT an author (half of Wikiquote's quotes
// don't say who spoke) and one that overflows the SF_LINES ceiling and has to
// end in an ellipsis. The audience numbers, those yes, are the ones measured on
// the api on 16/09/2026 and copied from tests/series_audio_shot.c — an invented
// curve is always pretty.
//
//   bash tests/detail_sections_shot.sh /tmp/nuvio-detsec
//
// NUVIO_DADOS POINTS TO A TEMPORARY FOLDER and the file itself refuses to run if
// data_dir() isn't it: it WRITES cache, and without the guard it would write
// into the ~/.nuvio of whoever runs it.
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h -----------------------------------------------
// Only what detail.c queries in the sections of interest here. The rest of the
// module stays on as normal; these names are swapped BEFORE the include, so the
// swap applies to detail.c and nothing else.
#define extras_request            fx_request
#define extras_loading       fx_loading
#define extras_n_seasons     fx_n_seasons
#define extras_season_number fx_season_number
#define extras_n_eps            fx_n_eps
#define extras_ep_number        fx_ep_number
#define extras_ep_rating          fx_ep_rating
#define extras_n_comments    fx_n_comments
#define extras_n_comments_ep fx_n_comments_ep
#define extras_comment_user  fx_with_user
#define extras_comment_text    fx_with_text
#define extras_comment_likes fx_with_likes
#define extras_comment_rating     fx_with_rating
#define extras_n_related   fx_n_related
#define extras_related_title fx_related_title
#define extras_related_year    fx_related_year
#define extras_related_poster fx_related_poster
#define extras_n_collection        fx_n_collection
#define extras_n_studios       fx_n_studios
#define extras_studio_name     fx_studio_name
#define extras_studio_logo     fx_studio_logo
#define extras_n_trailers       fx_n_trailers
#define extras_rating_trakt       fx_rating_trakt

#include "../src/detail.c"

#include "data.h"

// --- THE TEST SERIES ---------------------------------------------------------
// 13 episodes in a season 2, with the ratings Trakt publishes. The ratings come
// in through the table below (extras_ep_rating), and the watchers/plays through
// the disk cache — which is exactly the real module's split: the rating comes
// free from `seasons?extended=episodes,full`, the audience comes from /stats.
typedef struct { int ep, rating; long w, p; int with, vot; } Fix;

static const Fix SERIES_T2[] = {
  {  1, 81, 364060, 423111, 10, 3445 },
  {  2, 84, 361321, 418989, 13, 3467 },
  {  3, 79, 360700, 417529,  8, 3278 },
  {  4, 78, 358789, 416703, 20, 3236 },
  {  5, 79, 358206, 415361, 14, 3224 },
  {  6, 81, 356977, 413054, 23, 3232 },
  {  7, 80, 357109, 413444, 15, 3203 },
  {  8, 84, 355875, 412309, 22, 3254 },
  {  9, 83, 354997, 411444, 21, 3201 },
  { 10, 80, 354231, 409979, 22, 3110 },
  { 11, 83, 353772, 408180, 13, 3131 },
  { 12, 85, 353026, 406882, 28, 3147 },
  { 13, 85, 353462, 407430, 20, 3171 }
};
#define N_T2 ((int)(sizeof SERIES_T2 / sizeof SERIES_T2[0]))

#define IMDB_SERIES "tt0903747"
#define IMDB_MOVIE "tt0133093"
#define IMDB_EMPTY "tt0000009"

// --- DUBLE DE extras ---------------------------------------------------------
void fx_request(const char *imdb, int series2, long tmdbId) {
  (void)imdb; (void)series2; (void)tmdbId;
}
int fx_loading(void)       { return 0; }
// TEST COMMENTS, on the movie only: capture 12 is the comment card at the new
// size (600x340, 19/09/2026), with a text that overflows the six lines and a
// short one — the footer has to stay in the same place in both.
static int commentsOn;
static const char *const WITH_USER[] = { "robertaajr", "demarisp", "kfilms" };
static const char *const WITH_TXT[] = {
  "And the award for worst lighting in a movie goes to ... 'Do Not Enter'. This might not "
  "have been so awful if you could actually see anything that's happening. No, you know "
  "what, this still would've sucked either way. It starts off so darn slow and stupid. The "
  "movie essentially has no point and it's completely boring. We hardly get to know anyone.",
  "this movie should have been so good- the story line just wasn't there. Acting and camera "
  "work are amazing but there is no substance in the movie.",
  "Fine for a rainy afternoon." };
static const int WITH_RATING[] = { 2, 5, 7 }, WITH_CUR[] = { 6, 3, 1 };
int fx_n_comments(void)    { return commentsOn ? 3 : 0; }
int fx_n_comments_ep(void) { return 0; }
const char *fx_with_user(int i)  { return WITH_USER[i]; }
const char *fx_with_text(int i)    { return WITH_TXT[i]; }
int fx_with_likes(int i)         { return WITH_CUR[i]; }
int fx_with_rating(int i)             { return WITH_RATING[i]; }
static int extrasCardsOn;
static const char *const REL_TITLE[] = { "The Second Chapter", "Night Archive", "The Glass Shore" };
static const char *const REL_YEAR[] = { "2024", "2025", "2026" };
static const char *const REL_PO[] = {
  "deploy/app/art/poster/00.jpg", "deploy/app/art/poster/07.jpg",
  "deploy/app/art/poster/19.jpg" };
static const char *const EST_NAME[] = { "Northlight Pictures", "A24 Television", "Nuvio Studios" };
int fx_n_related(void)   { return extrasCardsOn ? 3 : 0; }
const char *fx_related_title(int i) { return REL_TITLE[i]; }
const char *fx_related_year(int i) { return REL_YEAR[i]; }
const char *fx_related_poster(int i) { return REL_PO[i]; }
int fx_n_collection(void)        { return 0; }
int fx_n_studios(void)       { return extrasCardsOn ? 3 : 0; }
const char *fx_studio_name(int i) { return EST_NAME[i]; }
const char *fx_studio_logo(int i) { (void)i; return ""; }
int fx_n_trailers(void)       { return 0; }
int fx_rating_trakt(void)       { return 82; }

// ONLY the test series has seasons. The movie returns zero, which is a movie's
// real state — and it's what makes the audience section not exist on it.
static int ehSeriesOfRehearsal(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIES);
}
int fx_n_seasons(void) { return ehSeriesOfRehearsal() ? 2 : 0; }
// Seasons 1 and 2; the page opens on 2, which is where the cache is.
int fx_season_number(int t) { return t + 1; }
int fx_n_eps(int t) { return ehSeriesOfRehearsal() ? (t == 1 ? N_T2 : 8) : 0; }
int fx_ep_number(int t, int i) { (void)t; return i + 1; }
int fx_ep_rating(int t, int i) {
  if (t != 1 || i < 0 || i >= N_T2) return 70 + (i % 9);
  return SERIES_T2[i].rating;
}

// --- CACHE SEEDING -----------------------------------------------------------
// The format is what series_audio.c/series_quotes.c write and read. Writing through
// here (and not calling the module) is what keeps the capture network-free:
// applyCache is the first step of both modules' thread, and with full coverage
// it ends right there.

static void cacheAudience(const char *imdb, int temp, int until) {
  char name_str[80], buf[4096];
  size_t k = 0;
  int i;
  snprintf(name_str, sizeof name_str, "serieaud-%s-t%d.txt", imdb, temp);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio serieaud v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%ld\t%ld\n",
                        imdb, temp, (long long)time(NULL), 24126034L, 404730L);
  for (i = 0; i < N_T2 && i < until; i++)
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%d\t%ld\t%ld\t%d\t%d\n",
                          SERIES_T2[i].ep, SERIES_T2[i].w, SERIES_T2[i].p,
                          SERIES_T2[i].with, SERIES_T2[i].vot);
  assert(data_write_light(name_str, buf));
}

// ONE quote per line: "Q<TAB>who<TAB>text". The four cases the panel has to
// withstand, in this order, and none of them is a real quote — see the note at
// the top.
static void cachePhrases(const char *imdb, int withContent) {
  char name_str[80];
  char buf[4096];
  size_t k = 0;
  snprintf(name_str, sizeof name_str, "frases-%s.txt", imdb);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "# nuvio seriefrases v1\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%lld\t%s\t0\n",
                        (long long)time(NULL),
                        withContent ? "Pagina de exemplo" : "");
  if (!withContent) { assert(data_write_light(name_str, buf)); return; }
  // SHEET: a short value, one that breaks into two lines and a long label.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tOrçamento\t63 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tBilheteria\t467 milhões de dólares\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tLocal de filmagem\tPrimeira cidade, segunda cidade, terceira cidade, "
      "quarta cidade e uma quinta que obriga o valor a quebrar em mais de uma "
      "linha dentro da coluna estreita da direita\n");
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "F\tPrêmio recebido\tQuatro prêmios técnicos\n");
  // QUOTE 1 — three full lines, with a short-named author.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Um\tEsta linha de enchimento existe para ocupar tres "
      "linhas inteiras da coluna larga da esquerda e mostrar como fica a "
      "superficie de foco quando a fala e das compridas.\n");
  // QUOTE 2 — a single line.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem Dois\tUma linha curta, e nada mais.\n");
  // QUOTE 3 — NO author: it can't leave a hole where the attribution would be.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\t\tFala de enchimento sem nenhum autor, que e o caso de metade das "
      "falas que a fonte publica.\n");
  // QUOTE 4 — overflows the line ceiling and has to end in an ellipsis.
  k += (size_t)snprintf(buf + k, sizeof buf - k,
      "Q\tPersonagem de Nome Bem Mais Comprido\tTexto de enchimento escrito de "
      "proposito para passar bem do teto de tres linhas que o painel desenha, "
      "de modo que a ultima linha visivel precise terminar em reticencias em "
      "vez de ser cortada no seco no meio de uma palavra qualquer, e para isso "
      "ele segue por mais uma frase inteira alem do que caberia.\n");
  assert(data_write_light(name_str, buf));
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem items[2];
static CatEp   episodes[21];

static void buildCatalog(void) {
  CatRow row_i;
  int i, n = 0;
  (void)n;
  memset(items, 0, sizeof items);
  memset(&row_i, 0, sizeof row_i);

  snprintf(items[0].title_text, sizeof items[0].title_text, "Série de Ensaio");
  snprintf(items[0].imdb, sizeof items[0].imdb, IMDB_SERIES);
  snprintf(items[0].kind, sizeof items[0].kind, "series");
  snprintf(items[0].genre_name, sizeof items[0].genre_name,
           "Programa de TV · Drama · Suspense");
  snprintf(items[0].meta, sizeof items[0].meta, "2008 · 2 temporadas");
  snprintf(items[0].synopsis, sizeof items[0].synopsis,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(items[0].age_rating, sizeof items[0].age_rating, "16");
  snprintf(items[0].country, sizeof items[0].country, "Brazil");
  // THIS PAGE'S REAL FLOOR, and not a flat black.
  //
  // Without `backdrop` artOf() returns NULL, drawArtDetail paints flat
  // #0D0D0D and the capture validates the cards against a background the TV
  // NEVER shows: there they fall over the WORK'S ART faded to 15%
  // (detail_draw, the `1 - 0.85 * pg`). The difference isn't subtle — over
  // art, a weak veil lets a face and lettering through right where the card's
  // text sits, and a translucent badge that looked opaque on black becomes a
  // window onto the image.
  //
  // This is the same fix tests/series_audio_shot.c already made on its own (its
  // floorDaPage); here it comes cheaper and more faithful: instead of painting
  // the art from outside, GIVE the art to the item and let detail.c follow the
  // real path — same GFX_DETAIL, same vignette, same 0.15.
  snprintf(items[0].backdrop, sizeof items[0].backdrop,
           "deploy/app/art/03.jpg");
  items[0].rating = 89;
  items[0].seasons[0] = 1; items[0].seasons[1] = 2;
  items[0].nSeasons = 2;
  // FILLER CAST, and it isn't decoration: without it the tab strip is empty and
  // the capture doesn't prove the thing that matters most here — that the
  // audience band starts BELOW the active tab's content, instead of falling on
  // top of it as the Trakt section once fell over the avatars.
  for (i = 0; i < 6; i++) {
    snprintf(items[0].cast[i].name_str, sizeof items[0].cast[i].name_str,
             "Elenco de Ensaio %d", i + 1);
    snprintf(items[0].cast[i].role, sizeof items[0].cast[i].role,
             "Papel %d", i + 1);
  }
  items[0].nCast = 6;

  snprintf(items[1].title_text, sizeof items[1].title_text, "Filme de Ensaio");
  snprintf(items[1].imdb, sizeof items[1].imdb, IMDB_MOVIE);
  snprintf(items[1].kind, sizeof items[1].kind, "movie");
  snprintf(items[1].genre_name, sizeof items[1].genre_name, "Filme · Ficção científica");
  snprintf(items[1].meta, sizeof items[1].meta, "1999 · 2 h 16 min");
  snprintf(items[1].synopsis, sizeof items[1].synopsis,
           "Sinopse de enchimento do filme, tambem comprida o bastante para o "
           "bloco de texto do heroi ficar com a altura que tem num titulo de "
           "verdade.");
  snprintf(items[1].age_rating, sizeof items[1].age_rating, "14");
  snprintf(items[1].country, sizeof items[1].country, "United States");
  // DIFFERENT art from the series, on purpose: if both were the same, a swapped
  // capture would go unnoticed.
  snprintf(items[1].backdrop, sizeof items[1].backdrop,
           "deploy/app/art/07.jpg");
  items[1].rating = 87;
  for (i = 0; i < 6; i++) {
    snprintf(items[1].cast[i].name_str, sizeof items[1].cast[i].name_str,
             "Elenco de Ensaio %d", i + 1);
    snprintf(items[1].cast[i].role, sizeof items[1].cast[i].role,
             "Papel %d", i + 1);
  }
  items[1].nCast = 6;

  row_i.ini = 0; row_i.n = 2;
  snprintf(row_i.title_text, sizeof row_i.title_text, "Ensaio");
  snprintf(row_i.kind, sizeof row_i.kind, "series");
  cat_set_all(items, 2, &row_i, 1);

  // 8 episodes in T1 and 13 in T2 — the same count the extras double says.
  for (i = 0; i < 8; i++) {
    episodes[n].season = 1; episodes[n].episode2 = i + 1;
    snprintf(episodes[n].name_str, sizeof episodes[n].name_str,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodes[n].duration, sizeof episodes[n].duration, "47 min");
    n++;
  }
  for (i = 0; i < N_T2; i++) {
    episodes[n].season = 2; episodes[n].episode2 = i + 1;
    snprintf(episodes[n].name_str, sizeof episodes[n].name_str,
             "Episódio de ensaio %d", i + 1);
    snprintf(episodes[n].duration, sizeof episodes[n].duration, "47 min");
    n++;
  }
  cat_set_episodes(0, episodes, n);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *window;

static void write_out(const char *name_str) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  assert(IMG_SavePNG(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", name_str, gfx_n_rect);
}

// One frame isn't enough: text.c rasterizes at most TXT_BY_FRAME lines per
// frame, so the first pass comes out with almost all the text missing. Repeating
// is what the device does in the section's first frames.
//
// `parado` turns off detail_update: it serves the captures that push scrollY
// by hand to look at a part of the document the focus doesn't reach. With the
// update on, the spring would pull the scroll back in the next frame.
static int stopped;
static void frames(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    // PUMP BEFORE ANYTHING ELSE, as main.c does. Without this nothing decodes: the
    // texture queue only advances inside tex_pump, and the capture would come
    // out with the backdrop art and the episode thumbnails in gray — back to the
    // flat floor this file exists to avoid.
    tex_pump(3);
    if (!stopped) detail_update(1.0f / 60.0f, SDL_GetTicks());
    txt_new_frame();
    tex_new_frame();
    gfx_new_frame();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_draw(SDL_GetTicks());
    if (i < n - 1) SDL_GL_SwapWindow(window);
  }
}

// Opens the page for item `i`, puts the focus on the requested section and lets
// the springs settle. `col` is the column inside the section.
static void open_(int i, int section, int col) {
  HomeItem hi;
  memset(&hi, 0, sizeof hi);
  hi.idx_ = i;
  hi.rect.x = 0; hi.rect.y = 0; hi.rect.w = NV_SCREEN_W; hi.rect.h = NV_SCREEN_H;
  hi.title_text = items[i].title_text;
  hi.genre_name = items[i].genre_name;
  hi.meta = items[i].meta;
  stopped = 0;
  detail_open(&hi);
  level = 1;
  // T2 IS THE ONE WITH CACHE, and choosing the season here is NOT pinning
  // `temporada`: detail_update rewrites that variable from the seasons row's
  // COLUMN every frame (the selector switches on focus movement). Pinning it and
  // leaving the focus at SEC_SEASONS column 0 put the page back on T1 in the
  // first frame — and the capture came out with the wrong season, which is
  // precisely the defect this file exists to catch.
  if (!strcmp(items[i].imdb, IMDB_SERIES)) {
    focus.row = SEC_SEASONS;
    focus.column = 1;
    frames(3);
  } else {
    frames(1);
  }
  focus.row = section;
  focus.column = col;
  frames(150);
}

// THE CHOSEN TAB. `tabInfo` only changes inside the OK handling, and the capture
// sends no key — without this the page always stays on the cast tab and the
// per-episode ratings grid, which is audience's upstairs neighbor, never shows
// up in the photo.
static void chooseTab(int visible) { tabInfo = visible; frames(60); }

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-detsec";
  char name_str[600];
  SDL_GLContext gl;
  const char *dd;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  window = SDL_CreateWindow("Nuvio: secoes novas da pagina de titulo",
                            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(window);
  gl = SDL_GL_CreateContext(window);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(16);
  settings_start();

  // THE GUARD. This file WRITES cache; without it, it would write into the
  // ~/.nuvio of whoever runs it. Same guard as tests/series_audio.sh, for the same
  // reason.
  data_start("deploy/app/art");
  dd = data_dir();
  if (!dd || !strstr(dd, "nuvio-detsec-dados")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de apontar para a pasta temporaria "
                    "do teste (dados_dir = \"%s\")\n", dd ? dd : "");
    return 1;
  }

  buildCatalog();

  // --- 1. SERIES, focus on the TABS: the audience band appears right below and
  //        shows the CALL, because nobody has entered it yet.
  cacheAudience(IMDB_SERIES, 2, N_T2);
  cachePhrases(IMDB_SERIES, 0);           // series WITHOUT a quotes page: the common case
  open_(0, SEC_TABS_INFO, 1);           // "Avaliações" tab
  chooseTab(1);
  snprintf(name_str, sizeof name_str, "%s-1-serie-chamada.png", out2);
  write_out(name_str);

  // --- 2. SERIES, focus on the first band: the quality arc.
  open_(0, SEC_AUD_ARC, 0);
  snprintf(name_str, sizeof name_str, "%s-2-serie-arco.png", out2);
  write_out(name_str);

  // --- 3. One step down: the radar comes in at the same 33% of the screen.
  focus.row = SEC_AUD_RADAR; focus.column = 0;
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-3-serie-radar.png", out2);
  write_out(name_str);

  // --- 4. Another step down: the fingerprint, with the first episode chosen.
  focus.row = SEC_AUD_DIGITAL; focus.column = 0;
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-4-serie-digital-e1.png", out2);
  write_out(name_str);

  // --- 5. D-pad walked to episode 8: the highlight and the raw-numbers footer
  //        have to follow.
  focus.column = 7;
  frames(60);
  snprintf(name_str, sizeof name_str, "%s-5-serie-digital-e8.png", out2);
  write_out(name_str);

  // --- 6. SERIES, focus on the QUOTES, EMPTY case — what happens in 10 of 12
  //        series. Both columns say what the source doesn't have.
  open_(0, SEC_PHRASES, 0);
  snprintf(name_str, sizeof name_str, "%s-6-serie-frases-vazio.png", out2);
  write_out(name_str);

  // --- 7. SERIES with PARTIAL cache (3 of 13): holes in the curve, the state of
  //        an interrupted visit. Goes through T1 first so the module drops the
  //        season it already has in memory — repeating the SAME one redoes
  //        nothing, and that's how it should behave.
  cacheAudience(IMDB_SERIES, 2, 3);
  open_(0, SEC_SEASONS, 0);          // T1: sem cache, fica vazia
  focus.row = SEC_AUD_ARC; focus.column = 0;
  frames(30);
  focus.row = SEC_SEASONS; focus.column = 1;   // back to T2
  frames(30);
  focus.row = SEC_AUD_ARC; focus.column = 0;
  frames(120);
  snprintf(name_str, sizeof name_str, "%s-7-serie-arco-parcial.png", out2);
  write_out(name_str);

  // --- 11. NO AUDIENCE DATA: T1 has no cache and this capture has no Trakt key, so
  //         the bands say there's nothing to show. It's the state of someone
  //         opening the section on an install without credentials, and it's also
  //         what proves the HEIGHT FLOOR: the radar's header has to stay below
  //         the arc even with the arc empty. Without the floor, the previous
  //         capture showed "Drop-off radar" written over the curve.
  focus.row = SEC_SEASONS; focus.column = 0;   // T1: sem cache
  frames(3);
  focus.row = SEC_AUD_ARC; focus.column = 0;
  frames(120);
  snprintf(name_str, sizeof name_str, "%s-11-serie-aud-sem-dados.png", out2);
  write_out(name_str);

  // THE "Carregando…" STATE HAS NO CAPTURE OF ITS OWN HERE, and it's worth saying
  // why instead of leaving the hole unexplained.
  //
  // It's drawn by the SAME branch that capture 11 shows — series_audio.c's
  // `empty()`, which chooses between "Carregando…" and "Sem dados desta
  // temporada" depending on series_audio_loading(). What the wiring needs to
  // prove is that this line falls INSIDE the band and inside the reserved
  // height, and that's what 11 proves; the word itself belongs to the module and
  // is already in tests/series_audio_shot.sh.
  //
  // Fabricating the state here would require holding the thread, and holding the
  // thread requires network: with no cache and no key it is born and dies in the
  // same millisecond. We tried with the credential in art/trakt.txt and it did
  // NOT WORK — trakt_headers() wins over trakt_headers_public() when a
  // token exists, and that file's token is expired: the calls come back 401
  // quickly and the state that shows up is "no data", not loading. A test that
  // depends on a live token to capture a half-second state doesn't pay for what
  // it costs.

  // --- 8. MOVIE, focus on the QUOTES, populated — the high coverage is on the
  //        movie (11 of 14). No audience band: a movie has no season.
  cachePhrases(IMDB_MOVIE, 1);
  open_(1, SEC_PHRASES, 0);
  snprintf(name_str, sizeof name_str, "%s-8-filme-frases.png", out2);
  write_out(name_str);

  // --- 9. MOVIE, the SAME section with the last quote chosen: the light surface
  //        moves, the hairline around it disappears on both sides and the row
  //        PANS so the chosen quote doesn't end up below the fold.
  series_quotes_select(3);
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-9-filme-frases-fim.png", out2);
  write_out(name_str);

  // --- 10. MOVIE, focus on the CAST and the page pushed by hand to the quotes
  //         section: it's what you see BEFORE going down to it — the call.
  open_(1, SEC_CAST, 0);
  stopped = 1;
  scrollY = contentSec[SEC_PHRASES] - 260.0f;
  frames(40);
  snprintf(name_str, sizeof name_str, "%s-10-filme-chamada.png", out2);
  write_out(name_str);

  // --- 12. MOVIE, focus on the COMMENTS: the card at the new size, the second one
  //         in focus (light surface), long text cut before the footer.
  commentsOn = 1;
  open_(1, SEC_COMMENTS, 1);
  snprintf(name_str, sizeof name_str, "%s-12-filme-comentarios.png", out2);
  write_out(name_str);

  // --- 13. MOVIE, Related in focus: glass card with dynamic accent.
  // Uses OCEANO instead of the default white to compare with the Studios row.
  { char path_str[600]; FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dd);
    f = fopen(path_str, "w"); assert(f);
    fputs("selected_theme 2\n", f); fclose(f);
    settings_dir(dd); }
  extrasCardsOn = 1;
  open_(1, SEC_RELATED, 1);
  snprintf(name_str, sizeof name_str, "%s-13-filme-relacionados-accent.png", out2);
  write_out(name_str);

  // --- 14. SERIES, Studios in focus: glass surface in the active accent.
  open_(0, SEC_STUDIOS, 1);
  snprintf(name_str, sizeof name_str, "%s-14-serie-studios-accent.png", out2);
  write_out(name_str);

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
