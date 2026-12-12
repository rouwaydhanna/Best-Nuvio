// CAPTURE OF THE "Dinâmica" THEME (live color, live_color.h) on the home and on the
// title page, WITHOUT NETWORK: the art is deploy/app/art's, chosen by the color
// the extraction pulls from it (07 = dress red, 01 = turquoise sea, 28 = green
// woods). Two arts of opposite colors side by side are what prove the color
// FOLLOWS the title, and not just that it changed once.
//
// The frame loop is main.c's, in the order that matters: tex_pump, the
// updates, live_color_frame (ONCE, before drawing) and only then the drawing —
// which is what asks for the next frame's color.
#include "settings.h"
#include "hero_art.h"
#include "catalog.h"
#include "live_color.h"
#include "data.h"
#include "detail.h"
#include "gfx.h"
#include "home.h"
#include "layout.h"
#include "tex_cache.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "gl_compat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *name_str, *art_img; } TITLES[] = {
  { "O Diabo Veste Vermelho", "deploy/app/art/07.jpg" },
  { "A Ilha do Farol",        "deploy/app/art/01.jpg" },
  { "Mata Fechada",           "deploy/app/art/28.jpg" },
  { "Sofá no Deserto",        "deploy/app/art/00.jpg" },
  { "Preto e Branco",         "deploy/app/art/02.jpg" },
  { "Ensaio 6",               "deploy/app/art/05.jpg" },
};
#define NT (int)(sizeof TITLES / sizeof *TITLES)

static SDL_Window *window;
static const char *dirData;

static void write_out(const char *bmp) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  int y;
  assert(pix && s);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, bmp) == 0);
  SDL_FreeSurface(s);
  free(pix);
  { float r, g, b; settings_accent(&r, &g, &b);
    printf("captura: %s  acento=#%02x%02x%02x fundo=#%02x%02x%02x\n", bmp,
           (int)(r * 255 + .5f), (int)(g * 255 + .5f), (int)(b * 255 + .5f),
           (int)(NV_COLOR_BG_R * 255 + .5f), (int)(NV_COLOR_BG_G * 255 + .5f),
           (int)(NV_COLOR_BG_B * 255 + .5f)); }
}

static int detail, screenSettings;
static void frames(int n, const char *bmp) {
  int i;
  for (i = 0; i < n; i++) {
    Uint32 now = SDL_GetTicks();
    SDL_PumpEvents();
    tex_pump(8);
    if (screenSettings) settings_update(1.0f / 60.0f, now);
    else home_update(1.0f / 60.0f, now);
    if (detail) detail_update(1.0f / 60.0f, now);
    live_color_frame(1.0f / 60.0f, settings_color_live(), settings_color_logo(), settings_animations_reduced());
    txt_new_frame();
    tex_new_frame();
    gfx_new_frame();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    gfx_ambient(1.0f);
    if (screenSettings) settings_draw(now);
    else home_draw(now);
    if (detail) detail_draw(now);
    if (bmp && i == n - 1) write_out(bmp);
    SDL_GL_SwapWindow(window);
    SDL_Delay(16);
  }
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  if (screenSettings) { settings_event(&e); return; }
  if (detail) detail_event(&e); else home_event(&e);
  e.type = SDL_KEYUP;
  if (detail) detail_event(&e); else home_event(&e);
}

