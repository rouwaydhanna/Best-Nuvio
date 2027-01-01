// Saved panel (BLUE key): what it does PER FRAME with the list standing still.
//
// The owner's C9 (24/09/2026) navigated the panel at 52-54 fps against 60 on
// the home. Three contracts came out of that, and this test enforces all three:
//
//   1. REBUILD ONLY WHEN IT CHANGES. The list (union of local list + catalog)
//      is reassembled when the catalog or local-list revision goes up — never
//      per frame. With 2000 items in the catalog, standing or navigating,
//      zero. Re-marking what was already marked (the reconcilers do this)
//      does not count as a change; marking a new title does.
//   2. THE STILL BACKGROUND. With the panel filling the screen, the home is
//      painted ONCE into an FBO and the following frames only copy — and the
//      copy must be the same image that direct drawing would give.
//   3. The copy is redone when the catalog changes (new rows underneath) and
//      dropped when the panel closes.
//
//   bash tests/saved_panel.sh
#include "settings.h"
#include "catalog.h"
#include "data.h"
#include "gfx.h"
#include "home.h"
#include "layout.h"
#include "saved.h"
#include "saved_panel.h"
#include "tex_cache.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "gl_compat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-60s %s (got %d, expected %d)\n", o_that, ok ? "ok   " : "FALHOU",
         got, expected);
  if (!ok) failures++;
}

#define NFIL   16
#define BY_ROW 125
#define NCAT   (NFIL * BY_ROW)

static int canStop = 1;
static unsigned char *mask;
static void homeBg(void *ctx) { (void)ctx; home_draw(SDL_GetTicks()); }

static void frame_(SDL_Window *w) {
  SDL_PumpEvents();
  tex_pump(3);
  home_update(1.0f / 60.0f, SDL_GetTicks());
  spanel_update(1.0f / 60.0f, SDL_GetTicks());
  gfx_new_frame();
  tex_new_frame();
  gfx_no_crop();
  glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  txt_new_frame();
  spanel_bg(canStop, cat_revision(), homeBg, NULL);
  spanel_draw(SDL_GetTicks());
  (void)w;
}
static void frames(SDL_Window *w, int n) {
  int i;
  for (i = 0; i < n; i++) { frame_(w); SDL_GL_SwapWindow(w); }
}
static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  spanel_event(&e);
}

static CatItem items[NCAT];
static CatRow rows_[NFIL];
static void build(int offset) {
  int f, i;
  memset(items, 0, sizeof items);
  memset(rows_, 0, sizeof rows_);
  for (f = 0; f < NFIL; f++) {
    snprintf(rows_[f].key2, sizeof rows_[f].key2, "teste_movie_%02d", f);
    snprintf(rows_[f].title_text, sizeof rows_[f].title_text, "Fileira %d", f);
    snprintf(rows_[f].kind, sizeof rows_[f].kind, "movie");
    rows_[f].ini = f * BY_ROW;
    rows_[f].n = BY_ROW;
    for (i = 0; i < BY_ROW; i++) {
      int k = f * BY_ROW + i, t = (k * 13 + offset) % 900;
      CatItem *c = &items[k];
      if (f == 0) snprintf(c->imdb, sizeof c->imdb, "tt%07d:1:%d", 1000000 + t, i % 9 + 1);
      else        snprintf(c->imdb, sizeof c->imdb, "tt%07d", 1000000 + t);
      snprintf(c->kind, sizeof c->kind, "movie");
      snprintf(c->title_text, sizeof c->title_text, "Titulo %d", t);
      snprintf(c->poster, sizeof c->poster, "deploy/app/art/%02d.jpg", t % 40);
      snprintf(c->backdrop, sizeof c->backdrop, "deploy/app/art/%02d.jpg", (t + 7) % 40);
      if (f == 0 && i < 12) { c->progress = 20 + i; c->remainingMin = 30; }
    }
  }
  cat_set_all(items, NCAT, rows_, NFIL);
  for (i = 0; i < cat_n(); i++) {
    int t = atoi(cat_item(i)->imdb + 2) - 1000000;
    if (t >= 0 && t < 117) cat_set_in_list(i, 1);
  }
}

