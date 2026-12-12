// CAPTURE OF THE EPISODES SHEET AND THE WATCHED MENU, with no interaction and
// no network.
//
// Same reason as tests/settings_shot.c: a TV interface judged by code alone
// comes out unreadable at 3 m. And this screen in particular can't be reached
// on the TV by an injected key — it opens through the PLAYER's episodes button,
// and getting there requires playing something. A headless capture is
// repeatable and doesn't spend a source.
#include "episodes.h"
#include "catalog.h"
#include "watched_ep.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void keycode(SDL_Keycode k, int kind, int repetition) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = kind;
  e.key.keysym.sym = k;
  e.key.repeat = repetition;
  episodes_event(&e);
}

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  for (i = 0; i < 50; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    episodes_update(1.0f / 60.0f);
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    episodes_draw();
    if (i == 49) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-episodios";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  CatItem c;
  CatEp eps[10];
  int i;

  // Same Ocean accent as the social capture; the theme is adjustable via the
// environment.
  { const char *dir = getenv("NUVIO_DADOS");
    if (dir && *dir) {
      const char *themeEnv = getenv("NUVIO_SHOT_THEME");
      char path_str[700];
      FILE *f;
      int theme = themeEnv && *themeEnv ? atoi(themeEnv) : 2;
      if (theme < 0 || theme >= 12) theme = 2;
      snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
      f = fopen(path_str, "w"); assert(f);
      fprintf(f, "idioma 0\nselected_theme %d\n", theme);
      fclose(f);
      settings_dir(dir);
    } }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: revisao dos episodios", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");

  memset(&c, 0, sizeof c);
  snprintf(c.kind, sizeof c.kind, "series");
  snprintf(c.title_text, sizeof c.title_text, "Silo");
  snprintf(c.imdb, sizeof c.imdb, "tt14688458");
  c.nSeasons = 1; c.seasons[0] = 1;
  cat_set(&c, 1);
  memset(eps, 0, sizeof eps);
  for (i = 0; i < 8; i++) {
    eps[i].season = 1; eps[i].episode2 = i + 1;
    snprintf(eps[i].name_str, sizeof eps[i].name_str, "Episode %d", i + 1);
    snprintf(eps[i].data, sizeof eps[i].data, "5 de dezembro de 2024");
    snprintf(eps[i].duration, sizeof eps[i].duration, "53 min");
    snprintf(eps[i].synopsis, sizeof eps[i].synopsis,
             "Juliette parte numa busca perigosa para recuperar um traje.");
  }
  cat_set_episodes(0, eps, 8);

  // Four watched, the fifth explicitly NOT watched, the rest unknown — the three
  // states the row knows how to draw.
  for (i = 1; i <= 4; i++) watched_ep_set("tt14688458", 1, i, 1);
  watched_ep_set("tt14688458", 1, 5, 0);

  episodes_open(0, 1, 3);
  snprintf(name_str, sizeof name_str, "%s-lista.bmp", out2);
  capture(name_str, w);

  // Goes down to a WATCHED episode and holds OK: the menu has to open offering
  // UNMARK, because it's the gesture that makes sense on what is already
  // watched.
  keycode(SDLK_DOWN, SDL_KEYDOWN, 0);
  keycode(SDLK_RETURN, SDL_KEYDOWN, 0);
  SDL_Delay(800);                      // bigger than NV_HOLD_MS
  keycode(SDLK_RETURN, SDL_KEYUP, 0);
  snprintf(name_str, sizeof name_str, "%s-menu.bmp", out2);
  capture(name_str, w);

  keycode(SDLK_DOWN, SDL_KEYDOWN, 0);
  snprintf(name_str, sizeof name_str, "%s-menu-ate.bmp", out2);
  capture(name_str, w);

  // ONE OK ONLY APPLIES (#70: there were two, because the OK that opened the menu
  // had already been released and was still "consumed"). After applying, the
  // menu stays on screen with the check and the count, and closes on its own.
  keycode(SDLK_RETURN, SDL_KEYDOWN, 0);
  keycode(SDLK_RETURN, SDL_KEYUP, 0);
  if (!episodes_menu_is_open_any()) { puts("FAILED: an OK didn't apply (menu closed without confirming?)"); return 1; }
  snprintf(name_str, sizeof name_str, "%s-menu-feito.bmp", out2);
  capture(name_str, w);
  { int state = watched_ep_state("tt14688458", 1, 2);
    if (state != 0) { printf("FAILED: T1E2 should be unmarked (up to here), state=%d\n", state); return 1; } }
  SDL_Delay(1000);
  snprintf(name_str, sizeof name_str, "%s-menu-fechado.bmp", out2);
  capture(name_str, w);   // the confirmation expired: the drawing closes the menu
  if (episodes_menu_is_open_any()) { puts("FAILED: the confirmation didn't close on its own"); return 1; }

  tex_end(); txt_end(); gfx_end();
  SDL_GL_DeleteContext(gl); SDL_DestroyWindow(w); SDL_Quit();
  puts("PASS: episode sheet captures written.");
  return 0;
}
