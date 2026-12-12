// CAPTURE OF THE "TROCAR ARTE" SCREEN (#142) over the title page, without network.
//
// What it answers, and a logic test does not:
//   does the new circular show up at the end of the action row and does OK on it
//     open the screen?
//   do the 16:9 backdrop grid and the logo grid read as a choice, with Automatico
//     first and the mark on the current choice?
//   does walking through the thumbnails CHANGE THE PAGE'S BACKGROUND (the
//     preview) — and does Cor viva go along, since it reads the same art?
//   does OK save and does the page, once the screen is closed, draw the choice
//     (artehero's precedence end to end), and does reopening mark the right one?
//
// WITHOUT NETWORK: the title has no IMDb id ("ensaio:1"), so metahub, Apple
// TV and fanart.tv do not come in, and the TMDB thread does not even go out. The
// "from TMDB" thumbnails are package files injected by
// art_swap_test_candidate; the tabs, the focus and the preview are the real
// ones. extras.h is intercepted as in tests/detail_sections_shot.c so the page
// asks for nothing.
//
//   bash tests/art_swap_shot.sh /tmp/nuvio-trocaarte
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define extras_request            fx_request
#define extras_loading       fx_zero
#define extras_n_seasons     fx_zero
#define extras_n_comments    fx_zero
#define extras_n_comments_ep fx_zero
#define extras_n_related   fx_zero
#define extras_n_collection        fx_zero
#define extras_n_studios       fx_zero
#define extras_n_trailers       fx_zero
#define extras_rating_trakt       fx_zero
#include "../src/detail.c"
#include "data.h"
#include "art_choice.h"

void fx_request(const char *imdb, int series2, long tmdbId) { (void)imdb; (void)series2; (void)tmdbId; }
int fx_zero(void) { return 0; }

static CatItem items[1];
static SDL_Window *window;

static void build(void) {
  CatRow row_i;
  int i;
  memset(items, 0, sizeof items);
  memset(&row_i, 0, sizeof row_i);
  snprintf(items[0].title_text, sizeof items[0].title_text, "Filme de Ensaio");
  snprintf(items[0].imdb, sizeof items[0].imdb, "ensaio:1");
  snprintf(items[0].kind, sizeof items[0].kind, "movie");
  snprintf(items[0].genre_name, sizeof items[0].genre_name, "Filme · Ficção científica");
  snprintf(items[0].meta, sizeof items[0].meta, "1999 · 2 h 16 min");
  snprintf(items[0].synopsis, sizeof items[0].synopsis,
           "Sinopse de enchimento, comprida o bastante para o bloco de texto do "
           "heroi ficar com a altura que tem num titulo de verdade.");
  snprintf(items[0].backdrop, sizeof items[0].backdrop, "deploy/app/art/07.jpg");
  snprintf(items[0].logo, sizeof items[0].logo, "deploy/app/art/logo/07.png");
  items[0].rating = 87;
  for (i = 0; i < 6; i++) {
    snprintf(items[0].cast[i].name_str, sizeof items[0].cast[i].name_str, "Elenco %d", i + 1);
    snprintf(items[0].cast[i].role, sizeof items[0].cast[i].role, "Papel %d", i + 1);
  }
  items[0].nCast = 6;
  row_i.ini = 0; row_i.n = 1;
  snprintf(row_i.title_text, sizeof row_i.title_text, "Ensaio");
  snprintf(row_i.kind, sizeof row_i.kind, "movie");
  cat_set_all(items, 1, &row_i, 1);
}

static void write_out(const char *name_str) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(IMG_SavePNG(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", name_str, gfx_n_rect);
}

static void frames(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    tex_pump(4);
    detail_update(1.0f / 60.0f, SDL_GetTicks());
    txt_new_frame();
    tex_new_frame();
    gfx_new_frame();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    detail_draw(SDL_GetTicks());
    if (i < n - 1) SDL_GL_SwapWindow(window);
    SDL_Delay(4);
  }
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  detail_event(&e);
  e.type = SDL_KEYUP;
  detail_event(&e);
  frames(2);
}

static void openPage(void) {
  HomeItem hi;
  memset(&hi, 0, sizeof hi);
  hi.idx_ = 0;
  hi.rect.w = NV_SCREEN_W; hi.rect.h = NV_SCREEN_H;
  hi.title_text = items[0].title_text; hi.genre_name = items[0].genre_name; hi.meta = items[0].meta;
  detail_open(&hi);
  frames(120);
}

// OK on the LAST circular of the row, through the real path (detail_event).
static void openSwap(void) {
  level = 0;
  button = nButtons() - 1;
  assert(actionEm(button) == ACTION_ART);
  frames(10);
  keycode(SDLK_RETURN);
  assert(art_swap_is_open());
}

