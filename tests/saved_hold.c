// HOLDING OK ON THE SAVED PANEL and the SPEED TEST SHORTCUT (owner,
// 25/09/2026). Two small requests, one test only, because both need the same
// hidden GL window and the same captures to be LOOKED AT.
//
// What is checked on the panel:
//   1. a short tap still opens the title (now on release, not on KEYDOWN);
//   2. holding opens the poster menu AT THE THRESHOLD (NV_HOLD_MS), with the
//      finger still on the button, and in panel mode — on top of it, with its
//      keys;
//   3. "Remover dos Salvos" takes it off the local list AND off the catalog
//      mark (the same OP_LIST of the home poster), the menu leaves by itself
//      and the focus stays on the NEXT row; the list is rebuilt by revision,
//      without a burst rebuild;
//   4. "Mais informações" hands the IMDb over through the usual contract
//      (spanel_asked_open) and closes the panel.
// And on the shortcut:
//   5. Ajustes › Diagnóstico has "Teste de velocidade" right below the
//      diagnostic, and OK on it is the request that app.c reads;
//   6. diagnostics_open_speed + diagnostics_start opens straight onto
//      the test and the result's Back leaves the screen.
//
// Trakt is NOT linked and "Onde o + salva" is at the default (Trakt): it is
// the case the poster menu treated as a failure with the local list already
// written.
//
//   bash tests/saved_hold.sh [captures-folder]
#include "settings.h"
#include "catalog.h"
#include "ctxmenu.h"
#include "data.h"
#include "diagnostics.h"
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
static void check(const char *o_that, int ok) {
  printf("  %-66s %s\n", o_that, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

static const char *out2;
static int inScreen;   // 0 home + painel, 1 ajustes, 2 diagnostico

// THE ROUTER, in app.c's order: with the panel open the key belongs to the
// poster menu if it is up, otherwise to the panel.
static void route(const SDL_Event *e) {
  if (inScreen == 1) { settings_event(e); return; }
  if (inScreen == 2) { diagnostics_event(e); return; }
  if (spanel_is_open()) {
    if (ctx_is_open()) ctx_event(e); else spanel_event(e);
    return;
  }
  if (ctx_is_open()) ctx_event(e);
}

static void homeBg(void *ctx) { (void)ctx; home_draw(SDL_GetTicks()); }

// THE TEST'S OWN CLOCK: every frame lasts 16 ms, for the app too (saved_hold.sh
// compiles it with SDL_GetTicks replaced by this). On a busy machine two real
// frames can take longer than a long press, and a tap became one.
static Uint32 clockNow = 1000;
Uint32 test_ticks(void) { return clockNow; }

static void frame_(void) {
  SDL_Event e;
  Uint32 now = clockNow += 16;
  while (SDL_PollEvent(&e)) route(&e);
  tex_pump(3);
  gfx_new_frame();
  tex_new_frame();
  gfx_no_crop();
  glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  txt_new_frame();
  if (inScreen == 1) {
    settings_update(1.0f / 60.0f, now);
    settings_draw(now);
    return;
  }
  if (inScreen == 2) {
    diagnostics_update(1.0f / 60.0f, now);
    diagnostics_draw(now);
    return;
  }
  home_update(1.0f / 60.0f, now);
  ctx_update(1.0f / 60.0f, now);
  spanel_update(1.0f / 60.0f, now);
  // app.c's drawing: with the panel on screen the menu goes ON TOP of it.
  spanel_bg(!ctx_is_open() || ctx_of_panel(), cat_revision(), homeBg, NULL);
  if (spanel_visible()) { spanel_draw(now); ctx_draw(now); }
  else ctx_draw(now);
}
static void frames(SDL_Window *w, int n) {
  int i;
  for (i = 0; i < n; i++) { frame_(); SDL_GL_SwapWindow(w); }
}
// Draws until `ms` have passed on the test's own clock.
static void during(SDL_Window *w, Uint32 ms) {
  Uint32 t0 = clockNow;
  while (clockNow - t0 < ms) { frame_(); SDL_GL_SwapWindow(w); SDL_Delay(1); }
}

// THROUGH THE SDL QUEUE, and not directly into the module: the menu's
// long-press watcher (SDL_AddEventWatch in ctxmenu.c) only sees what passes
// through the queue, and it is what draws the circular long-press indicator.
static void push(Uint32 kind, SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = kind;
  e.key.keysym.sym = k;
  e.key.state = kind == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
  SDL_PushEvent(&e);
}
static void touch(SDL_Window *w, SDL_Keycode k) {
  push(SDL_KEYDOWN, k);
  frames(w, 2);
  push(SDL_KEYUP, k);
  frames(w, 2);
}

static void capture(const char *name_str) {
  char path_str[700];
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *s;
  int y;
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  snprintf(path_str, sizeof path_str, "%s/%s", out2, name_str);
  assert(IMG_SavePNG(s, path_str) == 0);
  SDL_FreeSurface(s);
  free(pix);
  printf("  captura: %s\n", path_str);
}
// Draws until settled and captures the LAST frame, before the buffer swap.
static void captureSettled(SDL_Window *w, const char *name_str, int n) {
  int i;
  for (i = 0; i < n; i++) {
    frame_();
    if (i == n - 1) capture(name_str);
    SDL_GL_SwapWindow(w);
  }
}

#define NCAT 60
static CatItem items[NCAT];
static CatRow row_i;
static const char *TITLES[] = { "Duna: Parte Dois", "Pobres Criaturas",
  "Anatomia de uma Queda", "Vidas Passadas", "Zona de Interesse",
  "O Menino e a Garça" };

static void saveLocal(int k) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "tt%07d", 3000000 + k);
  snprintf(c.kind, sizeof c.kind, "movie");
  snprintf(c.title_text, sizeof c.title_text, "%s", TITLES[k]);
  snprintf(c.poster, sizeof c.poster, "deploy/app/art/%02d.jpg", (k * 7) % 40);
  snprintf(c.meta, sizeof c.meta, "%d", 2023 + (k % 2));
  c.rating = 70 + k * 3;
  saved_set(&c, 1);
}

