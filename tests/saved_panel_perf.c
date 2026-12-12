// MEASUREMENT OF THE SAVED PANEL (BLUE key) PER FRAME, with the home underneath.
//
// It exists because of the owner's C9 (24/09/2026): with the panel open over a
// list of 121 titles the TV dropped from 60 to 52-54 fps and the [quadro] showed
// `upd` rising from ~2 ms (home alone) to a constant ~5 ms, even standing still.
// The TV's screen capture costs ~74 ms in the `aux` phase and pollutes the
// measurement, so the calculation is done here, on the Mac, with a catalog the
// size of the TV's:
//
//   16 rows x 125 = 2000 items in the catalog, 117 titles marked inList
//   by the "account" (several with a SECOND copy "ttX:1:2" with progress, as
//   the Continue watching row keeps), plus 4 in the local list = 121.
//
// It measures separately: atualizar (home + panel), desenhar (CPU) and glFinish
// (what the GPU still owed at the end of the frame). The D-pad goes down one
// row every 6 frames (~10 keys/s, the repeat of a held key), which is the
// gesture of someone navigating.
//
// With -DSP_CONTADOR (the current tree) it also counts how many times the panel
// rebuilt the list: standing still, with a stable catalog, it must be ZERO.
// Without the flag it compiles against old trees (v1.4.5) for the comparison.
//
//   bash tests/saved_panel_perf.sh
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


#define NFIL   16
#define BY_ROW 125
#define NCAT   (NFIL * BY_ROW)

static double perFreq;
static double ms(Uint64 a, Uint64 b) { return (double)(b - a) * 1000.0 / perFreq; }

typedef struct { double upd, des, gpu, tot, fill; } Frame;

static int cmpd(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}
static double pct(double *v, int n, double p) {
  qsort(v, (size_t)n, sizeof *v, cmpd);
  return v[(int)(p * (n - 1))];
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  spanel_event(&e);
}

static void store(const char *name_str);
static int withHome = 1, bgStopped = 1;
static void homeBg(void *ctx) { (void)ctx; if (withHome) home_draw(SDL_GetTicks()); }

static void frame_(SDL_Window *w, Frame *q) {
  Uint64 t0, t1, t2, t3;
  float dt = 1.0f / 60.0f;
  SDL_PumpEvents();
  tex_pump(3);
  t0 = SDL_GetPerformanceCounter();
  if (withHome) home_update(dt, SDL_GetTicks());
  spanel_update(dt, SDL_GetTicks());
  t1 = SDL_GetPerformanceCounter();
  gfx_new_frame();
  tex_new_frame();
  gfx_no_crop();
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  txt_new_frame();
#ifdef SP_COUNTER
  // THE SAME path as app.c: the background goes through spanel_bg.
  spanel_bg(bgStopped, cat_revision(), homeBg, NULL);
#else
  homeBg(NULL);
#endif
  spanel_draw(SDL_GetTicks());
  t2 = SDL_GetPerformanceCounter();
  glFinish();
  t3 = SDL_GetPerformanceCounter();
  if (!q && getenv("PERF_BMP_AGORA")) { store(getenv("PERF_BMP_AGORA")); unsetenv("PERF_BMP_AGORA"); }
  SDL_GL_SwapWindow(w);
  if (q) { q->upd = ms(t0, t1); q->des = ms(t1, t2); q->gpu = ms(t2, t3); q->tot = ms(t0, t3); q->fill = gfx_fill; }
}

// PERF_BMP=file: saves the frame of the still panel, to compare the still
// background with the drawn one (PERF_SEM_FUNDO=1) pixel by pixel.
static void store(const char *name_str) {
  unsigned char *pix = malloc(1920 * 1080 * 4);
  SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  int y;
  assert(pix && sf);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  for (y = 0; y < 1080; y++)
    memcpy((char *)sf->pixels + y * sf->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(sf, name_str) == 0);
  SDL_FreeSurface(sf);
  free(pix);
  printf("captura: %s\n", name_str);
}

