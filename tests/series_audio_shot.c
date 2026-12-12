// CAPTURE OF THE THREE AUDIENCE PANELS, without network and without interaction.
//
// It exists for the reason tests/settings_shot.c already records: a TV interface
// judged only by code comes out unreadable at 3 m. A chart is even worse — the
// typical defect (label too small, point on top of point, curve that vanishes
// against the background) shows up in no logic test.
//
// THE NUMBERS ARE REAL, measured on api.trakt.tv on 16/09/2026. There is no
// fake data here on purpose: an invented curve is always pretty, and the
// question the capture answers is whether the REAL curve reads well.
//
// Two sets, because they draw different paths:
//   breaking-bad S2  — whole season, nearly flat retention (97% at the end).
//   deep-space-nine S1 — E2 has MORE people than E1 (retention > 100%), and two
//     episodes come in WITHOUT /stats to show how the hole is drawn.
//
// IT DOES NOT CALL data_start ON PURPOSE: without it data_dir() is "" and
// the module neither reads nor writes any file — the capture does not touch the
// cache of whoever runs it.
#include "series_audio.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/series_audio.c"

typedef struct { int ep, rating; long w, p; int with, vot; } Fix;

// breaking-bad, season 2. ratings from /seasons/2?extended=full and the rest
// from /seasons/2/episodes/<n>/stats.
static const Fix BB[] = {
  {  1, 81, 364060, 423111, 10, 3445 },
  {  2, 84, 361321, 418989, 13, 3467 },
  {  3, 79, 360700, 417529,  8, 3278 },
  {  4, 78, 358789, 416703, 20, 3236 },
  {  5, 79, 358206, 415361, 14, 3224 },
  {  6, 81, 356977, 413054, 23, 3232 },
  {  7, 80, 357109, 413444, 15, 3203 },
  {  8, 84, 355875, 412309, 22, 3254 },
  {  9, 83, 354997, 411444, 21, 3201 },
  { 10, 80, 354231, 409979, 22, 3110 },
  { 11, 83, 353772, 408180, 13, 3131 },
  { 12, 85, 353026, 406882, 28, 3147 },
  { 13, 85, 353462, 407430, 20, 3171 }
};

// star-trek-deep-space-nine, season 1. Episodes 5 and 9 come in with
// watchers = 0: it is the state "/stats did not answer", which MUST be drawn
// as a hole and never as zero viewers.
static const Fix DS9[] = {
  {  1, 76, 25164, 38252, 13, 715 },
  {  2, 73, 25245, 31669,  4, 574 },
  {  3, 73, 24902, 31149,  4, 539 },
  {  4, 74, 24522, 30661,  8, 538 },
  {  5, 75,     0,     0,  0,   0 },
  {  6, 72, 24263, 30302,  6, 527 },
  {  7, 73, 23998, 29809,  6, 495 },
  {  8, 68, 23819, 29587,  5, 481 },
  {  9,  0,     0,     0,  0,   0 },
  { 10, 72, 23624, 29104,  5, 484 },
  { 11, 72, 23622, 29050,  6, 471 },
  { 12, 71, 23465, 28961,  3, 477 }
};

// --- DATA SHAPES THAT ARE NOT THE HAPPY ONE -----------------------------------
//
// The two seasons above are real and well behaved. What breaks a chart is not
// the pretty case: it is the season that is premiering, the one that collapses,
// the one with 24 episodes and the one with 3. These four are SYNTHETIC and are
// marked as such — the numbers are worth nothing beyond exercising the drawing.

// PREMIERING: six episodes aired and the seventh released yesterday, with 4%
// of E1's marks. It is the case that flattened the whole axis — the lowest
// value pulled the floor to 0 and the season became a straight line stuck to
// the ceiling.
static const Fix PREMIERE[] = {
  {  1, 82, 41000, 44200, 31, 980 },
  {  2, 80, 39800, 42500, 22, 910 },
  {  3, 83, 39100, 41600, 26, 903 },
  {  4, 79, 38400, 40900, 18, 871 },
  {  5, 84, 38050, 40500, 29, 884 },
  {  6, 81, 37600, 39800, 20, 842 },
  {  7, 86,  1620,  1690, 44, 120 }
};

