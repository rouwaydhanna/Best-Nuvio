// CAPTURE OF THE SEASON AND EPISODE ROWS on the title page, with no network at
// all.
//
// WHY THIS CAPTURE EXISTS, and tests/detail_sections_shot.c isn't enough: that
// one looks at the BOTTOM sections (audience and quotes) and pins a single
// series, fully aired and with no history. What decides the quality of the two
// top rows are exactly the states it doesn't have:
//
//   a season with episodes that HAVEN'T AIRED YET — the card draws them the
//     same as an episode you just haven't watched, and the list invites opening
//     something that doesn't exist;
//   a WHOLE season watched, and another with NOTHING watched — the two extremes
//     of the season's progress line;
//   the history that DIDN'T ARRIVE, which is different from "nothing watched"
//     and can't be drawn as zero (watched_ep_state returns -1, see watched_ep.h);
//   a season of 24 episodes, where the row really scrolls;
//   a MOVIE, which has neither season nor episode and where both rows must
//     disappear entirely.
//
// THE FLOOR IS THE WORK'S ART AT 15%, and not a flat black. The test items
// carry `backdrop`, so detail.c follows the real path (drawArtDetail with
// `1 - 0.85 * pg`). A capture on a flat background approves a veil, translucent
// badge and progress bar that on the TV appear over a face — it has already
// happened in this repository.
//
// NO NETWORK: extras.h is intercepted by #define before the include of
// detail.c (same recipe as tests/detail_sections_shot.c). The watched map comes
// from the REAL module (watched_ep.c), seeded here by watched_ep_set — the same
// path Trakt's reading uses, just without Trakt.
//
//   bash tests/detail_eps_shot.sh /tmp/nuvio-deteps
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// --- INTERCEPTION OF extras.h -----------------------------------------------
// Only what the season and episode rows query. The rest of the module stays
// on; these names are swapped BEFORE the include, so the swap applies to
// detail.c and nothing else.
#define extras_request             fx_request
#define extras_loading        fx_loading
#define extras_n_seasons      fx_n_seasons
#define extras_season_number  fx_season_number
#define extras_n_eps             fx_n_eps
#define extras_ep_number         fx_ep_number
#define extras_ep_rating           fx_ep_rating
#define extras_n_comments     fx_n_comments
#define extras_n_comments_ep  fx_n_comments_ep
#define extras_n_related    fx_n_related
#define extras_n_collection         fx_n_collection
#define extras_n_studios        fx_n_studios
#define extras_n_trailers        fx_n_trailers
#define extras_trailer_yt        fx_trailer_yt
#define extras_trailer_name      fx_trailer_name
#define extras_trailer_thumbnail fx_trailer_thumbnail
#define extras_rating_trakt        fx_rating_trakt
#define extras_ep_watched          fx_ep_watched
#define extras_progress_ready  fx_progress_ready
#define extras_progress_series   fx_progress_series
#define extras_next_episode  fx_next_episode
#define extras_schedule_season  fx_schedule_season
#define extras_schedule_episode   fx_schedule_episode
#define extras_schedule_data       fx_schedule_data
#define extras_schedule_status     fx_schedule_status

// --- BLUR SPY (#133) --------------------------------------------------------
// gfx_blurred is swapped only inside detail.c: the spy notes WHICH art the
// page asked for blurred and forwards to the real module (gfx.c), which
// generates the real copy on the GL — the capture shows the result, the spy
// proves the rule.
#define gfx_blurred fx_blurred

#include "../src/detail.c"

