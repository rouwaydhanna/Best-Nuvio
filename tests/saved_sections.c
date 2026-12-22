// Sections of the Saved panel. Roro (2026-12-22): "It's Always Sunny in
// Philadelphia" was under "Continue" as "S18E10 · resume", 100% watched, with
// every aired episode seen. See tests/saved_sections.sh.
#include "catalog.h"
#include "data.h"
#include "gfx.h"
#include "saved.h"
#include "saved_panel.h"
#include "settings.h"
#include "tex_cache.h"
#include "text.h"
#include "gl_compat.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Trakt as the panel sees it: 0 not known, 1 caught up, 2 more to watch.
static int sunny;
static unsigned gen = 1;
int fake_series_progress(const char *id, int *aired, int *seen) {
  (void)aired; (void)seen;
  if (!strncmp(id, "tt0472954", 9)) return sunny;
  if (!strncmp(id, "tt0000003", 9)) return 2;
  return 0;
}
int fake_series_done(const char *id) { return fake_series_progress(id, NULL, NULL) == 1; }
unsigned fake_done_gen(void) { return gen; }

static int failures;
// `expected`: section, or -1 for "not in the list".
static void check(const char *what, const char *id, int expected) {
  int i, sec = -1, got = -1;
  const char *r;
  for (i = 0; (r = spanel_row(i, &sec)); i++)
    if (saved_same_title(r, id)) got = sec;
  printf("  %-52s %s (section %d, expected %d)\n", what,
         got == expected ? "ok" : "FAILED", got, expected);
  if (got != expected) failures++;
}

static CatItem items[8];
static int n;
static void add(const char *id, const char *kind, const char *title, int progress,
                int season, int episode, int left) {
  CatItem *c = &items[n++];
  snprintf(c->imdb, sizeof c->imdb, "%s", id);
  snprintf(c->kind, sizeof c->kind, "%s", kind);
  snprintf(c->title_text, sizeof c->title_text, "%s", title);
  snprintf(c->poster, sizeof c->poster, "deploy/app/art/%02d.jpg", n);
  c->progress = progress; c->season = season; c->episode2 = episode;
  c->remainingMin = left;
}

static void frames(int k) {
  while (k--) {
    tex_pump(3);
    spanel_update(1.0f / 60.0f, SDL_GetTicks());
    gfx_new_frame(); tex_new_frame(); txt_new_frame();
    glClearColor(0.1f, 0.1f, 0.12f, 1); glClear(GL_COLOR_BUFFER_BIT);
    spanel_draw(SDL_GetTicks());
    SDL_Delay(2);
  }
}

int main(int argc, char **argv) {
  static CatRow row;
  SDL_Window *w;
  GLuint fbo, tex;
  int i, sec, last = 0;
  SDL_Event down;
  const char *dir = getenv("NUVIO_DADOS"), *focused;
  if (!dir || !dir[0]) return 2;
  data_start(dir); settings_dir(dir);
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("saved sections", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w && SDL_GL_CreateContext(w));
  glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  glViewport(0, 0, 1920, 1080); gfx_size_target(1920, 1080);
  assert(gfx_start()); assert(txt_start("deploy/app", 1));
  tex_start(64); gfx_icons_dir("deploy/app/art");
  saved_start();

  add("tt0113568", "movie", "Ghost in the Shell", 14, 0, 0, 71);
  add("tt0472954:18:10", "series", "It's Always Sunny in Philadelphia", 100, 18, 10, 0);
  add("tt0000003:2:4", "series", "Halfway show, episode finished", 100, 2, 4, 0);
  add("tt0000004", "movie", "Finished movie", 100, 0, 0, 0);
  add("tt0000005", "movie", "Never started", 0, 0, 0, 0);
  add("tt0000006", "movie", "Watched, from the history", 0, 0, 0, 0);
  snprintf(row.key2, sizeof row.key2, "t"); snprintf(row.kind, sizeof row.kind, "movie");
  row.n = n;
  cat_set_all(items, n, &row, 1);
  for (i = 0; i < cat_n(); i++) cat_set_in_list(i, 1);
  cat_item_set_watched(cat_item(5), 1);

  spanel_open(); frames(5);
  printf("  Trakt has not answered yet:\n");
  check("half-watched movie is under Continue", "tt0113568", 0);
  check("finished episode is not offered to resume", "tt0472954", 2);
  check("finished episode with more aired continues", "tt0000003", 0);
  check("finished movie is under Watched", "tt0000004", 2);
  check("untouched movie is under Not started", "tt0000005", 1);
  check("movie watched elsewhere is under Watched", "tt0000006", 2);
  for (i = 0; spanel_row(i, &sec); i++) { if (sec < last) failures++; last = sec; }

  // The focus stays on its title when the answer takes a row out above it.
  memset(&down, 0, sizeof down);
  down.type = SDL_KEYDOWN; down.key.keysym.sym = SDLK_DOWN;
  for (i = 0; i < 5; i++) spanel_event(&down);
  focused = "tt0000006";
  sunny = 1; gen++;
  frames(3);
  printf("  Trakt says every aired episode is watched:\n");
  check("caught-up series leaves the panel", "tt0472954", -1);
  check("the halfway one stays", "tt0000003", 0);
  { SDL_Event ok; const char *got;
    memset(&ok, 0, sizeof ok); ok.key.keysym.sym = SDLK_RETURN;
    ok.type = SDL_KEYDOWN; spanel_event(&ok);
    ok.type = SDL_KEYUP;   spanel_event(&ok);
    got = spanel_asked_open();
    i = got && saved_same_title(got, focused);
    printf("  %-52s %s (%s)\n", "the focus stayed on its title", i ? "ok" : "FAILED", got ? got : "none");
    if (!i) failures++; }
  frames(60); spanel_open();

  sunny = 2; gen++;
  frames(3);
  printf("  a new episode aired:\n");
  check("the series is back under Continue", "tt0472954", 0);

  if (argc > 1) {   // screenshot, as a PPM
    unsigned char *px = malloc(1920 * 1080 * 4);
    FILE *f = fopen(argv[1], "wb");
    int y, x;
    assert(px && f);
    sunny = argc > 2 ? atoi(argv[2]) : 1; gen++;
    frames(300);
    glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, px);
    fprintf(f, "P6\n1920 1080\n255\n");
    for (y = 1079; y >= 0; y--) for (x = 0; x < 1920; x++) fwrite(px + (y * 1920 + x) * 4, 1, 3, f);
    fclose(f); free(px);
  }
  printf("%s\n", failures ? "FAILED" : "PASSED");
  fflush(stdout);
  _exit(failures != 0);
}