// REALLY COLLAPSING: half the audience leaves by the end. Here NO point is an
// outlier and the scale has to show the whole drop, excluding nothing.
static const Fix DROP[] = {
  {  1, 74, 88000, 96000, 40, 2100 },
  {  2, 71, 79000, 84000, 22, 1800 },
  {  3, 66, 69000, 72000, 18, 1500 },
  {  4, 62, 61000, 63000, 12, 1220 },
  {  5, 58, 54000, 55500,  9,  980 },
  {  6, 55, 48000, 49000,  7,  830 },
  {  7, 52, 44000, 44800,  6,  760 },
  {  8, 61, 43000, 44000, 14,  910 }
};

// RISING, and with only three episodes: the minimum that makes a curve. It
// serves to see whether the episode axis and the extreme labels hold up at
// n = 3.
static const Fix SHORT[] = {
  {  1, 68, 12400, 13000,  5,  310 },
  {  2, 74, 12250, 13100,  9,  344 },
  {  3, 83, 12300, 14400, 21,  402 }
};

// TWENTY-FOUR episodes with holes: the SA_EP_MAX ceiling, which is where the
// labels and bars get tightest. Three episodes come in without /stats and two
// without a rating.
static const Fix LONG[] = {
  {  1, 78, 52000, 57000, 20, 1400 }, {  2, 76, 50800, 54000, 12, 1290 },
  {  3, 81, 50100, 53200, 18, 1330 }, {  4,  0, 49600, 52400,  9, 1210 },
  {  5, 74,     0,     0,  0,    0 }, {  6, 79, 48700, 51300, 11, 1180 },
  {  7, 83, 48200, 51000, 24, 1260 }, {  8, 77, 47800, 50100,  8, 1120 },
  {  9, 75, 47400, 49600,  7, 1090 }, { 10, 80, 47100, 49500, 15, 1150 },
  { 11, 72,     0,     0,  0,    0 }, { 12, 84, 46400, 49200, 28, 1240 },
  { 13, 79, 46100, 48300, 13, 1100 }, { 14, 76, 45800, 47900,  9, 1040 },
  { 15,  0, 45500, 47500,  6,  990 }, { 16, 82, 45200, 47600, 19, 1130 },
  { 17, 78, 44900, 46900, 10, 1020 }, { 18, 73, 44600, 46300,  5,  960 },
  { 19, 81, 44300, 46500, 16, 1080 }, { 20, 85, 44000, 46800, 31, 1190 },
  { 21, 77,     0,     0,  0,    0 }, { 22, 79, 43400, 45400, 12, 1010 },
  { 23, 83, 43100, 45600, 22, 1120 }, { 24, 88, 43000, 46900, 39, 1310 }
};

// --- THE TWO CASES ONLY THE TV SHOWED ---------------------------------------
//
// None of the seasons above has the FIRST episode as a named extreme, and none
// crosses the average in the middle. Those were precisely the two coverage
// holes the owner photographed on the C9.
//
// FIRST_BEST reproduces the family-guy S1 capture number by number: seven
// episodes, average 7.4, axis 7.1-7.7, and E1 as the BEST of the season with
// 7.5. The "E1 · 7.5" label is born clamped to the left edge of the plot, which
// is exactly where the axis ceiling label lives — and the two overlapped. It
// also crosses the average at about a third of the width, which is the second
// defect: the green tint ended in a vertical wall with a sharp corner.
static const Fix FIRST_BEST[] = {
  {  1, 75, 31000, 33800, 18, 720 },
  {  2, 74, 30100, 32400, 11, 664 },
  {  3, 73, 29500, 31600,  9, 631 },
  {  4, 73, 29000, 31000,  8, 618 },
  {  5, 74, 28700, 30800, 12, 640 },
  {  6, 73, 28300, 30100,  7, 602 },
  {  7, 74, 28100, 30200, 14, 655 }
};

// THE MIRROR: E1 as the WORST of the season. There the label goes BELOW the
// point, in the lower left corner, which is where the axis FLOOR label lives. If
// the fix only looked at the top, this case would stay broken.
static const Fix FIRST_WORST[] = {
  {  1, 69, 22000, 23100,  6, 410 },
  {  2, 71, 21600, 22900,  9, 432 },
  {  3, 72, 21300, 22800, 11, 448 },
  {  4, 71, 21000, 22400,  8, 430 },
  {  5, 73, 20800, 22500, 15, 466 },
  {  6, 72, 20600, 22100, 10, 451 },
  {  7, 75, 20500, 22600, 22, 498 }
};

