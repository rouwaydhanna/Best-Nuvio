// CAPTURE OF THE "ENTRE AMIGOS" SCREEN (social.c), without network.
// tests/social_shot.c photographs the blue key's PANEL, and not this screen; it
// only showed up on the device. It exists for the fixed-rail fix (26/09): with
// NUVIO_RAIL=fixa|moderna|recolhida the rail is painted on top, as in app.c.
//
// src/social.c is INCLUDED: `dados` is static in the module and seeding it from
// the inside is the only way to have the full list without Trakt up.
#include "../src/social.c"
#include "rail_shot.h"
#include "data.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

static GLuint fbo, fboTex;

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  rail_shot_apply();
  for (i = 0; i < 30; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    gfx_new_frame();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    social_draw(SDL_GetTicks());
    rail_shot_draw(MENU_PROFILE);
    if (i == 29) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glFinish();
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
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-social-tela";
  const char *dir = getenv("NUVIO_DADOS");
  static const char *const PEOPLE[5] = { "Marina", "Rafa", "Joana", "Pedro", "Lu" };
  static const char *const ACTIONS[5] = { "assistiu", "assistiu", "avaliou 9", "assistiu", "começou" };
  static const char *const TITLES[5] = {
    "Assassinos da Lua das Flores e um Título Longo Demais para Caber",
    "Duna: Parte Dois", "Aftersun", "Tudo em Todo o Lugar ao Mesmo Tempo", "O Brutalista" };
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  int i;
  assert(dir && *dir);
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  data_start(dir);
  assert(!strcmp(data_dir(), dir));
  settings_start();
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: captura social", 0, 0, 64, 64,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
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
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");

  memset(&data, 0, sizeof data);
  snprintf(data.person.socialName, sizeof data.person.socialName, "Marina Albuquerque");
  snprintf(data.person.socialSlug, sizeof data.person.socialSlug, "marina-alb");
  snprintf(data.local, sizeof data.local, "Recife, PE");
  snprintf(data.bio, sizeof data.bio, "Cinema de autor, séries britânicas e tudo que tenha trilha do Jonny Greenwood.");
  data.state = SOCIAL_READY;
  data.n = 5;
  for (i = 0; i < 5; i++) {
    Activity *a = &data.activities[i];
    snprintf(a->person, sizeof a->person, "%s", PEOPLE[i]);
    snprintf(a->action, sizeof a->action, "%s", ACTIONS[i]);
    snprintf(a->title_text, sizeof a->title_text, "%s", TITLES[i]);
    snprintf(a->detail, sizeof a->detail, "Filme · 2024 · Drama");
    snprintf(a->schedule, sizeof a->schedule, "2%d/09/2026 · 21:%02d", i, 10 + i);
  }
  selected = 1;
  snprintf(name_str, sizeof name_str, "%s-pronto.bmp", out2);
  capture(name_str, w);
  data.state = SOCIAL_LOADING;
  snprintf(name_str, sizeof name_str, "%s-carregando.bmp", out2);
  capture(name_str, w);
  data.state = SOCIAL_PRIVATE;
  snprintf(name_str, sizeof name_str, "%s-privado.bmp", out2);
  capture(name_str, w);
  printf("pronto\n");
  return 0;
}