#undef gfx_blurred
GLuint gfx_blurred(GLuint src, const char *key2);
#define FX_DESF_MAX 64
static char fxDesf[FX_DESF_MAX][160];
static int  fxDesfN, fxDesfOk;
GLuint fx_blurred(GLuint src, const char *key2) {
  GLuint t = gfx_blurred(src, key2);
  int i;
  if (t) fxDesfOk++;
  for (i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], key2 ? key2 : "")) break;
  if (i == fxDesfN && fxDesfN < FX_DESF_MAX)
    snprintf(fxDesf[fxDesfN++], sizeof fxDesf[0], "%s", key2 ? key2 : "");
  return t;
}
static int fxDesfAsked(const char *key2) {
  for (int i = 0; i < fxDesfN; i++) if (!strcmp(fxDesf[i], key2)) return 1;
  return 0;
}

#include "data.h"

// --- THE TEST SERIES ---------------------------------------------------------
//
// T1: 10 episodes from 2024, all aired.
// T2: 12 episodes from 2025, all aired.
// T3: 24 WEEKLY episodes from 2026 — the long season, airing: from E12 on it
//     hasn't aired yet, and that's what the TMDB schedule publishes
//     (next_episode_to_air = T3E12).
//
// THE ASSEMBLY'S CONSISTENCY IS PART OF THE TEST. This file's first version put
// the next episode in T2 AND gave T3 past dates — a series that still has T2 to
// air can't have T3 on air, and the capture showed the result: 24 cards with
// "ESTREIA" and the watched badge on the same card. The defect was in the
// assembly, not the drawing, but it only showed up because the photo was
// looked at.
#define IMDB_SERIES "tt0903747"
#define IMDB_MOVIE "tt0133093"

#define T1_N 10
#define T2_N 12
#define T3_N 24
#define T3_NEXT_EP 12         // first UNAIRED one of T3

static const int TEMP_NUM[3] = { 1, 2, 3 };
static const int TEMP_N[3]   = { T1_N, T2_N, T3_N };

// Estado do duble, trocado entre capturas.
static int scheduleOn = 1;   // did TMDB answer with next_episode_to_air?
static int progVis, progDisp;  // extras_progress_series

void fx_request(const char *imdb, int series2, long tmdbId) {
  (void)imdb; (void)series2; (void)tmdbId;
}
int fx_loading(void)       { return 0; }
int fx_n_comments(void)    { return 0; }
int fx_n_comments_ep(void) { return 0; }
int fx_n_related(void)   { return 0; }
int fx_n_collection(void)        { return 0; }
int fx_n_studios(void)       { return 0; }
int fx_rating_trakt(void)       { return 82; }

static int ehSeriesOfRehearsal(void) {
  const CatItem *ci = cat_item(idx);
  return ci && !strcmp(ci->imdb, IMDB_SERIES);
}
// SERIES TRAILERS (#123): the row the series layout didn't have. The first is
// the most recent season's, as extras.c orders it.
static int trailersOn;
static const char *const TR_NAME[] = {
  "Season 3 Official Trailer", "Season 2 Teaser", "Season 1 Official Trailer" };
static const char *const TR_MINI[] = {
  "deploy/app/art/27.jpg", "deploy/app/art/07.jpg", "deploy/app/art/03.jpg" };
// Movie too: the row is the same in both layouts, and so is the focus on it.
int fx_n_trailers(void) { return trailersOn ? 3 : 0; }
const char *fx_trailer_yt(int i) { return (i >= 0 && i < fx_n_trailers()) ? "s3TrailerEN" : ""; }
const char *fx_trailer_name(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_NAME[i] : ""; }
const char *fx_trailer_thumbnail(int i) { return (i >= 0 && i < fx_n_trailers()) ? TR_MINI[i] : ""; }

int fx_n_seasons(void) { return ehSeriesOfRehearsal() ? 3 : 0; }
int fx_season_number(int t) {
  return (t >= 0 && t < 3) ? TEMP_NUM[t] : 0;
}
int fx_n_eps(int t) {
  if (!ehSeriesOfRehearsal() || t < 0 || t >= 3) return 0;
  return TEMP_N[t];
}
int fx_ep_number(int t, int i) { (void)t; return i + 1; }
// Plausible and VARIED ratings — the card shows the "Trakt 8.1" badge only when
// there is a rating. An unaired episode has no rating, and it's the double that
// has to say so: inventing 7.8 for an episode that hasn't aired would be the
// defect the capture exists to catch.
int fx_ep_rating(int t, int i) {
  if (t == 2 && i + 1 >= T3_NEXT_EP && scheduleOn) return 0;
  return 74 + ((i * 3 + t * 5) % 16);
}

