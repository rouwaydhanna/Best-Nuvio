// CAPTURE OF THE THREE PAGES of the Social first-time card (rec_intro.c),
// without interaction and without network.
//
// It exists for the reason tests/settings_shot.c already records: a TV
// interface judged only by code comes out unreadable at 3 m. Here each page is
// drawn and saved as BMP to be LOOKED AT — and two pitfalls of this feature
// only showed up by looking: the gfx_color radius is a FRACTION OF THE HEIGHT
// (not pixels) and a white ring on a light pill is invisible.
//
// -DNV_REC_URL via the include: the card ONLY EXISTS with the service compiled
// in (recommend_active). Without the flag it would not open, which is the right
// behavior of the package without a service and not what this photo wants to
// prove. Same maneuver as tests/social_shot.c — src/recommend.c leaves the
// .sh's list and comes in here.
#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recommend.c"
#include "rec_intro.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  rec_intro_event(&e);
}

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    rec_intro_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    rec_intro_draw(SDL_GetTicks());
    if (i == 89) {
      unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
               1920 * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-recintro";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[700];
  SDL_Window *w;
  SDL_GLContext gl;

  // THE SAME LOCK as tests/social_shot.c, and for the same reason: this test
  // WRITES ajustes.txt and, on closing the card, would write the mark. Without
  // the check it would touch the real folder of whoever runs it.
  if (!dir || !dir[0]) {
    printf("recintro_shot: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("recintro_shot: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           data_dir(), dir);
    return 2;
  }

  // DISK LANGUAGE, through the real path. The factory default is ENGLISH
  // (settings.c) and whoever reviews these captures reads Portuguese.
  // "selected_theme 2" is the OCEANO accent: the page dots and the thumbnail
  // rings must come out BLUE, proving they came from settings_accent and not
  // from hard-coded white.
  { char path_str[700]; FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    f = fopen(path_str, "w");
    assert(f);
    fprintf(f, "idioma 0\nselected_theme 2\n");
    fclose(f);
    settings_dir(data_dir()); }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: recintro", SDL_WINDOWPOS_CENTERED,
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

  assert(recommend_active());
  rec_intro_first_turn();
  assert(rec_intro_is_open());

  snprintf(name_str, sizeof name_str, "%s-1.bmp", out2);
  capture(name_str, w);

  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-2.bmp", out2);
  capture(name_str, w);

  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-3.bmp", out2);
  capture(name_str, w);

  // RIGHT ON THE LAST ONE DOES NOTHING and OK closes — both rules deserve the
  // check, because a first-time card that does not close is an app stuck on
  // first launch.
  keycode(SDLK_RIGHT);
  assert(rec_intro_is_open());
  keycode(SDLK_RETURN);
  assert(!rec_intro_is_open());
  { char *m = data_read("recintro-social.txt");
    assert(m);
    free(m); }

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: tres paginas gravadas, OK fecha e a marca foi escrita.");
  return 0;
}