static void inject(void) {
  static const char *F[] = { "03", "12", "21", "30", "35", "16", "25", "33" };
  static const char *L[] = { "03", "12", "21", "05" };
  char u[128];
  int i;
  for (i = 0; i < 8; i++) {
    snprintf(u, sizeof u, "deploy/app/art/%s.jpg", F[i]);
    art_swap_test_candidate(0, u, i % 3 == 2 ? "TMDB · EN" : "TMDB");
  }
  for (i = 0; i < 4; i++) {
    snprintf(u, sizeof u, "deploy/app/art/logo/%s.png", L[i]);
    art_swap_test_candidate(1, u, i == 1 ? "TMDB · EN" : "TMDB");
  }
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-trocaarte";
  char name_str[600], abs[PATH_MAX];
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
  window = SDL_CreateWindow("Nuvio: trocar arte", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                            1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(window);
  gl = SDL_GL_CreateContext(window);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  assert(realpath("deploy/app/art", abs));
  gfx_icons_dir(abs);
  tex_start(64);
  settings_start();
  data_start("deploy/app/art");
  dd = data_dir();
  if (!dd || !strstr(dd, "nuvio-trocaarte-dados")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de apontar para a pasta temporaria "
                    "do teste (dados_dir = \"%s\")\n", dd ? dd : "");
    return 1;
  }
  // What main registers.
  hero_art_set_failed(tex_failed);
  hero_art_set_choice(art_pick_bg, art_pick_logo);
  art_pick_set_profile(1);

  build();
  openPage();
  snprintf(name_str, sizeof name_str, "%s-0-pagina.png", out2);
  write_out(name_str);

  openSwap();
  inject();
  assert(art_swap_n(0) == 9 && art_swap_n(1) == 5);
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-1-fundos-automatico.png", out2);
  write_out(name_str);

  // PREVIEW: three to the right, and the page's background is the thumbnail's.
  keycode(SDLK_RIGHT); keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-2-fundos-previa.png", out2);
  write_out(name_str);
  { const char *pv = art_swap_preview_bg();
    assert(pv && !strcmp(pv, "deploy/app/art/21.jpg"));
    assert(!strcmp(artOf(idx), "deploy/app/art/21.jpg")); }

  // SEGUNDA LINHA.
  keycode(SDLK_DOWN);
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-3-fundos-linha2.png", out2);
  write_out(name_str);

  // LOGOS TAB: up to the tabs, right, down, and one logo to the right.
  keycode(SDLK_UP); keycode(SDLK_UP); keycode(SDLK_RIGHT); keycode(SDLK_DOWN);
  keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-4-logos-previa.png", out2);
  write_out(name_str);
  assert(!art_swap_preview_bg());      // on the logos tab the background is the current one

  // OK ON THE LOGO: saves and closes.
  keycode(SDLK_RETURN);
  assert(!art_swap_is_open());
  assert(art_pick_logo("ensaio:1") && !strcmp(art_pick_logo("ensaio:1"), "deploy/app/art/logo/12.png"));

  // BACKGROUND: reopens, chooses the fourth and checks the page after the OK.
  openSwap();
  inject();
  keycode(SDLK_RIGHT); keycode(SDLK_RIGHT); keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);
  frames(60);
  keycode(SDLK_RETURN);
  assert(!art_swap_is_open());
  assert(art_pick_bg("ensaio:1") && !strcmp(art_pick_bg("ensaio:1"), "deploy/app/art/30.jpg"));
  frames(90);
  assert(!strcmp(artOf(idx), "deploy/app/art/30.jpg"));
  snprintf(name_str, sizeof name_str, "%s-5-pagina-escolhida.png", out2);
  write_out(name_str);

  // REOPENING: the focus starts on the current choice, with the mark.
  openSwap();
  inject();
  frames(90);
  snprintf(name_str, sizeof name_str, "%s-6-reaberta-marca.png", out2);
  write_out(name_str);

  // AUTOMATIC: everything comes back. Left to the first and OK.
  { int k; for (k = 0; k < 6; k++) keycode(SDLK_LEFT); }
  keycode(SDLK_RETURN);
  assert(art_pick_bg("ensaio:1") == NULL);
  frames(60);
  assert(!strcmp(artOf(idx), "deploy/app/art/07.jpg"));

  // VOLTAR NAO GRAVA NADA.
  openSwap();
  inject();
  keycode(SDLK_RIGHT);
  frames(30);
  keycode(SDLK_ESCAPE);
  assert(!art_swap_is_open());
  assert(art_pick_bg("ensaio:1") == NULL);
  printf("trocaarte_shot: tudo certo\n");

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
