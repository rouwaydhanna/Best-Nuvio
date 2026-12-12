// CAPTURES OF THE KEYBOARD MODAL, in the four alphabets the app opens.
//
// It exists because of #88: the Xtream username/password alphabet has 73
// symbols, the 6-column grid asked for 13 rows, the ceiling was 8 and the digits
// ended up OUTSIDE the grid — neither drawn nor reachable. The owner photographed
// the keyboard cut off after "P". Here the test does not just photograph: it
// sweeps the grid with the D-pad and checks that EACH of the 73 symbols was
// typed, because "shows on the screen" and "can be pressed" are two different
// claims. On the old grid the sweep stops at 'Q' (index 42 = 7 rows x 6 columns).
//
// The alphabets are COPIED from settings.c (there they are static). If they ever
// change there, this test remains valid for the format; what it measures is the
// grid.
#include "keyboard.h"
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

static const char *XT =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@!#$%&*+=";
static const char *PORTAL = "abcdefghijklmnopqrstuvwxyz0123456789.:-";
static const char *MAC = "0123456789abcdef:";

static SDL_Window *window;

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  keyboard_event(&e);
}
static void keys(SDL_Keycode k, int n) { while (n-- > 0) keycode(k); }

static void frame_(void) {
  SDL_PumpEvents();
  txt_new_frame();
  tex_new_frame();
  tex_pump(12);
  gfx_new_frame();
  keyboard_update(1.0f / 60.0f, SDL_GetTicks());
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  keyboard_draw(SDL_GetTicks());
  SDL_GL_SwapWindow(window);
}

static void capture(const char *out2, const char *suffix) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  char name_str[600];
  int i, y;
  assert(pix);
  for (i = 0; i < 45; i++) frame_();
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
           1920 * 4);
  snprintf(name_str, sizeof name_str, "%s-%s.bmp", out2, suffix);
  assert(SDL_SaveBMP(s, name_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("captura: %s\n", name_str);
}

// Closes without residual animation: the next opening starts from zero.
static void close_(void) {
  int i;
  keycode(SDLK_ESCAPE);
  for (i = 0; i < 60; i++) frame_();
  (void)keyboard_result();
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-teclado";
  const char *dir = getenv("NUVIO_DADOS");
  SDL_GLContext gl;
  int failed = 0;
  if (!dir || !*dir) return 2;
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  window = SDL_CreateWindow("Nuvio: revisao do teclado", SDL_WINDOWPOS_CENTERED,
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
  settings_start();

  // 1. PROOF OF REACH, without assuming the grid geometry: for each row f,
  // reopens the modal, goes down f times, hugs the left, and presses OK on each
  // column up to the right edge, noting every symbol that entered the text.
  // Reopening per row is what keeps the text below the ceiling (64 < 73) and the
  // focus away from "pronto". Going down past the end is on purpose: the focus
  // has to stop at the delete/clear/done row, which types nothing.
  { int f, c, k;
    char watched[256] = { 0 };
    const char *p;
    for (f = 0; f < 20; f++) {
      keyboard_open_with("Xtream username", "", 64, XT, NULL);
      keys(SDLK_DOWN, f);
      keys(SDLK_LEFT, 30);
      for (c = 0; c < 30; c++) {
        int before = (int)strlen(keyboard_text());
        keycode(SDLK_RETURN);
        k = (int)strlen(keyboard_text());
        if (k > before) watched[(unsigned char)keyboard_text()[k - 1]] = 1;
        keycode(SDLK_RIGHT);
      }
      close_();
    }
    for (p = XT; *p; p++)
      if (!watched[(unsigned char)*p]) {
        printf("FAILED: symbol '%c' unreachable on the Xtream keyboard\n", *p);
        failed = 1;
      }
    // Without leaving early: the captures serve precisely to see the failure.
    if (!failed) puts("ok: the 73 symbols of the Xtream keyboard are reachable");
  }

  keyboard_open_with("Xtream username", "As your provider gave it", 48, XT, "joao2024");
  keys(SDLK_DOWN, 4);          // focus on the digits row
  keys(SDLK_RIGHT, 3);
  capture(out2, "xtream");
  close_();

  // 2. The short ones: the 6-column layout MUST NOT change.
  keyboard_open_with("Stalker portal (MAC)", "Address and port, no http://", 48,
                    PORTAL, "meu-portal.tv:8080");
  capture(out2, "portal");
  close_();
  keyboard_open_with("Portal MAC", "Format 00:1a:79:xx:xx:xx", 17, MAC, NULL);
  capture(out2, "mac");
  close_();
  keyboard_open("Your friend's code", "Peça o código que aparece na tela dele", 6);
  capture(out2, "padrao");
  close_();
  if (failed) { puts("FAIL: capturas gravadas, mas ha simbolo inalcancavel."); return 1; }
  puts("PASS: capturas do teclado gravadas.");
  return 0;
}