static void load(const Fix *f, int n, const char *imdb, int temp,
                     long plSeries, long wtSeries, int sel) {
  int i;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < n && i < SA_EP_MAX; i++) {
    eps[i].ep = f[i].ep;
    eps[i].rating = f[i].rating;
    if (f[i].w > 0) {
      eps[i].has = 1;
      eps[i].watchers = f[i].w;
      eps[i].plays = f[i].p;
      eps[i].comments = f[i].with;
      eps[i].votes = f[i].vot;
    }
  }
  nEps = i;
  seasonCurrent = temp;
  snprintf(imdbCurrent, sizeof imdbCurrent, "%s", imdb);
  playsSeries = plSeries;
  watchersSeries = wtSeries;
  selected = sel;
  truncated = 0;
}

static void write_out(const char *name_str, SDL_Window *win) {
  unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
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
  SDL_GL_SwapWindow(win);
  printf("captura: %s  (%d desenhos gfx no quadro)\n", name_str, gfx_n_rect);
}

// One frame is not enough: text.c rasterizes at most TXT_BY_FRAME lines per
// frame (the ceiling exists so the TV does not choke when opening a screen), so
// the first pass comes out with almost all the text missing. Repeating until
// the cache fills is exactly what the device does in the first frames of the
// section.
// THE REAL FLOOR OF THIS PAGE, and not a flat black.
//
// The capture cleared the frame with NV_COR_FUNDO and drew the panels on top.
// That is NOT what the TV shows: detail.c draws these sections over the WORK'S
// BACKDROP FADED TO 15% (measured on the web stylesheet, `.detail-scrolled`
// takes the backdrop to opacity 0.15), and that is why a flat-colored box behind
// the chart shows up there as a plate stuck on top of the art — a defect that
// the flat-black capture did not show, because there was no art to cover.
//
// So the capture now paints the same floor: the same art, the same GFX_DETAIL,
// the same 0.15. Without this one cannot judge "more transparent background".
// THREE FLOORS, and not one. A veil tuned against ONE art is the same class of
// error as a harness cleared with black: it validates the drawing with total
// confidence against the only image that does not challenge it.
//
// 00.jpg is the easy case (desert, dark and low-contrast in the middle of the
// screen). 03 and 07 came from another agent's sections harness, and at least
// one of them puts a LIGHT FACE inside the plot area — which is where the 0.62
// veil failed: the dashed average line crossed the face and the "8.7"/"7.6"
// labels competed for space with eyebrow strokes.
static const char *const BGS[] = {
  "deploy/app/art/00.jpg",
  "deploy/app/art/03.jpg",
  "deploy/app/art/07.jpg"
};
#define N_BGS (int)(sizeof BGS / sizeof BGS[0])
static GLuint bgTex;
static const char *bgArt;

// tex_pump IS NOT OPTIONAL. The decode queue only moves when someone pumps
// it, and main.c:757 is the only place in the app that does so. A harness that
// forgets this call shows EVERY texture gray and still looks like it worked —
// it was the second floor defect found in the sections harness.
static void loadBg(int k) {
  int n;
  bgArt = BGS[k % N_BGS];
  bgTex = tex_get_hero(bgArt);
  for (n = 0; n < 400 && !bgTex; n++) {
    tex_pump(8);
    bgTex = tex_get_hero(bgArt);
    SDL_Delay(5);
  }
  for (n = 0; n < 40; n++) tex_pump(8);
  printf("chao: %s (tex %u, luminancia media %d/255)\n",
         bgArt, (unsigned)bgTex, tex_luminance(bgArt));
}

static void floorDaPage(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  if (!bgTex) return;
  gfx_tex_aspect_current = tex_aspect(bgArt);
  // 4th parameter = vignette strength; 0 = page already scrolled, which is the
  // state in which these sections are seen. alpha 0.15 = 1.0 * (1 - 0.85), the
  // computation in detail.c with pg = 1.
  gfx_rect(screen, bgTex, GFX_DETAIL, 0.0f, 0, 0, 0.0f, 0, 0, 0, 0.15f);
  gfx_tex_aspect_current = 0.0f;
}

