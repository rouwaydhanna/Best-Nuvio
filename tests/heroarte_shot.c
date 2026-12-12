// CAPTURE OF THE HOME BY ART SETTING COMBINATION (22/09).
//
// Owner's request: "the settings for selecting the art source is not
// working, and there has to be a toggle to have a different version from what
// shows on the card of what's in the hero". This capture is the visual proof of both
// things: for each source (Automatico, TMDB, Trakt) with "Destaque com outra
// arte" off and on, the home with the highlight and the row of landscape
// cards. Off, the focused card and the highlight are the SAME photo; on, the card
// keeps the catalog's and the highlight changes.
//
// The items are from Cinemeta as they really arrive (background = metahub by
// id, and that is it) — exactly the case where the old setting gave five times
// the same url. The settings come in through the temporary folder's ajustes.txt, the same
// path the TV reads.
#include "app.h"
#include "settings.h"
#include "hero_art.h"
#include "catalog.h"
#include "data.h"
#include "discovery.h"
#include "gfx.h"
#include "home.h"
#include "cloud.h"
#include "tex_cache.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "gl_compat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *tt, *name_str; } TITLES[] = {
  { "tt0111161", "The Shawshank Redemption" },
  { "tt0068646", "The Godfather" },
  { "tt0468569", "The Dark Knight" },
  { "tt1375666", "Inception" },
  { "tt0816692", "Interstellar" },
  { "tt0133093", "The Matrix" },
  { "tt0110912", "Pulp Fiction" },
  { "tt0109830", "Forrest Gump" },
};
#define NT (int)(sizeof TITLES / sizeof *TITLES)

static void frames(SDL_Window *w, int n, const char *bmp) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(8);
    gfx_new_frame();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    home_update(1.0f / 60.0f, SDL_GetTicks());
    home_draw(SDL_GetTicks());
    if (bmp && i == n - 1) {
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
      printf("captura: %s\n", bmp);
    }
    SDL_GL_SwapWindow(w);
    SDL_Delay(16);
  }
}

int main(int argc, char **argv) {
  const char *dir = argv[1];
  const char *out2 = argc > 2 ? argv[2] : "/tmp/nuvio-heroarte";
  static const int SOURCES[] = { HERO_ART_AUTO, HERO_ART_TMDB, HERO_ART_TRAKT };
  static const char *NAME[] = { "auto", "", "", "tmdb", "trakt" };
  static CatItem items[NT];
  CatRow row_i;
  SDL_Window *w;
  SDL_GLContext gl;
  char cache[600], bmp[700];
  int f, d, i;

  data_start("deploy/app/art");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: arte do destaque", SDL_WINDOWPOS_CENTERED,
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
  tex_start(192);
  hero_art_set_failed(tex_failed);
  cloud_configure("deploy/app/art");
  desc_tmdb("deploy/app/art");
  snprintf(cache, sizeof cache, "%s/cache", dir);
  tex_cache_dir(cache);
  gfx_icons_dir("deploy/app/art");
  settings_dir(dir);
  assert(home_start("deploy/app/art"));

  memset(items, 0, sizeof items);
  for (i = 0; i < NT; i++) {
    CatItem *c = &items[i];
    snprintf(c->imdb, sizeof c->imdb, "%s", TITLES[i].tt);
    snprintf(c->kind, sizeof c->kind, "movie");
    snprintf(c->title_text, sizeof c->title_text, "%s", TITLES[i].name_str);
    snprintf(c->genre_name, sizeof c->genre_name, "Filme");
    snprintf(c->backdrop, sizeof c->backdrop,
             "https://images.metahub.space/background/medium/%s/img", c->imdb);
    snprintf(c->backdropCatalog, sizeof c->backdropCatalog, "%s", c->backdrop);
    snprintf(c->poster, sizeof c->poster,
             "https://images.metahub.space/poster/medium/%s/img", c->imdb);
    snprintf(c->logo, sizeof c->logo,
             "https://images.metahub.space/logo/medium/%s/img", c->imdb);
  }
  memset(&row_i, 0, sizeof row_i);
  snprintf(row_i.key2, sizeof row_i.key2, "cinemeta_movie_top");
  snprintf(row_i.title_text, sizeof row_i.title_text, "Populares - Filme");
  snprintf(row_i.kind, sizeof row_i.kind, "movie");
  row_i.ini = 0; row_i.n = NT;
  cat_set_all(items, NT, &row_i, 1);
  frames(w, 60, NULL);
  // FOCUS ON THE FIRST CARD: with the focus on the row, the full-screen background is that of the
  // focused card — card and highlight of the SAME title side by side, which is what
  // we want to compare. The top highlight rotates by itself and would not do.
  // Third card (The Dark Knight): the three sources have DIFFERENT photos
  // of it (metahub: the burning bat; TMDB: Batman in front of the building;
  // Trakt: the Joker). The first (Shawshank) has the same photo in all three and
  // would prove nothing.
  { static const SDL_Keycode KEYS[] = { SDLK_DOWN, SDLK_RIGHT, SDLK_RIGHT };
    int k;
    for (k = 0; k < 3; k++) {
      SDL_Event e;
      memset(&e, 0, sizeof e);
      e.type = SDL_KEYDOWN; e.key.keysym.sym = KEYS[k];
      home_event(&e);
      e.type = SDL_KEYUP;
      home_event(&e);
      frames(w, 20, NULL);
    } }

  for (f = 0; f < 3; f++)
    for (d = 0; d < 2; d++) {
      char cam[700];
      FILE *a;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dir);
      a = fopen(cam, "w");
      assert(a);
      // V_ON: 0 = On, 1 = Off.
      fprintf(a, "heroFundoLocalV2 %d\nheroDifferentFromCard %d\ntrailerHero 1\n",
              SOURCES[f], d ? 0 : 1);
      fclose(a);
      settings_dir(dir);
      printf("[shot] fonte=%s outra=%d\n", NAME[SOURCES[f]], d);
      // 12 s of frames: metahub + TMDB /find + Trakt search + decode.
      snprintf(bmp, sizeof bmp, "%s-%s-%s.bmp", out2, NAME[SOURCES[f]],
               d ? "outra" : "mesma");
      frames(w, 720, bmp);
    }

  tex_end();
  txt_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
