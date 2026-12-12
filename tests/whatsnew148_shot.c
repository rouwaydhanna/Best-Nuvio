// Capture of the 1.4.8 what's-new card WITHOUT a visible window — hidden GL
// window, drawing into an FBO, frame via glReadPixels, like
// tests/whatsnew142_shot.c. Before the captures, it checks the card's rules
// by key event. The captures take the preview at three moments of the color
// cycle (first title still, in the middle of the pass, third title), in
// Portuguese and in English.
#include "whatsnew148.h"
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
  whatsnew148_event(&e);
}

static int exists(const char *fpath) {
  char *s = data_read(fpath);
  int ok = s != NULL;
  free(s);
  return ok;
}

static void rules(void) {
  // OK with the initial focus = Experimentar a cor viva.
  data_erase("novidades-150.txt");
  whatsnew148_open();
  keycode(SDLK_RETURN);
  assert(!whatsnew148_is_open());
  assert(whatsnew148_request() == N148_ASKED_COLOR);
  assert(whatsnew148_request() == N148_ASKED_NOTHING);   // consumido
  assert(exists("novidades-150.txt"));
  // Esquerda + OK = teste de velocidade.
  data_erase("novidades-150.txt");
  whatsnew148_open();
  keycode(SDLK_LEFT);
  keycode(SDLK_RETURN);
  assert(whatsnew148_request() == N148_ASKED_SPEED);
  assert(exists("novidades-150.txt"));
  // Two lefts (and one extra, which stops at the edge) + OK = Agora nao.
  data_erase("novidades-150.txt");
  whatsnew148_open();
  keycode(SDLK_LEFT); keycode(SDLK_LEFT); keycode(SDLK_LEFT);
  keycode(SDLK_RETURN);
  assert(whatsnew148_request() == N148_ASKED_NOTHING);
  assert(exists("novidades-150.txt"));
  // Back = Agora nao, and saves the mark.
  data_erase("novidades-150.txt");
  whatsnew148_open();
  keycode(SDLK_RIGHT);   // already at the right edge
  keycode(SDLK_ESCAPE);
  assert(!whatsnew148_is_open());
  assert(whatsnew148_request() == N148_ASKED_NOTHING);
  assert(exists("novidades-150.txt"));
  // With the mark saved, primeira_vez does not open.
  whatsnew148_first_turn();
  assert(!whatsnew148_is_open());
  // The color request lands Settings IN THE LIST, on the color row (Aparencia), and
  // only once: the next opening goes back to the category index, which is where
  // the screen opens since the web architecture (1.5 merge).
  settings_open_in_color();
  settings_start();
  assert(!settings_focus_no_index());
  assert(settings_option_em_focus() > 0);
  { int color = settings_option_em_focus();
    settings_start();
    assert(settings_focus_no_index());
    settings_open_in_color();
    settings_start();
    assert(settings_option_em_focus() == color); }
  puts("PASS: regras do cartao da 1.4.8");
}

static void frame_(float dt) {
  SDL_PumpEvents();
  txt_new_frame();
  tex_new_frame();
  tex_pump(8);
  gfx_new_frame();
  whatsnew148_update(dt, SDL_GetTicks());
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, 1920, 1080);
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  whatsnew148_draw(SDL_GetTicks());
  glFinish();
}

// Opens the card, waits for the palettes (real decode, on the cache thread) and moves
// `segundos` of the cycle in 1/60 s frames before saving.
static void capture(const char *name_str, float seconds, int focus) {
  int i, n = (int)(seconds * 60.0f + 0.5f);
  whatsnew148_open();
  for (i = 0; i < focus; i++) keycode(SDLK_LEFT);
  for (i = 0; i < 900 && !whatsnew148_preview_ready(); i++) {
    frame_(0.0f);
    SDL_Delay(4);
  }
  assert(whatsnew148_preview_ready());
  // A few more still frames: text and icons finish coming up.
  for (i = 0; i < 30; i++) { frame_(0.0f); SDL_Delay(2); }
  for (i = 0; i < n; i++) frame_(1.0f / 60.0f);
  for (i = 0; i < 10; i++) { frame_(0.0f); SDL_Delay(2); }
  { unsigned char *pix = malloc(1920 * 1080 * 4);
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
    free(pix); }
  printf("captura: %s\n", name_str);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-novidades148";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[700];
  SDL_Window *w;
  SDL_GLContext gl;
  if (!dir || !dir[0]) return 2;
  data_start(dir);
  if (strcmp(data_dir(), dir)) return 2;
  whatsnew148_dir("deploy/app/art");

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("novidades148-shot", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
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

  // After the texture cache: opening the card already asks for the preview's art.
  rules();

  // Fixed theme (2): the card's button stays in the person's color, and the preview in the
  // color of each title — the two things side by side.
  settingsOfTest(0, 0, 2);
  snprintf(name_str, sizeof name_str, "%s-pt-1.bmp", out2);
  capture(name_str, 1.6f, 0);
  snprintf(name_str, sizeof name_str, "%s-pt-passagem.bmp", out2);
  capture(name_str, 4.2f, 0);
  snprintf(name_str, sizeof name_str, "%s-pt-3.bmp", out2);
  capture(name_str, 9.6f, 0);

  settingsOfTest(1, 0, 2);
  snprintf(name_str, sizeof name_str, "%s-en-2.bmp", out2);
  capture(name_str, 5.8f, 0);
  snprintf(name_str, sizeof name_str, "%s-en-velocidade.bmp", out2);
  capture(name_str, 9.6f, 1);

  settingsOfTest(0, 1, 5);
  snprintf(name_str, sizeof name_str, "%s-reduzido.bmp", out2);
  capture(name_str, 4.3f, 2);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  IMG_Quit();
  SDL_Quit();
  puts("PASS: capturas da 1.4.8 gravadas.");
  return 0;
}