static void drawSeveral(void (*f)(void), SDL_Window *win) {
  int i;
  for (i = 0; i < 40; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(8);
    gfx_new_frame();
    glClearColor(NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    floorDaPage();
    f();
    if (i < 39) SDL_GL_SwapWindow(win);
  }
  (void)win;
}

static void screenArcRadar(void) {
  GfxRect a = { NV_CONTENT_PAD, 70.0f, NV_SCREEN_W - NV_CONTENT_PAD * 2, 0 };
  GfxRect b = a;
  b.y = 560.0f;
  series_audio_arc(a);
  series_audio_radar(b);
}

static void screenDigital(void) {
  GfxRect d = { NV_CONTENT_PAD, 90.0f, NV_SCREEN_W - NV_CONTENT_PAD * 2, 0 };
  series_audio_digital(d);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-serieaud";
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
  w = SDL_CreateWindow("Nuvio: audiencia da serie", SDL_WINDOWPOS_CENTERED,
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
  tex_start(16);
  // Any art from the package will do: what is tested is whether the chart
  // coexists with a NON-UNIFORM floor a bit lighter than black, not which work.
  loadBg(0);

  // breaking-bad T2: 24126034 reproducoes / 404730 espectadores da serie.
  load(BB, (int)(sizeof BB / sizeof BB[0]), "tt0903747", 2,
           24126034L, 404730L, 7);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-bb.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-bb-digital.bmp", out2);
  write_out(name_str, w);

  // deep-space-nine T1: 4365144 / 29405.
  load(DS9, (int)(sizeof DS9 / sizeof DS9[0]), "tt0106145", 1,
           4365144L, 29405L, 1);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-ds9.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-ds9-digital.bmp", out2);
  write_out(name_str, w);

  // The four synthetic shapes. Each vector's comment says what it exercises; the
  // capture is the only proof that it really does.
  load(PREMIERE, (int)(sizeof PREMIERE / sizeof PREMIERE[0]), "tt9000001", 1,
           240000L, 41000L, 6);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-estreia.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-estreia-digital.bmp", out2);
  write_out(name_str, w);

  load(DROP, (int)(sizeof DROP / sizeof DROP[0]), "tt9000002", 1,
           520000L, 91000L, 3);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-queda.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-queda-digital.bmp", out2);
  write_out(name_str, w);

  load(SHORT, (int)(sizeof SHORT / sizeof SHORT[0]), "tt9000003", 1,
           39000L, 12500L, 2);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-curta.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-curta-digital.bmp", out2);
  write_out(name_str, w);

  // The 24-episode season comes in with `truncada` raised: it is the real state
  // of someone with more episodes than the request ceiling, and the footer must
  // say so.
  load(LONG, (int)(sizeof LONG / sizeof LONG[0]), "tt9000004", 1,
           3100000L, 53000L, 11);
  truncated = 1;
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-longa.bmp", out2);
  write_out(name_str, w);
  drawSeveral(screenDigital, w);
  snprintf(name_str, sizeof name_str, "%s-longa-digital.bmp", out2);
  write_out(name_str, w);

  load(FIRST_BEST, (int)(sizeof FIRST_BEST / sizeof FIRST_BEST[0]),
           "tt9000005", 1, 210000L, 31000L, 0);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-e1melhor.bmp", out2);
  write_out(name_str, w);

  load(FIRST_WORST, (int)(sizeof FIRST_WORST / sizeof FIRST_WORST[0]),
           "tt9000006", 1, 150000L, 22000L, 0);
  drawSeveral(screenArcRadar, w);
  snprintf(name_str, sizeof name_str, "%s-e1pior.bmp", out2);
  write_out(name_str, w);

  // THE SAME SEASON ON THE THREE FLOORS. It is the comparison that decides
  // whether the veil holds up with any art or only the one I picked.
  { int k;
    load(BB, (int)(sizeof BB / sizeof BB[0]), "tt0903747", 2,
             24126034L, 404730L, 7);
    for (k = 0; k < N_BGS; k++) {
      loadBg(k);
      drawSeveral(screenArcRadar, w);
      snprintf(name_str, sizeof name_str, "%s-chao%d.bmp", out2, k);
      write_out(name_str, w);
    }
    loadBg(0); }

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