static int colorDaLogo = 0;   // V_ON: 0 = ligada
static void theme(int t) {
  char cam[700];
  FILE *a;
  snprintf(cam, sizeof cam, "%s/ajustes.txt", dirData);
  a = fopen(cam, "w");
  assert(a);
  // 12 Dinâmica, 13 stylized, 14 gradient, 15 immersive; language 0 = pt.
  fprintf(a, "idioma 0\nselected_theme %d\ntrailerHero 1\ncorDaLogoLocal %d\n", t, colorDaLogo);
  fclose(a);
  settings_dir(dirData);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-corviva";
  static CatItem items[NT];
  CatRow row_i;
  SDL_GLContext gl;
  char bmp[700], cache[700];
  int i;

  data_start("deploy/app/art");
  dirData = data_dir();
  if (!dirData || !strstr(dirData, "nuvio-corviva-shot")) {
    fprintf(stderr, "recuse: NUVIO_DADOS tem de ser a pasta temporaria do teste\n");
    return 1;
  }
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  window = SDL_CreateWindow("Nuvio: cor viva", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, 1920, 1080,
                            SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(window);
  gl = SDL_GL_CreateContext(window);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(192);
  hero_art_set_failed(tex_failed);
  snprintf(cache, sizeof cache, "%s/cache", dirData);
  tex_cache_dir(cache);
  gfx_icons_dir("deploy/app/art");
  theme(12);
  assert(home_start("deploy/app/art"));

  memset(items, 0, sizeof items);
  for (i = 0; i < NT; i++) {
    CatItem *c = &items[i];
    snprintf(c->imdb, sizeof c->imdb, "tt90000%02d", i);
    snprintf(c->kind, sizeof c->kind, "movie");
    snprintf(c->title_text, sizeof c->title_text, "%s", TITLES[i].name_str);
    snprintf(c->genre_name, sizeof c->genre_name, "Filme · Drama");
    snprintf(c->meta, sizeof c->meta, "2026 · 2 h 04 min");
    snprintf(c->synopsis, sizeof c->synopsis,
             "Sinopse de enchimento, comprida o bastante para ocupar as linhas "
             "que o destaque reserva para ela, como num titulo de verdade.");
    snprintf(c->backdrop, sizeof c->backdrop, "%s", TITLES[i].art_img);
    snprintf(c->backdropCatalog, sizeof c->backdropCatalog, "%s", c->backdrop);
    snprintf(c->poster, sizeof c->poster, "%s", TITLES[i].art_img);
    c->rating = 80 + i;
  }
  memset(&row_i, 0, sizeof row_i);
  snprintf(row_i.key2, sizeof row_i.key2, "ensaio_movie_top");
  snprintf(row_i.title_text, sizeof row_i.title_text, "Trending");
  snprintf(row_i.kind, sizeof row_i.kind, "movie");
  row_i.ini = 0; row_i.n = NT;
  cat_set_all(items, NT, &row_i, 1);
  frames(90, NULL);

  // Focus on the row, first card: the highlight is the focused card's.
  keycode(SDLK_DOWN);
  frames(120, NULL);
  snprintf(bmp, sizeof bmp, "%s-1-home-dinamica-vermelho.bmp", out2);
  frames(1, bmp);

  // One to the right: the sea. Half a transition (~250 ms after settling) and
  // the arrival.
  keycode(SDLK_RIGHT);
  frames(120, NULL);
  snprintf(bmp, sizeof bmp, "%s-2-home-dinamica-turquesa.bmp", out2);
  frames(1, bmp);

  // Fast scroll through four cards (one every 100 ms): the color can't flicker
  // in the middle — only the last one's, when the focus stops.
  { int k, r0 = live_color_retargets();
    for (k = 0; k < 3; k++) { keycode(SDLK_RIGHT); frames(6, NULL); }
    for (k = 0; k < 3; k++) { keycode(SDLK_LEFT);  frames(6, NULL); }
    printf("[shot] rolagem rapida: %d troca(s) de cor durante a rolagem\n",
           live_color_retargets() - r0);
    frames(120, NULL); }

  // Stylized, on the same title: the whole background gets the night blue.
  theme(13);
  frames(90, NULL);
  snprintf(bmp, sizeof bmp, "%s-3-home-estilizada-turquesa.bmp", out2);
  frames(1, bmp);
  keycode(SDLK_RIGHT);            // mata verde
  frames(120, NULL);
  snprintf(bmp, sizeof bmp, "%s-4-home-estilizada-verde.bmp", out2);
  frames(1, bmp);

  // Title page (stylized): opens the focused one.
  { HomeItem hi;
    assert(home_item_focused(&hi));
    detail_open(&hi);
    detail = 1;
    frames(150, NULL);
    snprintf(bmp, sizeof bmp, "%s-5-detalhe-estilizada-verde.bmp", out2);
    frames(1, bmp); }
  // Back, goes to the red and opens again.
  keycode(SDLK_ESCAPE);
  frames(60, NULL);
  detail = 0;
  frames(10, NULL);
  keycode(SDLK_LEFT); keycode(SDLK_LEFT);
  frames(120, NULL);
  { HomeItem hi;
    assert(home_item_focused(&hi));
    detail_open(&hi);
    detail = 1;
    frames(150, NULL);
    snprintf(bmp, sizeof bmp, "%s-6-detalhe-estilizada-vermelho.bmp", out2);
    frames(1, bmp); }
  // The same page with "Dinâmica" (highlight only): the background returns to #0D0D0D.
  theme(12);
  frames(90, NULL);
  snprintf(bmp, sizeof bmp, "%s-7-detalhe-dinamica-vermelho.bmp", out2);
  frames(1, bmp);

  // Settings, on the "Cor de destaque" row, with stylized: nobody asks for color
  // on this screen, so the last title's stays (the red from the page above).
  theme(13);
  detail = 0;
  screenSettings = 1;
  settings_start();
  frames(30, NULL);
  keycode(SDLK_ESCAPE);                       // coluna de secoes
  for (i = 0; i < 5; i++) keycode(SDLK_DOWN); // "Interface e conta"
  keycode(SDLK_RETURN);
  for (i = 0; i < 3; i++) keycode(SDLK_DOWN); // idioma, animacoes, resolucao -> tema
  frames(90, NULL);
  snprintf(bmp, sizeof bmp, "%s-8-ajustes-estilizada.bmp", out2);
  frames(1, bmp);

  // --- SECOND PART: titles with a LOGO (argv[2] = folder with <tt>-bg.jpg and
  //     <tt>-logo.png, metahub's). Without the folder, the capture stops here.
  if (argc > 2) {
    static const struct { const char *tt, *name_str; } WITH_LOGO[] = {
      { "tt0264464", "Prenda-me Se For Capaz" }, { "tt1517268", "Barbie" },
      { "tt0133093", "Matrix" }, { "tt1160419", "Duna" }, { "tt4574334", "Stranger Things" },
    };
    static CatItem it2[5];
    int n2 = 5;
    screenSettings = 0; detail = 0;
    memset(it2, 0, sizeof it2);
    for (i = 0; i < n2; i++) {
      CatItem *c = &it2[i];
      snprintf(c->imdb, sizeof c->imdb, "%s", WITH_LOGO[i].tt);
      snprintf(c->kind, sizeof c->kind, "movie");
      snprintf(c->title_text, sizeof c->title_text, "%s", WITH_LOGO[i].name_str);
      snprintf(c->genre_name, sizeof c->genre_name, "Filme · Drama");
      snprintf(c->meta, sizeof c->meta, "2002 · 2 h 21 min");
      snprintf(c->synopsis, sizeof c->synopsis, "Sinopse de enchimento, comprida o bastante para ocupar as linhas que o destaque reserva para ela.");
      snprintf(c->backdrop, sizeof c->backdrop, "%s/%s-bg.jpg", argv[2], WITH_LOGO[i].tt);
      snprintf(c->backdropCatalog, sizeof c->backdropCatalog, "%s", c->backdrop);
      snprintf(c->poster, sizeof c->poster, "%s", c->backdrop);
      snprintf(c->logo, sizeof c->logo, "%s/%s-logo.png", argv[2], WITH_LOGO[i].tt);
      c->rating = 81;
    }
    snprintf(row_i.key2, sizeof row_i.key2, "ensaio_logo");
    row_i.ini = 0; row_i.n = n2;
    cat_set_all(it2, n2, &row_i, 1);
    theme(14);
    frames(120, NULL);
    keycode(SDLK_UP); keycode(SDLK_UP); keycode(SDLK_DOWN);   // primeiro card
    { int k; for (k = 0; k < 6; k++) keycode(SDLK_LEFT); }
    frames(150, NULL);
    snprintf(bmp, sizeof bmp, "%s-9-home-gradiente-catchme.bmp", out2);
    frames(1, bmp);
    { HomeItem hi;
      assert(home_item_focused(&hi));
      detail_open(&hi); detail = 1;
      frames(150, NULL);
      snprintf(bmp, sizeof bmp, "%s-10-detalhe-gradiente-catchme.bmp", out2);
      frames(1, bmp);
      colorDaLogo = 1; theme(14);   // logo color OFF: back to the art
      frames(90, NULL);
      snprintf(bmp, sizeof bmp, "%s-11-detalhe-gradiente-catchme-sem-logo.bmp", out2);
      frames(1, bmp);
      colorDaLogo = 0; theme(15);   // imersiva
      frames(120, NULL);
      snprintf(bmp, sizeof bmp, "%s-12-detalhe-imersiva-catchme.bmp", out2);
      frames(1, bmp); }
    keycode(SDLK_ESCAPE);
    frames(60, NULL);
    detail = 0;
    frames(30, NULL);
    snprintf(bmp, sizeof bmp, "%s-13-home-imersiva-catchme.bmp", out2);
    frames(1, bmp);
    keycode(SDLK_RIGHT);          // Barbie
    frames(150, NULL);
    snprintf(bmp, sizeof bmp, "%s-14-home-imersiva-barbie.bmp", out2);
    frames(1, bmp);
    keycode(SDLK_RIGHT);          // Matrix
    frames(150, NULL);
    snprintf(bmp, sizeof bmp, "%s-15-home-imersiva-matrix.bmp", out2);
    frames(1, bmp);
    { HomeItem hi;
      assert(home_item_focused(&hi));
      detail_open(&hi); detail = 1;
      frames(150, NULL);
      snprintf(bmp, sizeof bmp, "%s-16-detalhe-imersiva-matrix.bmp", out2);
      frames(1, bmp); }
    keycode(SDLK_ESCAPE); frames(60, NULL); detail = 0; frames(10, NULL);
    keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);   // Stranger Things
    frames(150, NULL);
    { HomeItem hi;
      assert(home_item_focused(&hi));
      detail_open(&hi); detail = 1;
      frames(150, NULL);
      snprintf(bmp, sizeof bmp, "%s-17-detalhe-imersiva-stranger.bmp", out2);
      frames(1, bmp); }
  }

  live_color_write_if_need(1);
  tex_end();
  txt_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
