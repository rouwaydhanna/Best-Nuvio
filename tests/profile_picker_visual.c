// CAPTURES OF THE PROFILE CHOICE SCREEN, no network and no account.
//
// It exists for the same reason as tests/player_regression.c --profile: TV interface
// is not reviewed by reading code. The screen is looked at from 3 m, and things that only
// show up in the pixel (a name that overflows the column, gray on gray, focus that cannot
// be found) are invisible when reading.
//
// THE LIST COMES FROM THE DISK CACHE, through the public API: the test writes perfis.txt
// in a temporary folder and calls profiles_load_active(). That is, besides
// drawing the screen, it exercises the same startup path the TV uses.
//
// The avatars point to package art; the captures run without network and without
// touching the account's real data.
//
//   bash tests/profile_picker.sh --capturas
#include "profile_picker.h"
#include "profiles.h"
#include "data.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include "extras.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *win;
static int captureFrames = 90;

static const char *shotPath(const char *name_str) {
  static char path_str[768];
  const char *prefix = getenv("NUVIO_PERFILSEL_SHOT_PREFIX");
  const char *base;
  if (!prefix || !*prefix) return name_str;
  base = strrchr(name_str, '/');
  base = base ? base + 1 : name_str;
  snprintf(path_str, sizeof path_str, "%s-%s", prefix, base);
  return path_str;
}

static void saveScreen(const char *name_str) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch,
           pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, name_str) == 0);
  SDL_FreeSurface(s); free(pix);
}

static void writeCache(const char *content, int active) {
  char line[16];
  assert(data_write("perfis.txt", content));
  snprintf(line, sizeof line, "%d\n", active);
  assert(data_write("perfil.txt", line));
}

static void settingsOfTest(int reduced) {
  FILE *f;
  char path_str[700];
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
  f = fopen(path_str, "w");
  assert(f);
  fprintf(f, "animacoes %d\nidioma 0\n", reduced);
  fclose(f);
  settings_dir(data_dir());
}

// 90 frames: plenty of time for the focus spring to settle (120 ms measured) and
// for the texture decode to go up to the GPU.
static void capture(const char *name_str) {
  int i;
  for (i = 0; i < captureFrames; i++) {
    SDL_PumpEvents();
    txt_new_frame(); tex_new_frame(); tex_pump(6); gfx_new_frame();
    profile_picker_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.051f, 0.051f, 0.051f, 1); glClear(GL_COLOR_BUFFER_BIT);
    profile_picker_draw(SDL_GetTicks());
    // GL_BACK is still valid at this point. After SwapWindow the back buffer
    // may be discarded, so the capture of the final frame stays here.
    if (i == captureFrames - 1) saveScreen(shotPath(name_str));
    SDL_GL_SwapWindow(win); SDL_Delay(4);
  }
  // Captures the really final frame of the simulation. The old `if (i == 89)`
  // made the capture land on frame 89 even when settled was 600.
  printf("  %s  (preenchimento %.2f telas, %d desenhos)\n",
         shotPath(name_str), gfx_fill, gfx_n_rect);
}

static void keycode(SDL_Keycode k) {
  SDL_Event e = {0};
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  profile_picker_event(&e);
}

static void verifiesAnimations(void) {
  ProfileSelTestState before, after;
  int i;
  profile_picker_test_state(&before);
  keycode(SDLK_RIGHT);
  profile_picker_update(10.0f, SDL_GetTicks());
  profile_picker_test_state(&after);
  assert(after.focus[0] < before.focus[0]);
  assert(after.focus[1] > before.focus[1] && after.focus[1] < 1.0f);
  for (i = 0; i < 6; i++) profile_picker_update(0.05f, SDL_GetTicks());
  profile_picker_test_state(&after);
  assert(after.focus[1] > 0.99f);
  keycode(SDLK_LEFT);
  for (i = 0; i < 6; i++) profile_picker_update(0.05f, SDL_GetTicks());
}

static void verifiesReducedMotion(void) {
  ProfileSelTestState e;
  keycode(SDLK_RIGHT);
  profile_picker_update(0.04f, SDL_GetTicks());
  profile_picker_test_state(&e);
  assert(e.focus[5] == 1.0f);
  keycode(SDLK_LEFT);
  profile_picker_update(0.04f, SDL_GetTicks());
}

