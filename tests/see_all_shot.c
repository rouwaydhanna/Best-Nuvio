// CAPTURE OF THE COLLECTION PAGE TABS, in both states, no network.
//
// Owner's request (19/09/2026): "let's improve these tabs, they don't look
// good, make them look more like the rest of the app". The tabs were 304x58
// pills with a ring, underline and focus scale — three cues the rest of the
// app has already dropped (NV_COR_FOCO in layout.h; Saved panel tabs). This
// capture proves the new grammar:
//
//   with the D-pad on the tabs:  the cursor tab filled in the highlight color
//                                with dark text, the open one on a light surface;
//   with the D-pad on the grid:  only the open one light, the others nearly
//                                transparent.
//
// Includes src/see_all.c: `collection`, `tabFocus`, `tabCursor` and `source`
// are static, and seeding from the inside is the only way to photograph
// without an addon.
#include "../src/see_all.c"
#include "rail_shot.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

static ColFolder folder;

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  rail_shot_apply();
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    gfx_new_frame();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    see_all_update(1.0f / 60.0f, SDL_GetTicks());
    see_all_draw(SDL_GetTicks());
    rail_shot_draw(MENU_START);
    if (i == 89) {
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

static void source2(int i, const char *title_text, const char *kind) {
  ColSource *s = &folder.sources[i];
  snprintf(s->title, sizeof s->title, "%s", title_text);
  snprintf(s->type, sizeof s->type, "%s", kind);
  snprintf(s->base, sizeof s->base, "https://exemplo.invalid/%d", i);
  snprintf(s->catId, sizeof s->catId, "cat%d", i);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-vertudo";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: abas da colecao", SDL_WINDOWPOS_CENTERED,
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

  snprintf(folder.title, sizeof folder.title, "Netflix");
  snprintf(folder.group, sizeof folder.group, "Streaming");
  source2(0, "Netflix", "movie");
  source2(1, "Netflix", "series");
  source2(2, "Netflix Top 10", "movie");
  source2(3, "Netflix Top 10", "series");
  source2(4, "Netflix Kids Top 10", "movie");
  source2(5, "Netflix Kids Top 10", "series");
  source2(6, "Latest Netflix", "movie");
  folder.nSources = 7;
  collection = &folder;
  snprintf(title_text, sizeof title_text, "%s", folder.title);
  is_open_f = 1; anim = 1.0f; source = 0;

  tabFocus = 1; tabCursor = 1;
  snprintf(name_str, sizeof name_str, "%s-abas-foco.bmp", out2);
  capture(name_str, w);

  tabFocus = 0; tabCursor = 0;
  snprintf(name_str, sizeof name_str, "%s-abas-grade.bmp", out2);
  capture(name_str, w);

  // Cursor at the end: the strip scrolls so the last tab fits entirely.
  tabFocus = 1; tabCursor = 6;
  snprintf(name_str, sizeof name_str, "%s-abas-fim.bmp", out2);
  capture(name_str, w);

  tex_end();
  txt_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