static void populate(void) {
  static CatItem items[NCAT];
  static CatRow rows_[NFIL];
  int f, i, marked = 0, withProg = 0;
  memset(items, 0, sizeof items);
  memset(rows_, 0, sizeof rows_);
  for (f = 0; f < NFIL; f++) {
    snprintf(rows_[f].key2, sizeof rows_[f].key2, "perf_movie_%02d", f);
    snprintf(rows_[f].title_text, sizeof rows_[f].title_text, "Fileira %d", f);
    snprintf(rows_[f].kind, sizeof rows_[f].kind, "movie");
    rows_[f].ini = f * BY_ROW;
    rows_[f].n = BY_ROW;
    for (i = 0; i < BY_ROW; i++) {
      int k = f * BY_ROW + i;
      CatItem *c = &items[k];
      // The FIRST row is "Continuar assistindo": COMPOSITE ids with progress, which
      // match by title the simple copy of another row. The others repeat a set
      // of 900 titles, as real addon rows overlap.
      int title_text = f == 0 ? i * 7 % 900 : (k * 13) % 900;
      if (f == 0)
        snprintf(c->imdb, sizeof c->imdb, "tt%07d:1:%d", 1000000 + title_text, i % 9 + 1);
      else
        snprintf(c->imdb, sizeof c->imdb, "tt%07d", 1000000 + title_text);
      snprintf(c->kind, sizeof c->kind, "%s", title_text % 3 ? "movie" : "series");
      snprintf(c->title_text, sizeof c->title_text, "Titulo de teste numero %d", title_text);
      snprintf(c->meta, sizeof c->meta, "%d", 1990 + title_text % 35);
      snprintf(c->genre_name, sizeof c->genre_name, "Filme · Drama");
      snprintf(c->poster, sizeof c->poster, "deploy/app/art/%02d.jpg", title_text % 40);
      snprintf(c->backdrop, sizeof c->backdrop, "deploy/app/art/%02d.jpg", (title_text + 7) % 40);
      c->rating = 50 + title_text % 45;
      if (f == 0 && i < 12) { c->progress = 10 + i * 6; c->remainingMin = 20 + i; withProg++; }
      // 117 titles of the "account": the first 117 of 900, marked on EVERY copy
      // (the account mark lands on cat_index_by_imdb, and the Trakt
      // watchlist marks the copy of its own row).
      if (title_text < 117) { c->inList = 1; marked++; }
    }
  }
  cat_set_all(items, NCAT, rows_, NFIL);
  // cat_set_all zeroes inList (and that is the contract: the mark is
  // reapplied by the reconcilers). Reapplies as the account would.
  for (i = 0; i < cat_n(); i++) {
    const CatItem *c = cat_item(i);
    int t = atoi(c->imdb + 2) - 1000000;
    if (t >= 0 && t < 117) cat_set_in_list(i, 1);
  }
  printf("catalogo: %d itens, %d copias marcadas, %d com progresso\n",
         cat_n(), marked, withProg);
}

static void seedLocal(void) {
  int i;
  for (i = 0; i < 4; i++) {
    CatItem c;
    memset(&c, 0, sizeof c);
    // Two places the catalog has (one of them with progress in row 0) and two
    // that it does not.
    snprintf(c.imdb, sizeof c.imdb, "tt%07d", i < 2 ? 1000000 + i * 7 : 2000000 + i);
    snprintf(c.kind, sizeof c.kind, "movie");
    snprintf(c.title_text, sizeof c.title_text, "Salvo local %d", i);
    snprintf(c.poster, sizeof c.poster, "deploy/app/art/%02d.jpg", 40 + i);
    saved_set(&c, 1);
  }
}