int main(void) {
  const char *art_img = "deploy/app/art";
  SDL_GLContext gl;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  win = SDL_CreateWindow("Nuvio: revisao da escolha de perfil",
                         SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(win);
  gl = SDL_GL_CreateContext(win); assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080); gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir(art_img);
  extras_load(art_img);
  // THE ARGUMENT OF data_start IS THE ART FOLDER, not a diversion of the data: the
  // diversion is the NUVIO_DADOS variable. Passing the temporary folder here
  // made the test write to ~/.nuvio — the REAL profiles of whoever runs it — and the
  // profiles_forget() right below erased the files there. It happened once; this guard
  // exists so it does not happen twice.
  data_start(NULL);
  { const char *d = data_dir();
    const char *tmp = getenv("NUVIO_TESTE_DIR");
    if (!tmp || !*tmp || !d || strcmp(d, tmp)) {
      fprintf(stderr,
              "perfilsel_visual: recusando rodar fora de uma pasta descartavel.\n"
              "  dados_dir()=%s   NUVIO_TESTE_DIR=%s\n"
              "  Rode por tests/profile_picker.sh --capturas, que exporta NUVIO_DADOS.\n",
              d && *d ? d : "(nenhuma)", tmp ? tmp : "(vazia)");
      return 1;
    } }

  // indice \t hasPin \t primario \t usaAddons \t cor \t nome \t avatar \t fundo
  writeCache("1\t0\t1\t0\t#1E88E5\tHenrique\t\tdeploy/app/art/03.jpg\n", 1);
  profiles_load_active();
  settingsOfTest(0);
  profile_picker_start();
  assert(!profile_picker_done());
  profile_picker_resume_active();
  assert(profile_picker_done());
  capture("/tmp/nuvio-perfilsel-1.bmp");

  writeCache("1\t0\t1\t0\t#1E88E5\tHenrique\t\tdeploy/app/art/03.jpg\n"
                "2\t0\t0\t1\t#E53935\tÁlvaro\t\t\n", 2);
  profiles_forget(); data_start(NULL);
  writeCache("1\t0\t1\t0\t#1E88E5\tHenrique\t\tdeploy/app/art/03.jpg\n"
                "2\t0\t0\t1\t#E53935\tÁlvaro\t\t\n", 2);
  profiles_load_active();
  settingsOfTest(0);
  profile_picker_start();
  capture("/tmp/nuvio-perfilsel-2.bmp");
  keycode(SDLK_RIGHT); // perfil 2 -> Adicionar Perfil
  profile_picker_update(0.05f, SDL_GetTicks());
  keycode(SDLK_RETURN);
  { ProfileSelTestState e;
    profile_picker_test_state(&e);
    assert(e.info_add);
    assert(!profile_picker_done()); }
  capture("/tmp/nuvio-perfilsel-adicionar-info.bmp");
  keycode(SDLK_AC_BACK);
  { ProfileSelTestState e;
    profile_picker_test_state(&e);
    assert(!e.info_add); }
  profile_picker_start_manage();
  assert(profile_picker_mode_manage());
  capture("/tmp/nuvio-perfilsel-gerenciar.bmp");
  { ProfileSelTestState e;
    int active = profiles_active();
    keycode(SDLK_RETURN);
    profile_picker_test_state(&e);
    assert(e.options_profile && !profile_picker_done());
    assert(profiles_active() == active);
    capture("/tmp/nuvio-perfilsel-gerenciar-opcoes.bmp");
    keycode(SDLK_AC_BACK);
    profile_picker_test_state(&e);
    assert(!e.options_profile); }

  // Entering through the avatar's long OK happens before KEYUP. The repeated
  // KEYDOWNs of the same press must not confirm the active profile.
  profile_picker_start_swap();
  { SDL_Event release = {0};
    int active = profiles_active();
    keycode(SDLK_RETURN);
    keycode(SDLK_RETURN);
    assert(!profile_picker_done() && profiles_active() == active);
    release.type = SDL_KEYUP;
    release.key.keysym.sym = SDLK_RETURN;
    profile_picker_event(&release);
    keycode(SDLK_RETURN); // alguns controles repetem em pares down/up
    profile_picker_event(&release);
    assert(!profile_picker_done() && profiles_active() == active);
    keycode(SDLK_LEFT);
    keycode(SDLK_RETURN);
    assert(profile_picker_done() && profiles_active() != active);
    profile_picker_start_swap();
    profile_picker_event(&release);
    SDL_Delay(270);
    keycode(SDLK_RETURN);
    assert(profile_picker_done() && profiles_active() != active); }

  // The choice in the popup directly selects the touched slot. It must not
  // confirm the profile that was focused before the switch screen opened.
  profile_picker_start_swap_to(1);
  assert(profile_picker_done() && profiles_active() == 2);

  profiles_forget(); data_start(NULL);
  writeCache("1\t0\t1\t0\t#1E88E5\tHenrique\t"
                "deploy/app/art/poster/00.jpg\tdeploy/app/art/03.jpg\n"
                "2\t0\t0\t1\t#E53935\tÁlvaro Nascimento da Silva\t\t\n"
                "3\t1\t0\t0\t#43A047\tInfantil\t\tdeploy/app/art/07.jpg\n"
                "4\t0\t0\t0\t#8E24AA\tVisitas\t\t\n", 1);
  profiles_load_active();
  settingsOfTest(0);
  profile_picker_start_swap_to(2);
  assert(!profile_picker_done() && profiles_active() == 1);
  profile_picker_update(0.016f, SDL_GetTicks());
  { ProfileSelTestState e;
    profile_picker_test_state(&e);
    assert(e.pin > 0.0f); }
  profile_picker_start();
  capture("/tmp/nuvio-perfilsel-4.bmp");
  verifiesAnimations();

  // The third profile is the locked one: three RIGHTs and the PIN badge screen in focus.
  keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);
  capture("/tmp/nuvio-perfilsel-4-travado.bmp");

  // OK on it opens the keyboard. Then, four digits and a fabricated network error
  // not — this is the normal typing state.
  keycode(SDLK_RETURN);
  { ProfileSelTestState before, after;
    profile_picker_test_state(&before);
    profile_picker_update(10.0f, SDL_GetTicks());
    profile_picker_test_state(&after);
    assert(after.pin > before.pin && after.pin < 1.0f); }
  keycode(SDLK_UP); keycode(SDLK_UP); keycode(SDLK_UP);   // goes up to the "1" row
  keycode(SDLK_RETURN);                               // 1
  keycode(SDLK_RIGHT); keycode(SDLK_RETURN);            // 2
  keycode(SDLK_DOWN); keycode(SDLK_RETURN);             // 5
  keycode(SDLK_DOWN); keycode(SDLK_RETURN);             // 8
  capture("/tmp/nuvio-perfilsel-pin.bmp");

  // Eight profiles: the worst case of the layout (ACCOUNT_PROFILE_MAX).
  profiles_forget(); data_start(NULL);
  writeCache("1\t0\t1\t0\t#1E88E5\tHenrique\t\tdeploy/app/art/03.jpg\n"
                "2\t0\t0\t0\t#E53935\tÁlvaro\t\t\n"
                "3\t1\t0\t0\t#43A047\tInfantil\t\t\n"
                "4\t0\t0\t0\t#8E24AA\tVisitas\t\t\n"
                "5\t0\t0\t0\t#FB8C00\tMariana\t\t\n"
                "6\t0\t0\t0\t#00ACC1\tRoberto\t\t\n"
                "7\t1\t0\t0\t#C0CA33\tCarla\t\t\n"
                "8\t0\t0\t0\t#5E35B1\tPedro\t\t\n", 5);
  profiles_load_active();
  settingsOfTest(0);
  profile_picker_start();
  capture("/tmp/nuvio-perfilsel-8.bmp");

  // Accessibility: focus responds immediately with reduced animations.
  settingsOfTest(1);
  profile_picker_start();
  verifiesReducedMotion();
  capture("/tmp/nuvio-perfilsel-8-reduzido.bmp");
  settingsOfTest(0);

  tex_end(); txt_end(); gfx_end();
  SDL_GL_DeleteContext(gl); SDL_DestroyWindow(win); SDL_Quit();
  puts("PASS: capturas em /tmp/nuvio-perfilsel-*.bmp (dados de teste, sem conta real).");
  return 0;
}