static unsigned char *read_in(void) {
  unsigned char *p = malloc(1920 * 1080 * 4);
  assert(p);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return p;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  SDL_Window *w;
  SDL_GLContext gl;
  GLuint fbo, fboTex;
  int r0, f0, i;
  if (!dir || !dir[0]) { printf("NUVIO_DADOS ausente; recusando\n"); return 2; }
  data_start(dir);
  if (strcmp(data_dir(), dir)) { printf("dados_dir() != NUVIO_DADOS; recusando\n"); return 2; }
  settings_dir(dir);

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: painel de Salvos", 0, 0, 64, 64,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  // Hidden window: the frame goes to an FBO the size of the TV, which plays the
  // role of the screen. gfx_snap_finish returns the target that was bound
  // (this one), and not 0 — it is what lets the copy be measured by
  // glReadPixels.
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(192);
  gfx_icons_dir("deploy/app/art");
  check("o FBO do fundo parado existe", gfx_snap_start(1920, 1080), 1);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  assert(home_start("deploy/app/art"));
  saved_start();
  build(0);
  printf("catalogo: %d itens\n", cat_n());
  Uint32 firstDraw = SDL_GetTicks();
  frames(w, 60);

  printf("\nrebuild only when it changes:\n");
  spanel_open();
  r0 = spanel_n_rebuilds();
  frames(w, 300);
  check("300 frames still: no rebuild", spanel_n_rebuilds() - r0, 0);
  for (i = 0; i < 300; i++) { if (i % 6 == 0) keycode(i < 150 ? SDLK_DOWN : SDLK_UP); frame_(w); SDL_GL_SwapWindow(w); }
  check("300 frames navigating: none", spanel_n_rebuilds() - r0, 0);
  // The reconciler re-marks what was already marked: not a change.
  for (i = 0; i < cat_n(); i++)
    if (cat_item(i)->inList) { cat_set_in_list(i, 1); }
  frames(w, 10);
  check("re-marking what was already marked: none", spanel_n_rebuilds() - r0, 0);
  // A new title marked by the account with the panel open.
  for (i = 0; i < cat_n(); i++)
    if (!cat_item(i)->inList) { cat_set_in_list(i, 1); break; }
  frames(w, 10);
  check("marking a new title: one", spanel_n_rebuilds() - r0, 1);
  { CatItem c; memset(&c, 0, sizeof c);
    snprintf(c.imdb, sizeof c.imdb, "tt7777777");
    snprintf(c.kind, sizeof c.kind, "movie");
    snprintf(c.title_text, sizeof c.title_text, "Saved just now");
    saved_set(&c, 1); }
  frames(w, 10);
  check("saving to the local list: one more", spanel_n_rebuilds() - r0, 2);

  printf("\no fundo parado:\n");
  // The three repaints of the opening (0.4 s, 1.5 s and 4 s) have already passed.
  SDL_Delay(4200);
  frames(w, 3);
  f0 = spanel_n_bgs();
  frames(w, 300);
  check("after the opening, 300 frames without painting the background", spanel_n_bgs() - f0, 0);
  // THE COPY IS THE SAME IMAGE. The frame that paints the copy and the next
  // frame with the background drawn directly (canStop=0) — same home, same
  // panel.
  { unsigned char *a, *b;
    int k, worst = 0, difs = 0, quiet = 0, laps = 0;
    // The home's art goes up in a thread (tex_pump): a texture that arrives
    // between the two frames would change the image with nothing to do with
    // the copy. Wait for the queue to empty and stay empty for 30 frames.
    canStop = 0;
    // Nobody answers for Trakt here, so Home holds its rows for NV_HOLDS_LATE_MS (20 s,
    // home.c) and then fades them in. On a slow machine that came between the two frames.
    while (SDL_GetTicks() - firstDraw < 21500) frames(w, 1);
    while (quiet < 30 && laps++ < 3000) {
      int it = 0, pend = 0, q = 0; long by = 0, bq = 0;
      tex_upl_n = 0;
      frame_(w); SDL_GL_SwapWindow(w);
      tex_stats(&it, &pend, &by, &q, &bq);
      quiet = (pend == 0 && tex_upl_n == 0) ? quiet + 1 : 0;
      SDL_Delay(2);
    }
    // WHAT THE HOME ANIMATES BY ITSELF is left out of the comparison: the
    // skeleton of the posters of the row cut off at the foot of the screen
    // pulses with the clock, and two consecutive DIRECT frames already differ
    // there. The mask is the union of what changes across six direct frames.
    { unsigned char *ant = NULL; int q, v;
      mask = calloc(1920 * 1080, 1);
      assert(mask);
      for (v = 0; v < 6; v++) {
        unsigned char *c;
        frame_(w); c = read_in(); SDL_GL_SwapWindow(w);
        if (ant) for (q = 0; q < 1920 * 1080; q++) {
          int k2;
          for (k2 = 0; k2 < 3; k2++)
            if (abs(c[q * 4 + k2] - ant[q * 4 + k2]) > 2) mask[q] = 1;
        }
        free(ant); ant = c;
      }
      free(ant);
      // The skeleton wave moves: six frames do not cover the whole path.
      // The mask becomes the RECTANGLE of what changed, with 16 px of margin.
      { int x0 = 1920, y0 = 1080, x1 = -1, y1 = -1, x, y;
        for (q = 0; q < 1920 * 1080; q++) if (mask[q]) {
          x = q % 1920; y = q / 1920;
          if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        if (x1 >= 0) {
          x0 = x0 > 16 ? x0 - 16 : 0; y0 = y0 > 16 ? y0 - 16 : 0;
          x1 = x1 + 16 < 1919 ? x1 + 16 : 1919; y1 = y1 + 16 < 1079 ? y1 + 16 : 1079;
          for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) mask[y * 1920 + x] = 1;
        } }
      for (q = 0, v = 0; q < 1920 * 1080; q++) v += mask[q];
      printf("  home animates %d pixels on its own (outside the comparison)\n", v);
      check("what animates on its own is less than 10 percent of the screen", v < 1920 * 1080 / 10, 1); }
    canStop = 1;
    f0 = spanel_n_bgs();
    frame_(w); a = read_in(); SDL_GL_SwapWindow(w);
    check("o quadro seguinte pinta a copia", spanel_n_bgs() - f0, 1);
    frame_(w); SDL_GL_SwapWindow(w);   // a frame only copying
    canStop = 0;
    // Home wasn't drawn while the copy stood for it. After 1.5 s of that its rows come in one
    // by one again (reenters, home.c), and two frames can take that long on GitHub's machine.
    { Uint32 t = SDL_GetTicks(); while (SDL_GetTicks() - t < 2500) frames(w, 1); }
    frame_(w); b = read_in(); SDL_GL_SwapWindow(w);
    canStop = 1;
    for (k = 0; k < 1920 * 1080 * 4; k++) {
      int d = a[k] > b[k] ? a[k] - b[k] : b[k] - a[k];
      if ((k & 3) == 3) continue;   // target alpha: it does not show up
      if (mask[k / 4]) continue;
      if (d > worst) worst = d;
      if (d > 2) difs++;
    }
    printf("  pior diferenca de canal: %d, pixels acima de 2: %d\n", worst, difs);
    check("copia parada igual ao desenho direto (tolerancia 2)", difs, 0);
    free(a); free(b); free(mask); }
  f0 = spanel_n_bgs();
  frames(w, 5);
  check("after the direct frame the copy is redone once", spanel_n_bgs() - f0, 1);
  f0 = spanel_n_bgs();
  build(3);   // a descoberta republicou: fileiras novas por baixo
  frames(w, 5);
  check("catalog swapped: copy redone once", spanel_n_bgs() - f0, 1);
  f0 = spanel_n_bgs();
  spanel_close();
  frames(w, 30);
  spanel_open();
  frames(w, 5);
  check("entering: the background is still drawn directly", spanel_n_bgs() - f0, 0);
  // Counted at the first repaint: on a slow machine 30 frames last longer than
  // 0.4 s, when the first of the planned repaints of the opening comes.
  for (i = 0; i < 60 && spanel_n_bgs() == f0; i++) frames(w, 1);
  check("entrance over: painted again, once", spanel_n_bgs() - f0, 1);

  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return failures ? 1 : 0;
}