// Trakt's map lives in watched_ep.c in this test; extras_ep_watched is the OLD
// source and keeps answering "don't know" so it doesn't compete with it.
int fx_ep_watched(int season, int episode2) { (void)season; (void)episode2; return 0; }
int fx_progress_ready(void) { return 0; }
int fx_next_episode(int *t, int *e) { (void)t; (void)e; return 0; }
int fx_progress_series(int *watchedEp, int *shown) {
  if (progDisp <= 0) return 0;
  if (watchedEp) *watchedEp = progVis;
  if (shown) *shown = progDisp;
  return 1;
}

// THE SCHEDULE: TMDB says which is the NEXT episode to premiere. It's the only
// "hasn't aired yet" signal the page has without spending any request — see the
// note in drawEpisode.
int fx_schedule_season(void) { return scheduleOn && ehSeriesOfRehearsal() ? 3 : 0; }
int fx_schedule_episode(void)  { return scheduleOn && ehSeriesOfRehearsal() ? T3_NEXT_EP : 0; }
const char *fx_schedule_data(void) {
  return scheduleOn && ehSeriesOfRehearsal() ? "2026-09-23" : "";
}
const char *fx_schedule_status(void) {
  return ehSeriesOfRehearsal() ? "returning series" : "Released";
}

// --- CATALOGO DE ENSAIO ------------------------------------------------------

static CatItem items[2];
static CatEp   episodes[T1_N + T2_N + T3_N];

// Dates spelled out, as Cinemeta delivers them after desc_data_long. T3 airs
// on Tuesdays: the first eleven have already passed (today is 17/09/2026) and
// from E12 on they're in the future — the same boundary the schedule publishes.
static const char *DATA_T3[T3_N] = {
  "7 de julho de 2026",       "14 de julho de 2026",
  "21 de julho de 2026",      "28 de julho de 2026",
  "4 de agosto de 2026",      "11 de agosto de 2026",
  "18 de agosto de 2026",     "25 de agosto de 2026",
  "1 de setembro de 2026",    "8 de setembro de 2026",
  "15 de setembro de 2026",   "23 de setembro de 2026",
  "30 de setembro de 2026",   "6 de outubro de 2026",
  "13 de outubro de 2026",    "20 de outubro de 2026",
  "27 de outubro de 2026",    "3 de novembro de 2026",
  "10 de novembro de 2026",   "17 de novembro de 2026",
  "24 de novembro de 2026",   "1 de dezembro de 2026",
  "8 de dezembro de 2026",    "15 de dezembro de 2026"
};

static const char *SYNOPSIS_REHEARSAL =
  "Sinopse de enchimento do episodio, comprida o bastante para ocupar as tres "
  "linhas que o card reserva e mostrar onde o bloco corta, que e o unico jeito "
  "de julgar se o rodape ainda respira.";