static void report(const char *label2, Frame *qs, int n) {
  double *v = malloc(sizeof(double) * (size_t)n);
  double su = 0, sd = 0, sg = 0, sf = 0;
  int i, items = 0, pend = 0, hot = 0;
  long bytes = 0, bq = 0;
  for (i = 0; i < n; i++) { su += qs[i].upd; sd += qs[i].des; sg += qs[i].gpu; sf += qs[i].fill; }
  printf("%-22s upd med=%.3f", label2, su / n);
  for (i = 0; i < n; i++) v[i] = qs[i].upd;
  printf(" p95=%.3f max=%.3f", pct(v, n, 0.95), v[n - 1]);
  for (i = 0; i < n; i++) v[i] = qs[i].des;
  printf(" | des med=%.3f p95=%.3f", sd / n, pct(v, n, 0.95));
  for (i = 0; i < n; i++) v[i] = qs[i].gpu;
  printf(" | gpu med=%.3f p95=%.3f ms | fill=%.2fx", sg / n, pct(v, n, 0.95), sf / n);
  tex_stats(&items, &pend, &bytes, &hot, &bq);
  printf(" | tex %d %.1fMB quentes=%d %.1fMB\n", items, bytes / 1048576.0, hot, bq / 1048576.0);
  free(v);
}

int main(int argc, char **argv) {
  const char *dir = getenv("NUVIO_DADOS");
  SDL_Window *w;
  SDL_GLContext gl;
  static Frame qs[600];
  int i, n = 600;
  (void)argc; (void)argv;
  if (getenv("PERF_SEM_HOME")) withHome = 0;
  // PERF_SEM_FUNDO=1: without the still background, to measure the before on the
// same tree.
  if (getenv("PERF_SEM_FUNDO")) bgStopped = 0;
  // ESCREVE salvos.txt: recusa rodar fora da pasta temporaria.
  if (!dir || !dir[0]) { printf("NUVIO_DADOS ausente; recusando\n"); return 2; }
  data_start(dir);
  if (strcmp(data_dir(), dir)) { printf("dados_dir() != NUVIO_DADOS; recusando\n"); return 2; }
  { char path_str[700]; FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
    f = fopen(path_str, "w"); assert(f);
    fprintf(f, "idioma 0\n"); fclose(f);
    settings_dir(dir); }

  perFreq = (double)SDL_GetPerformanceFrequency();
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: painel de Salvos (medida)", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
#ifdef SP_COUNTER
  // The same FBO that main.c creates (the still background one).
  gfx_snap_start((int)NV_SCREEN_W, (int)NV_SCREEN_H);
#endif
  assert(txt_start("deploy/app", 1));
  tex_start(192);
  gfx_icons_dir("deploy/app/art");
  if (withHome) assert(home_start("deploy/app/art"));
  saved_start();
  populate();
  seedLocal();
  saved_apply_catalog();

  // Home settled before opening: without this the measurement catches the art
// loading in.
  for (i = 0; i < 120; i++) frame_(w, NULL);
  if (withHome) {
    for (i = 0; i < n; i++) frame_(w, &qs[i]);
    report("home sozinha", qs, n);
  }

  spanel_open();
  for (i = 0; i < 90; i++) {
    if (i == 89 && getenv("PERF_BMP")) setenv("PERF_BMP_AGORA", getenv("PERF_BMP"), 1);
    frame_(w, NULL);
  }
#ifdef SP_COUNTER
  { int r0 = spanel_n_rebuilds();
#endif
  for (i = 0; i < n; i++) frame_(w, &qs[i]);
  report("painel parado", qs, n);
#ifdef SP_COUNTER
  printf("reconstrucoes com o painel parado: %d em %d quadros\n",
         spanel_n_rebuilds() - r0, n);
  r0 = spanel_n_rebuilds();
#endif
  for (i = 0; i < n; i++) {
    if (i % 6 == 0) keycode(i < n / 2 ? SDLK_DOWN : SDLK_UP);
    frame_(w, &qs[i]);
  }
  report("painel navegando", qs, n);
#ifdef SP_COUNTER
  printf("reconstrucoes navegando: %d em %d quadros; fundo pintado %d vez(es) desde a abertura\n",
         spanel_n_rebuilds() - r0, n, spanel_n_bgs());
  }
#endif

  // THE COST OF A REBUILD: closing/opening calls rebuild() once.
  { Uint64 a, b; int k, rep = 50;
    a = SDL_GetPerformanceCounter();
    for (k = 0; k < rep; k++) { spanel_close(); spanel_open(); }
    b = SDL_GetPerformanceCounter();
    printf("reconstruir (abrir): %.3f ms cada\n", ms(a, b) / rep); }

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