int main(int argc, char **argv) {
  const char *dir = getenv("NUVIO_DADOS");
  char id1[24], id2[24], id3[24];
  SDL_Window *w;
  SDL_GLContext gl;
  GLuint fbo, fboTex;
  int i, r0;
  const char *p;
  out2 = argc > 1 ? argv[1] : "/tmp";
  if (!dir || !dir[0]) { printf("NUVIO_DADOS ausente; recusando\n"); return 2; }
  data_start(dir);
  if (strcmp(data_dir(), dir)) { printf("dados_dir() != NUVIO_DADOS; recusando\n"); return 2; }
  settings_dir(dir);

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: segurar nos Salvos", 0, 0, 64, 64,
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
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(192);
  gfx_icons_dir("deploy/app/art");
  gfx_snap_start(1920, 1080);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  assert(home_start("deploy/app/art"));
  saved_start();

  // One-row catalog. The first two saved titles are ALSO in it (they have an
  // index, and the reconciler marks them); the others only exist in the local
  // list — the case of the panel at startup, before discovery.
  memset(items, 0, sizeof items);
  snprintf(row_i.key2, sizeof row_i.key2, "teste_movie_top");
  snprintf(row_i.title_text, sizeof row_i.title_text, "Trending");
  snprintf(row_i.kind, sizeof row_i.kind, "movie");
  row_i.ini = 0; row_i.n = NCAT;
  for (i = 0; i < NCAT; i++) {
    CatItem *c = &items[i];
    snprintf(c->imdb, sizeof c->imdb, "tt%07d", i < 2 ? 3000000 + i : 4000000 + i);
    snprintf(c->kind, sizeof c->kind, "movie");
    snprintf(c->title_text, sizeof c->title_text, "%s", i < 2 ? TITLES[i] : "Outro titulo");
    snprintf(c->poster, sizeof c->poster, "deploy/app/art/%02d.jpg", i % 40);
    snprintf(c->backdrop, sizeof c->backdrop, "deploy/app/art/%02d.jpg", (i + 7) % 40);
  }
  cat_set_all(items, NCAT, &row_i, 1);
  for (i = 0; i < 5; i++) saveLocal(i);
  saved_reconcile();
  snprintf(id1, sizeof id1, "tt%07d", 3000000);
  snprintf(id2, sizeof id2, "tt%07d", 3000001);
  snprintf(id3, sizeof id3, "tt%07d", 3000002);
  frames(w, 30);

  printf("\nprofile switch with a pending gesture:\n");
  { SDL_Event e = {0};
    e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
    home_event(&e);
    home_cancel_interaction();
    during(w, NV_HOLD_MS + 100);
    check("old Home OK doesn't open a menu during the pick", !ctx_is_open());
    ctx_open(0);
    check("menu contextual de teste abriu", ctx_is_open());
    ctx_close();
    check("troca descarta menu contextual anterior", !ctx_is_open()); }

  printf("\ntoque curto:\n");
  spanel_open();
  during(w, 400);
  push(SDL_KEYDOWN, SDLK_RETURN);
  frames(w, 2);
  check("KEYDOWN alone doesn't open anything yet", spanel_is_open() && !ctx_is_open());
  push(SDL_KEYUP, SDLK_RETURN);
  frames(w, 2);
  p = spanel_asked_open();
  check("soltar logo abre o titulo focado (o primeiro)", p && !strcmp(p, id1));
  check("and closes the panel, without a menu", !spanel_is_open() && !ctx_is_open());
  during(w, 300);

  printf("\nsegurar OK:\n");
  spanel_open();
  during(w, 400);
  touch(w, SDLK_DOWN);                         // second row: has an index
  push(SDL_KEYDOWN, SDLK_RETURN);
  during(w, NV_HOLD_MS / 2);
  capture("salvos-segurar-dica.png");
  check("in the middle of the gesture the menu hasn't opened yet", !ctx_is_open());
  during(w, NV_HOLD_MS / 2 + 120);
  check("at the threshold, with the finger on the button, the menu opens", ctx_is_open());
  check("em modo painel (por cima do painel)", ctx_of_panel() && spanel_is_open());
  // The remote's repeat with the finger still there picks nothing.
  { SDL_Event e; memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN; e.key.repeat = 1;
    SDL_PushEvent(&e); }
  frames(w, 3);
  check("OK auto-repeat doesn't pick an option", ctx_is_open());
  push(SDL_KEYUP, SDLK_RETURN);
  captureSettled(w, "salvos-segurar-menu.png", 40);
  check("releasing after the threshold doesn't open the title", spanel_asked_open() == NULL);

  printf("\nremove from saved:\n");
  r0 = spanel_n_rebuilds();
  touch(w, SDLK_DOWN);                         // "Remover dos Salvos"
  captureSettled(w, "salvos-segurar-remover.png", 20);
  touch(w, SDLK_RETURN);
  frames(w, 4);
  check("left the local list", !saved_has(id2));
  check("and the catalog mark (all copies)", !cat_imdb_in_list(id2));
  check("the menu leaves on its own when the removal confirms", !ctx_is_open());
  check("o painel continua aberto", spanel_is_open());
  check("the list rebuilt without a burst (1 or 2 rebuilds)",
          spanel_n_rebuilds() - r0 >= 1 && spanel_n_rebuilds() - r0 <= 2);
  captureSettled(w, "salvos-segurar-removido.png", 30);
  touch(w, SDLK_RETURN);
  p = spanel_asked_open();
  check("focus stayed on the NEXT row (the third title)", p && !strcmp(p, id3));
  during(w, 300);

  printf("\nmais informacoes:\n");
  spanel_open();
  during(w, 400);
  touch(w, SDLK_DOWN); touch(w, SDLK_DOWN);    // fourth row (the second left),
  touch(w, SDLK_DOWN);                         // that only exists in the local list
  push(SDL_KEYDOWN, SDLK_RETURN);
  during(w, NV_HOLD_MS + 120);
  check("title without a catalog index also opens the menu", ctx_of_panel());
  push(SDL_KEYUP, SDLK_RETURN);
  frames(w, 4);
  touch(w, SDLK_RETURN);                       // primeira opcao
  frames(w, 3);
  p = spanel_asked_open();
  check("\"Mais informações\" pede o titulo pelo IMDb",
          p && !strcmp(p, "tt3000004"));
  check("e fecha o menu e o painel", !ctx_is_open() && !spanel_is_open());
  during(w, 300);

  printf("\natalho do teste de velocidade:\n");
  inScreen = 1;
  settings_start();
  frames(w, 10);
  touch(w, SDLK_ESCAPE);                       // coluna de categorias
  for (i = 0; i < 12; i++) touch(w, SDLK_DOWN); // down to the last one: This TV
  touch(w, SDLK_RETURN);
  for (i = 0; i < 12; i++) touch(w, SDLK_DOWN); // its last row: Send log
  touch(w, SDLK_UP);                           // the Dolby Vision test above it
  touch(w, SDLK_UP);                           // the TrueHD test above that
  touch(w, SDLK_UP);                           // and Speed test above that
  captureSettled(w, "ajustes-velocidade.png", 60);
  touch(w, SDLK_RETURN);
  check("OK em \"Teste de velocidade\" e o pedido que app.c le",
          settings_asked_speed() == 1);
  check("and not the diagnostic one", settings_asked_diagnostics() == 0);

  inScreen = 2;
  diagnostics_open_speed();
  diagnostics_start();
  captureSettled(w, "diagnostico-velocidade.png", 30);
  // Without addons the test ends in an instant (result "no measurement").
  during(w, 2500);
  captureSettled(w, "diagnostico-velocidade-resultado.png", 10);
  check("opened through the shortcut, doesn't want to leave yet", !diagnostics_wants_quit());
  touch(w, SDLK_ESCAPE);
  check("Back from the result leaves the screen (back to Settings)", diagnostics_wants_quit());
  diagnostics_start();
  check("the next opening is the normal one (doesn't leave on its own)", !diagnostics_wants_quit());
  diagnostics_end();

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
