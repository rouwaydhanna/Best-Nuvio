// "New episode" tag on poster cards (new_episode.c), with no network: the agenda
// cache is seeded so one followed series aired an episode two days ago.
//   bash tests/new_episode_shot.sh /tmp/novoep
#include "data.h"
#include "text.h"
#include "tex_cache.h"
#include "catalog.h"
#include "gfx.h"
#include "schedule.h"
#include "new_episode.h"
#include "layout.h"
#include <SDL2/SDL_image.h>
#include <GLES2/gl2.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CatItem items[4];
static const char *art_img[4] = { "deploy/app/art/03.jpg", "deploy/app/art/07.jpg",
                               "deploy/app/art/04.jpg", "deploy/app/art/05.jpg" };

static void frames(int n) {
  for (int i = 0; i < n; i++) {
    txt_new_frame(); gfx_new_frame(); tex_new_frame(); tex_pump(3);
    glClearColor(0.06f, 0.06f, 0.07f, 1); glClear(GL_COLOR_BUFFER_BIT);
    for (int c = 0; c < 4; c++) {
      float w = 300, h = 450, x = 120 + c * (w + 28), y = 300;
      GLuint t = tex_get(art_img[c]);
      if (t) gfx_rect((GfxRect){ x, y, w, h }, t, GFX_CARD, 0, 0, 0, 0.04f, 1, 1, 1, 1);
      new_episode_draw(&items[c], x, y, w, h, 1.0f);
    }
    SDL_Delay(16);
  }
}
int main(int argc, char **argv) {
  assert(argc >= 2);
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER);
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_Window *w = SDL_CreateWindow("novoep", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl);
  glViewport(0, 0, 1920, 1080); gfx_size_target(1920, 1080); assert(gfx_start());
  data_start("deploy/app/art"); assert(txt_start("deploy/app", 1)); tex_start(64);
  schedule_start();
  schedule_set_today("2026-12-07");
  for (int i = 0; i < 4; i++) {
    snprintf(items[i].kind, sizeof items[i].kind, "series");
    snprintf(items[i].imdb, sizeof items[i].imdb, "tt000010%d", i);
    items[i].inList = 1;
  }
  items[3].inList = 0;   // not followed: no tag even with a new episode
  // 0: aired 2 days ago (last episode) -> tag. 1: next episode's day was today -> tag.
  // 2: aired 10 days ago -> no tag. 3: new but not followed -> no tag.
  schedule_register("tt0000100", "A", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-12-05");
  schedule_register_ult("tt0000100", 2, 6);
  schedule_register("tt0000101", "B", NULL, "Returning Series", 1, 3, "Ep", "2026-12-07", "2026-11-30");
  schedule_register("tt0000102", "C", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-11-27");
  schedule_register_ult("tt0000102", 4, 2);
  schedule_register("tt0000103", "D", NULL, "Returning Series", 0, 0, NULL, NULL, "2026-12-06");
  schedule_register_ult("tt0000103", 1, 1);
  assert(new_episode_has(&items[0]) && new_episode_has(&items[1]));
  assert(!new_episode_has(&items[2]) && !new_episode_has(&items[3]));
  frames(120);
  SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  unsigned char *raw = malloc(1920 * 1080 * 4);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, raw);
  for (int y = 0; y < 1080; y++)
    memcpy((char *)out->pixels + y * out->pitch, raw + (1079 - y) * 1920 * 4, 1920 * 4);
  char fpath[1024]; snprintf(fpath, sizeof fpath, "%s.bmp", argv[1]);
  SDL_SaveBMP(out, fpath);
  printf("captura: %s\nnovoep: ok\n", fpath);
  return 0;
}