static void buildCatalog(void) {
  CatRow row_i;
  int i, t, n = 0;
  memset(items, 0, sizeof items);
  memset(episodes, 0, sizeof episodes);
  memset(&row_i, 0, sizeof row_i);

  snprintf(items[0].title_text, sizeof items[0].title_text, "Série de Ensaio");
  snprintf(items[0].imdb, sizeof items[0].imdb, IMDB_SERIES);
  snprintf(items[0].kind, sizeof items[0].kind, "series");
  snprintf(items[0].genre_name, sizeof items[0].genre_name,
           "Programa de TV · Drama · Suspense");
  snprintf(items[0].meta, sizeof items[0].meta, "2024 · 3 temporadas");
  snprintf(items[0].synopsis, sizeof items[0].synopsis,
           "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
           "que o heroi reserva para ela e empurrar a pilha de meta para a "
           "base da tela, como acontece num titulo de verdade.");
  snprintf(items[0].age_rating, sizeof items[0].age_rating, "16");
  snprintf(items[0].country, sizeof items[0].country, "Brazil");
  // THE REAL FLOOR: the work's art, which detail.c fades to 15%. See the top.
  snprintf(items[0].backdrop, sizeof items[0].backdrop, "deploy/app/art/03.jpg");
  items[0].rating = 89;
  for (t = 0; t < 3; t++) items[0].seasons[t] = TEMP_NUM[t];
  items[0].nSeasons = 3;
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
           "Sinopse de enchimento do filme, comprida o bastante para o bloco de "
           "texto do heroi ficar com a altura que tem num titulo de verdade.");
  snprintf(items[1].age_rating, sizeof items[1].age_rating, "14");
  snprintf(items[1].country, sizeof items[1].country, "United States");
  snprintf(items[1].backdrop, sizeof items[1].backdrop, "deploy/app/art/07.jpg");
  items[1].rating = 87;
  for (i = 0; i < 6; i++) {
    snprintf(items[1].cast[i].name_str, sizeof items[1].cast[i].name_str,
             "Elenco de Ensaio %d", i + 1);
    snprintf(items[1].cast[i].role, sizeof items[1].cast[i].role,
             "Papel %d", i + 1);
  }
  items[1].nCast = 6;

  // NUVIO_SHOT_EN=1: the hero capture goes into the release notes in English.
  // The title becomes the package ART's (27.jpg is Locke & Key's), with a short
  // synopsis written here, instead of a test name in Portuguese over another
  // work's art.
  { const char *en = getenv("NUVIO_SHOT_EN");
    if (en && *en == '1') {
      snprintf(items[0].title_text, sizeof items[0].title_text, "Locke & Key");
      snprintf(items[0].genre_name, sizeof items[0].genre_name, "TV Show · Drama · Fantasy");
      snprintf(items[0].meta, sizeof items[0].meta, "2020 · 3 seasons");
      snprintf(items[0].synopsis, sizeof items[0].synopsis,
               "After a family tragedy, three siblings move into their "
               "ancestral home and find magical keys hidden in its walls, "
               "each one unlocking a different power and a darker secret.");
      snprintf(items[0].age_rating, sizeof items[0].age_rating, "14");
      snprintf(items[0].country, sizeof items[0].country, "United States");
      snprintf(items[0].backdrop, sizeof items[0].backdrop, "deploy/app/art/27.jpg");
      items[0].rating = 73;
    } }

  row_i.ini = 0; row_i.n = 2;
  snprintf(row_i.title_text, sizeof row_i.title_text, "Ensaio");
  snprintf(row_i.kind, sizeof row_i.kind, "series");
  cat_set_all(items, 2, &row_i, 1);

  for (t = 0; t < 3; t++) {
    for (i = 0; i < TEMP_N[t]; i++) {
      CatEp *e = &episodes[n++];
      e->season = TEMP_NUM[t];
      e->episode2  = i + 1;
      snprintf(e->name_str, sizeof e->name_str, "Título do episódio %d", i + 1);
      snprintf(e->duration, sizeof e->duration, "%d min", 42 + (i % 7));
      snprintf(e->synopsis, sizeof e->synopsis, "%s", SYNOPSIS_REHEARSAL);
      if (t == 2) snprintf(e->data, sizeof e->data, "%s", DATA_T3[i]);
      else snprintf(e->data, sizeof e->data, "%d de março de %d",
                    1 + (i % 28), 2024 + t);
    }
  }
  cat_set_episodes(0, episodes, n);
}

