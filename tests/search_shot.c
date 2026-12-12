// SEARCH CAPTURES, without depending on the network response.
//
// The test exists to look from couch distance: active field, grid focus,
// cursor, Discover on the empty field and the no-results state after two letters. The real list is asynchronous and is left
// for the manual test on the device; here what matters is the interaction shell.
#include "search.h"
#include "discover.h"
#include "catalog.h"
#include "recent_searches.h"
#include "data.h"
#include "settings.h"
#include "rail_shot.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *window;
static int emExplore;
static int framesCapture = 45;

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  search_event(&e);
}

static void frame_(void) {
  SDL_PumpEvents();
  txt_new_frame();
  tex_new_frame();
  tex_pump(12);
  gfx_new_frame();
  if (emExplore) discover_update(1.0f / 60.0f, SDL_GetTicks());
  else search_update(1.0f / 60.0f, SDL_GetTicks());
  if (rail_shot_on()) menu_update(1.0f / 60.0f, SDL_GetTicks());
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  if (emExplore) discover_draw(SDL_GetTicks(), 1);
  else search_draw(SDL_GetTicks());
  rail_shot_draw(emExplore ? MENU_DISCOVER : MENU_FETCH);
  SDL_GL_SwapWindow(window);
}

static void capture(const char *name_str) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int i, y;
  assert(pix);
  rail_shot_apply();
  for (i = 0; i < framesCapture; i++) frame_();
  frame_();
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  assert(SDL_SaveBMP(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s\n", name_str);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-busca";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[600];
  SDL_GLContext gl;
  if (!dir || !*dir) return 2;
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  window = SDL_CreateWindow("Nuvio: revisao da Busca", SDL_WINDOWPOS_CENTERED,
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
  tex_start(96);
  gfx_icons_dir("deploy/app/art");
  data_start(dir);
  assert(!strcmp(data_dir(), dir));
  settings_start();
  search_start();

  snprintf(name_str, sizeof name_str, "%s-vazio.bmp", out2);
  capture(name_str);
  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-foco.bmp", out2);
  capture(name_str);
  keycode(SDLK_a);
  keycode(SDLK_g);
  snprintf(name_str, sizeof name_str, "%s-digitado.bmp", out2);
  capture(name_str);

  // With the field empty, Discover stays visible even with history.
  // Terms of different sizes and a long one, so the line wrap and the
  // "Limpar" at the end appear; recorded from oldest to newest.
  { static const char *terms[] = {
      "up", "interestelar", "the office", "dune", "o senhor dos aneis",
      "breaking bad", "matrix", "fundacao", "stranger things", "cidade de deus" };
    int i;
    for (i = 0; i < 10; i++) recent_searches_register(terms[i]); }
  search_start();
  snprintf(name_str, sizeof name_str, "%s-descobrir.bmp", out2);
  capture(name_str);
  // From the "a" key to the last column and one more: the bridge leads to the Discover
  // filters. Left returns to the keyboard, Tab opens the recent searches.
  { int i; for (i = 0; i < 6; i++) keycode(SDLK_RIGHT); }
  snprintf(name_str, sizeof name_str, "%s-descobrir-foco.bmp", out2);
  capture(name_str);
  keycode(SDLK_LEFT);
  keycode(SDLK_TAB);
  snprintf(name_str, sizeof name_str, "%s-recentes.bmp", out2);
  capture(name_str);
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-recentes-foco.bmp", out2);
  capture(name_str);
  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-recentes-foco2.bmp", out2);
  capture(name_str);
  // Up to "Limpar": end of the last row.
  { int i; keycode(SDLK_DOWN); for (i = 0; i < 10; i++) keycode(SDLK_RIGHT); }
  snprintf(name_str, sizeof name_str, "%s-recentes-limpar.bmp", out2);
  capture(name_str);
  // Package's local catalog: checks the integrated grid with real posters.
  assert(cat_load("deploy/app/art"));
  search_start();
  snprintf(name_str, sizeof name_str, "%s-descobrir-grade.bmp", out2);
  capture(name_str);
  { int i; for (i = 0; i < 6; i++) keycode(SDLK_RIGHT); }
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-descobrir-card.bmp", out2);
  capture(name_str);
  keycode(SDLK_UP);
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN);
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-descobrir-series.bmp", out2);
  capture(name_str);
  if (rail_shot_on()) {
    menu_open();
    snprintf(name_str, sizeof name_str, "%s-menu-aberto.bmp", out2);
    capture(name_str);
  }
  search_start();
  keycode(SDLK_LEFT);
  assert(!search_wants_quit());
  keycode(SDLK_UP);
  assert(!search_wants_quit()); // from the first letter to the actions row
  keycode(SDLK_UP);
  assert(search_wants_quit() && !search_wants_quit());
  // Checks the space between the top bar and the Explore content.
  menu_close();
  discover_start_screen();
  emExplore = 1;
  snprintf(name_str, sizeof name_str, "%s-explorar.bmp", out2);
  capture(name_str);
  { SDL_Event e = {0};
    e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
    discover_event(&e); }
  framesCapture = 4;
  snprintf(name_str, sizeof name_str, "%s-explorar-abrindo.bmp", out2);
  capture(name_str);
  framesCapture = 45;
  snprintf(name_str, sizeof name_str, "%s-explorar-aberto.bmp", out2);
  capture(name_str);
  puts("PASS: capturas da Busca gravadas.");
  return 0;
}
