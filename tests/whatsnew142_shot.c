// Capture of the 1.4.2 what's-new card (PT, EN, focus on "Depois" and
// reduced animations) WITHOUT a visible window — hidden GL window, drawing into an
// FBO, frame via glReadPixels, like tests/explore_shot.c. Before the
// captures, it checks the card's rules by key event.
#include "whatsnew142.h"
#include "diagnostics.h"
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

static GLuint fbo, fboTex;

static void settingsOfTest(int english, int reduced, int theme) {
  char path_str[700];
  FILE *f;
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
  f = fopen(path_str, "w");
  assert(f);
  fprintf(f, "idioma %d\nselected_theme %d\nanimacoes %d\n", english, theme, reduced);
  fclose(f);
  settings_dir(data_dir());
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  whatsnew142_event(&e);
}

static int exists(const char *fpath) {
  char *s = data_read(fpath);
  int ok = s != NULL;
  free(s);
  return ok;
}

static void eraseBrands(void) {
  data_erase("novidades-142.txt");
  data_erase("novidades-14-celebracao.txt");
  data_erase("diagnostico-otimizacao-intro.cfg");
}

static void rules(void) {
  // OK with the initial focus = run the diagnostic.
  eraseBrands();
  whatsnew142_open();
  keycode(SDLK_RETURN);
  assert(!whatsnew142_is_open());
  assert(whatsnew142_asked_diagnostics() == 1);
  assert(whatsnew142_asked_diagnostics() == 0);   // consumido
  assert(exists("novidades-142.txt") && exists("novidades-14-celebracao.txt"));
  assert(exists("diagnostico-otimizacao-intro.cfg"));
  assert(!diagnostics_intro_is_open());
  // Back = Depois: closes, marks both versions, does not ask for the diagnostic and does not
  // save the diagnostic's presentation as seen.
  eraseBrands();
  whatsnew142_open();
  keycode(SDLK_ESCAPE);
  assert(!whatsnew142_is_open());
  assert(whatsnew142_asked_diagnostics() == 0);
  assert(exists("novidades-142.txt") && exists("novidades-14-celebracao.txt"));
  assert(!exists("diagnostico-otimizacao-intro.cfg"));
  // Esquerda + OK = Depois.
  eraseBrands();
  whatsnew142_open();
  keycode(SDLK_LEFT);
  keycode(SDLK_RETURN);
  assert(!whatsnew142_is_open());
  assert(whatsnew142_asked_diagnostics() == 0);
  assert(!whatsnew142_pending());
  // With the presentation dismissed in this session, primeira_vez does not reopen it.
  diagnostics_intro_first_turn();
  assert(!diagnostics_intro_is_open());
  puts("PASS: regras do cartao da 1.4.2");
}

static void capture(const char *name_str) {
  int i;
  for (i = 0; i < 60; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(8);
    gfx_new_frame();
    whatsnew142_update(1.0f / 60.0f, SDL_GetTicks());
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(0.025f, 0.025f, 0.035f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    whatsnew142_draw(SDL_GetTicks());
    glFinish();
    if (i == 59) {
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
    SDL_Delay(2);
  }
  printf("captura: %s\n", name_str);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-novidades142";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[700];
  SDL_Window *w;
  SDL_GLContext gl;
  if (!dir || !dir[0]) return 2;
  data_start(dir);
  if (strcmp(data_dir(), dir)) return 2;

  rules();

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("novidades142-shot", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_tex_forget(0);
  gfx_icons_dir("deploy/app/art");

  settingsOfTest(0, 0, 2);
  whatsnew142_open();
  snprintf(name_str, sizeof name_str, "%s-pt.bmp", out2);
  capture(name_str);

  settingsOfTest(1, 0, 2);
  whatsnew142_open();
  snprintf(name_str, sizeof name_str, "%s-en.bmp", out2);
  capture(name_str);

  settingsOfTest(1, 0, 6);
  whatsnew142_open();
  keycode(SDLK_LEFT);
  snprintf(name_str, sizeof name_str, "%s-en-depois.bmp", out2);
  capture(name_str);

  settingsOfTest(0, 1, 5);
  whatsnew142_open();
  snprintf(name_str, sizeof name_str, "%s-reduzido.bmp", out2);
  capture(name_str);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  IMG_Quit();
  SDL_Quit();
  puts("PASS: capturas da 1.4.2 gravadas.");
  return 0;
}