// --- WATCHED MAP -------------------------------------------------------------
// Through the REAL module. `ate` = how many of the season's episodes are marked
// as watched; the others go in as EXPLICIT 0, which is what Trakt's reading does
// (watched_ep_read_progress writes both states). Not calling this function for a
// series leaves the map at "don't know", which is the fourth state and has its
// own capture.
static void seed(int season, int nEps, int until) {
  int i;
  for (i = 1; i <= nEps; i++)
    watched_ep_set(IMDB_SERIES, season, i, i <= until);
}

// --- CAPTURA -----------------------------------------------------------------

static SDL_Window *window;
// Hidden window and drawing into an FBO (explorar_shot's pattern): nothing
// appears on the screen of whoever runs it.
static GLuint fbo, fboTex;

static void write_out(const char *name_str) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glFinish();
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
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
// frame, and tex.c is still decoding the background art. Repeating is what the
// device does in the screen's first frames.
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
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_draw(SDL_GetTicks());
  }
}

// Opens the page for item `i` and leaves the focus on SEASON `tc` (column of the
// seasons row). detail_update rewrites `temporada` from the column every
// frame, so pinning the variable is useless — the focus is what chooses.
static void open_(int i, int tc) {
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
  focus.row = SEC_SEASONS;
  focus.column = tc;
  frames(120);
}

// Goes down to the episodes row, on the requested column.
static void nodesEpisodes(int col) {
  focus.row = SEC_EPISODES;
  focus.column = col;
  frames(120);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-deteps";
  char name_str[600];
  SDL_GLContext gl;

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  window = SDL_CreateWindow("Nuvio: temporadas e episodios", 0, 0, 64, 64,
                            SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(window);
  gl = SDL_GL_CreateContext(window);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(16);
  gfx_icons_dir("deploy/app/art");   // the watched card's check is an icon (#74)
  settings_start();
  data_start("deploy/app/art");
  // IN PORTUGUESE, and not the factory default. `valor[AJ_LANG]` is born at 1
  // (English) and the capture came out with "Season 2 / EPISODE 9 / Cast & Crew"
  // — what needs judging here is the width of the phrases the owner sees on his
  // TV, and those are the Portuguese ones, which are the long ones ("ainda não
  // exibidos" against "not aired yet"). Writing the file and calling settings_dir
  // is the module's real path; there is no API to pin an option from outside.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", data_dir());
    f = fopen(cam, "w");
    assert(f);
    fprintf(f, "idioma 0\n");
    fclose(f);
    settings_dir(data_dir()); }

  buildCatalog();

  // --- 1. HISTORY DIDN'T ARRIVE. Nothing was seeded: watched_ep_state returns -1
  //        for everything. No check, and the season can't claim "0 watched".
  progVis = progDisp = 0;
  open_(0, 0);
  snprintf(name_str, sizeof name_str, "%s-1-t1-sem-historico.png", out2);
  write_out(name_str);

  // --- 2. NOTHING WATCHED, but KNOWN: the map exists and says 0. A different state.
  seed(1, T1_N, 0);
  seed(2, T2_N, 0);
  seed(3, T3_N, 0);
  progVis = 0; progDisp = T1_N + T2_N + (T3_NEXT_EP - 1);
  open_(0, 0);
  snprintf(name_str, sizeof name_str, "%s-2-t1-nada-visto.png", out2);
  write_out(name_str);

  // --- 3. TEMPORADA INTEIRA VISTA.
  seed(1, T1_N, T1_N);
  progVis = T1_N; progDisp = T1_N + T2_N + (T3_NEXT_EP - 1);
  open_(0, 0);
  snprintf(name_str, sizeof name_str, "%s-3-t1-tudo-visto.png", out2);
  write_out(name_str);

  // --- 4. THE LONG SEASON IS AIRING, with the focus ON THE SEASON: the line above
  //        the pills must give all three counts at once.
  seed(3, T3_N, T3_NEXT_EP - 1);      // everything that has already aired, watched
  progVis = T1_N + (T3_NEXT_EP - 1); progDisp = T1_N + T2_N + (T3_NEXT_EP - 1);
  open_(0, 2);
  snprintf(name_str, sizeof name_str, "%s-4-t3-temporada-em-exibicao.png", out2);
  write_out(name_str);

  // --- 5. THE SAME T3 with the focus ON THE BOUNDARY: the last aired and the first
  //        unaired, side by side. It's the comparison that decides whether the
  //        mark works — a single card never proves a difference.
  nodesEpisodes(T3_NEXT_EP - 2);
  snprintf(name_str, sizeof name_str, "%s-5-t3-fronteira-exibido-e-nao.png", out2);
  write_out(name_str);

  // --- 6. And the first UNAIRED one in FOCUS: the white ring over a card the
  //        person can't open is the most dangerous case of the batch.
  nodesEpisodes(T3_NEXT_EP - 1);
  snprintf(name_str, sizeof name_str, "%s-6-t3-nao-exibido-focado.png", out2);
  write_out(name_str);

  // --- 7. SCHEDULE ABSENT (TMDB didn't answer, or the series has no published next
  //        episode). The page MUST NOT guess: the same cards go back to being
  //        ordinary episodes, and that's right — asserting "unaired" without a
  //        source is the defect PRODUCT.md forbids.
  scheduleOn = 0;
  open_(0, 2);
  nodesEpisodes(T3_NEXT_EP - 2);
  snprintf(name_str, sizeof name_str, "%s-7-t3-sem-agenda.png", out2);
  write_out(name_str);
  scheduleOn = 1;

  // --- 8. T2, a WHOLE season on air and half watched: the common case, with no
  //        "unaired" clause at all.
  seed(2, T2_N, 5);
  progVis = T1_N + 5 + (T3_NEXT_EP - 1);
  open_(0, 1);
  snprintf(name_str, sizeof name_str, "%s-8-t2-metade-vista.png", out2);
  write_out(name_str);

  // --- 9. T3 in the MIDDLE of the row: with 24 cards it really scrolls, and the
  //        watched check and the premiere mark have to follow the scroll.
  open_(0, 2);
  nodesEpisodes(15);
  snprintf(name_str, sizeof name_str, "%s-9-t3-meio-da-fileira.png", out2);
  write_out(name_str);

  // --- 10. MOVIE: neither season nor episode. Both rows disappear and the page
  //         stacks the movie's own sections.
  open_(1, 0);
  focus.row = SEC_CAST; focus.column = 0;
  frames(120);
  snprintf(name_str, sizeof name_str, "%s-10-filme.png", out2);
  write_out(name_str);

  // --- 13. SERIES WITH TRAILERS (#123): the row stacked below the cast, with the
  //         "Trailers" header, and the focus on the first card.
  trailersOn = 1;
  open_(0, 2);
  focus.row = SEC_TRAILERS; focus.column = 0;
  frames(150);
  snprintf(name_str, sizeof name_str, "%s-13-serie-trailers.png", out2);
  write_out(name_str);
  // --- 14. THE SAME series back on the episodes: seasons and episodes in the
  //         usual place with the new row down below.
  nodesEpisodes(3);
  snprintf(name_str, sizeof name_str, "%s-14-serie-trailers-episodios.png", out2);
  write_out(name_str);
  // --- 15. MOVIE WITH TRAILERS, focus on the SECOND card: the highlight ring must
  //         appear only on it, and the first stays at rest.
  open_(1, 0);
  focus.row = SEC_TRAILERS; focus.column = 1;
  frames(150);
  snprintf(name_str, sizeof name_str, "%s-15-filme-trailers.png", out2);
  write_out(name_str);
  trailersOn = 0;

  // --- 11. HERO BUTTONS IN THE HIGHLIGHT COLOR (20/09/2026: "no button is getting
  //         the accent color"). Violet is DARK: the ink over it must come out
  //         WHITE; on 12, light crimson, dark ink.
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", data_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 3\n"); fclose(f);   // in English: it's the release notes capture
    settings_dir(data_dir()); }
  open_(0, 0);
  level = 0; button = 0; frames(120);
  snprintf(name_str, sizeof name_str, "%s-11-hero-violeta-primario.png", out2);
  write_out(name_str);
  button = 1; frames(120);
  snprintf(name_str, sizeof name_str, "%s-11-hero-violeta-circular.png", out2);
  write_out(name_str);
  { char cam[600]; FILE *f;
    snprintf(cam, sizeof cam, "%s/ajustes.txt", data_dir());
    f = fopen(cam, "w"); assert(f);
    fprintf(f, "idioma 1\nselected_theme 7\n"); fclose(f);
    settings_dir(data_dir()); }
  button = 0; frames(60);
  snprintf(name_str, sizeof name_str, "%s-12-hero-dourado-primario.png", out2);
  write_out(name_str);
  // --- 12b. SHUFFLE (2026-12-07): the last circular on a series, focused.
  button = nButtons() - 1; frames(120);
  snprintf(name_str, sizeof name_str, "%s-12b-serie-aleatorio.png", out2);
  write_out(name_str);
  button = 0;

  // --- 16/17. TRAILERS IN ENGLISH with crimson highlight (theme 7): the ring
  //            follows the chosen color, not the factory white.
  trailersOn = 1;
  open_(0, 2);
  focus.row = SEC_TRAILERS; focus.column = 0;
  frames(150);
  snprintf(name_str, sizeof name_str, "%s-16-serie-trailers-en.png", out2);
  write_out(name_str);
  open_(1, 0);
  focus.row = SEC_TRAILERS; focus.column = 1;
  frames(150);
  snprintf(name_str, sizeof name_str, "%s-17-filme-trailers-en.png", out2);
  write_out(name_str);
  trailersOn = 0;

  // --- 18/19. BLUR UNWATCHED (#133). The setting existed on the screen and on the
  //            account and NOTHING read it: the card came out sharp on every
  //            platform. T2 gets a different still per episode (the spy
  //            identifies the card by the art) and is watched up to E5, as in
  //            step 8.
  //            18 = setting off: nothing asked blurred, sharp cards.
  //            19 = on: E1..E5 (watched, with check) sharp; from E6 on
  //                 blurred.
  { int t2ini = T1_N, k;
    static char stills[T2_N][64];
    for (k = 0; k < T2_N; k++) {
      snprintf(stills[k], sizeof stills[k], "deploy/app/art/ep/%s_1_%02d.jpg",
               k < 8 ? "00" : "01", k < 8 ? k + 1 : k - 7);
      snprintf(episodes[t2ini + k].thumb, sizeof episodes[0].thumb, "%s", stills[k]);
    }
    cat_set_episodes(0, episodes, T1_N + T2_N + T3_N);
    seed(2, T2_N, 5);
    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", data_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma 0\nblurUnwatchedEpisodes 1\n"); fclose(f);
      settings_dir(data_dir()); }
    assert(!settings_blur_not_watched());
    fxDesfN = fxDesfOk = 0;
    open_(0, 1);
    nodesEpisodes(4);
    snprintf(name_str, sizeof name_str, "%s-18-t2-desfoque-desligado.png", out2);
    write_out(name_str);
    assert(fxDesfN == 0);

    { char cam[600]; FILE *f;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", data_dir());
      f = fopen(cam, "w"); assert(f);
      fprintf(f, "idioma 0\nblurUnwatchedEpisodes 0\n"); fclose(f);
      settings_dir(data_dir()); }
    assert(settings_blur_not_watched());
    fxDesfN = fxDesfOk = 0;
    open_(0, 1);
    nodesEpisodes(4);
    snprintf(name_str, sizeof name_str, "%s-19-t2-desfoque-nao-assistidos.png", out2);
    write_out(name_str);
    // Vistos: nunca pedidos desfocados.
    for (k = 0; k < 5; k++)
      if (fxDesfAsked(stills[k])) {
        printf("FAILED: watched E%d was blurred\n", k + 1);
        return 1;
      }
    // Unwatched on screen (focus on E5 leaves E6 and E7 to the right): blurred.
    if (!fxDesfAsked(stills[5]) || !fxDesfAsked(stills[6])) {
      printf("FAILED: unwatched E6/E7 came out sharp (%d arts requested)\n", fxDesfN);
      return 1;
    }
    // And the copy really exists on the GL, not just the request.
    if (fxDesfOk == 0) { printf("FAILED: gfx_desfocado never returned a texture\n"); return 1; }
    printf("blur: %d arts blurred, %d draws with the copy ready\n",
           fxDesfN, fxDesfOk);
  }


  // --- 20. HOLD OK ON AN EPISODE CARD (2026-12-07): the ring fills on the card
  //         while OK is down and the watched menu opens AT the threshold, not
  //         on release. The release afterwards must not choose anything.
  { SDL_Event ev; Uint32 t0;
    open_(0, 0);
    nodesEpisodes(2);
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_RETURN;
    detail_event(&ev);
    t0 = SDL_GetTicks();
    while (SDL_GetTicks() - t0 < 470) { frames(1); SDL_Delay(8); }
    assert(!episodes_menu_is_open());
    snprintf(name_str, sizeof name_str, "%s-20a-segurando-episodio.png", out2);
    write_out(name_str);
    // (Saving the PNG above can take longer than the whole hold: run frames
    // until the threshold.)
    { int nq; for (nq = 0; nq < 200 && !episodes_menu_is_open(); nq++) { frames(1); SDL_Delay(8); } }
    if (SDL_GetTicks() - t0 < NV_HOLD_MS) { printf("FAILED: menu opened before the threshold\n"); return 1; }
    if (!episodes_menu_is_open()) { printf("FAILED: menu didn't open at the threshold\n"); return 1; }
    frames(1);
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 90) { frames(1); SDL_Delay(8); } }
    snprintf(name_str, sizeof name_str, "%s-20b-menu-abrindo.png", out2);
    write_out(name_str);
    // Auto-repeat while still held: ignored. Then the release.
    ev.key.repeat = 1; detail_event(&ev);
    ev.type = SDL_KEYUP; ev.key.repeat = 0; detail_event(&ev);
    if (!episodes_menu_is_open()) { printf("FAILED: releasing closed/picked in the menu\n"); return 1; }
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 600) { frames(1); SDL_Delay(8); } }
    snprintf(name_str, sizeof name_str, "%s-20c-menu-aberto.png", out2);
    write_out(name_str);
    memset(&ev, 0, sizeof ev);
    ev.type = SDL_KEYDOWN; ev.key.keysym.sym = SDLK_DOWN; detail_event(&ev);
    { Uint32 t1 = SDL_GetTicks(); while (SDL_GetTicks() - t1 < 60) { frames(1); SDL_Delay(8); } }
    snprintf(name_str, sizeof name_str, "%s-20d-menu-foco-andando.png", out2);
    write_out(name_str);
    ev.key.keysym.sym = SDLK_ESCAPE; detail_event(&ev);
    frames(60);
    // A short tap after a cancelled hold (arrow while held) does not open it.
    ev.key.keysym.sym = SDLK_RETURN; detail_event(&ev);
    ev.key.keysym.sym = SDLK_RIGHT; detail_event(&ev);
    t0 = SDL_GetTicks();
    while (SDL_GetTicks() - t0 < NV_HOLD_MS + 100) { frames(1); SDL_Delay(8); }
    if (episodes_menu_is_open()) { printf("FAILED: arrow didn't cancel the hold\n"); return 1; }
    printf("segurar episodio: ok\n");
  }

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
