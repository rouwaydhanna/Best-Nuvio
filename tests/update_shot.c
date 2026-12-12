// CAPTURE OF THE UPDATE CARD, in the four states that matter.
//
// It exists because this card is the only one in the interface that CANNOT BE PHOTOGRAPHED
// using the app: it only opens when there is a newer version on GitHub than the
// installed one, and the branch with buttons and bar only exists where the Homebrew Channel is.
// Photographing for real would require holding a release, a rooted TV and the
// right moment all at once — that is why the image 20-update.png was
// missing from the second post's album for two days.
//
// It includes src/update.c: tagNew, notas, estado and the bar are static, and
// seeding from inside is the only way to stage the four cases without a network.
#include "../src/update.c"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

// THE FLOOR MATTERS, and this has already cost two polishing rounds in this codebase: the
// card lives ON TOP OF THE HOME, and a harness that clears the screen to black validates a
// drawing that on the TV appears over art. Here the home is not assembled, so the
// most honest thing that can be done is the background art with the same veil
// that the home uses behind a modal card.
static void floorOfHome(GLuint art_img) {
  if (art_img) {
    gfx_tex_aspect_current = 0.0f;
    gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, art_img, GFX_BG,
             0.0f, 0, 0, 0.0f, 1, 1, 1, 1);
  }
}

// Size of the captured frame. 1920x1080 is the LG's; 1280x720 is that of the TVs
// that draw at 720p (older Tizen, LG 2015), where the layout is the same but the
// clip (glScissor) is converted to buffer pixels — and where a scale error
// would cut the notes in the wrong place.
static int capW = 1920, capH = 1080;

static void capture(const char *name_str, SDL_Window *win, GLuint art_img) {
  int i;
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    gfx_new_frame();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    floorOfHome(art_img);
    update_update(1.0f / 60.0f, SDL_GetTicks());
    update_draw(SDL_GetTicks());
    if (i == 89) {
      unsigned char *pix = malloc((size_t)capW * capH * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, capW, capH, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, capW, capH, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < capH; y++)
        memcpy((char *)s->pixels + y * s->pitch,
               pix + (size_t)(capH - 1 - y) * capW * 4, (size_t)capW * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
}

// The notes come from the GitHub release in Markdown and go through clearRatings before
// reaching the screen. Seeding the RAW MARKDOWN, and not the already-cleaned text, is what makes
// the capture also prove the section cutter and the markup cutter.
static const char MD[] =
  "## Added\n"
  "- Schedule screen: every show you follow on a time axis, with reminders\n"
  "- Lists in the Library: Trakt, Simkl and your Nuvio collections\n"
  "- Audience charts and famous quotes on a title's page\n"
  "\n"
  "## Fixed\n"
  "- Focus is filled, never outlined, across the whole interface\n"
  "- Channel logos no longer draw a black box around the mark\n"
  "\n"
  "## Notes\n"
  "Install with the Homebrew Channel or Developer Mode.\n";

// The notes as really published, read from the catalog. The capture follows
// the next long release without keeping an old copy of the text in this harness.
static char mdLong[16384];
static void readRatingsLong(void) {
  FILE *f = fopen("lab-catalog/releases/latest.json", "rb");
  char json[24576];
  size_t n;
  assert(f);
  n = fread(json, 1, sizeof json - 1, f);
  json[n] = 0;
  fclose(f);
  assert(textJson(json, "body", mdLong, sizeof mdLong));
  assert(strstr(mdLong, "## Fontes e plugins") != NULL);
}

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  update_event(&e);
}

static void seedMd(const char *md, int howState, float pct, const char *step) {
  snprintf(tagNew, sizeof tagNew, "%s", "1.2.0");
  clearRatings(md, ratings, sizeof ratings);
  snprintf(ipkUrl, sizeof ipkUrl, "%s",
           "https://github.com/alenkpedro/better-nuvio/releases/download/"
           "v1.2.0/space.nuvio.native.legacy_1.2.0_arm.ipk");
  state = howState;
  instPct = pct;
  snprintf(instStep, sizeof instStep, "%s", step ? step : "");
  is_open = 1; shown = 1; entry = 1.0f;
  restartView();
}
static void seed(int howState, float pct, const char *step) {
  seedMd(MD, howState, pct, step);
}

// LONG NOTES: the footer must not move and the scroll must reach the
// end. `sufixo` tells 1080p from 720p.
static void longs(SDL_Window *w, GLuint art_img, const char *out2, const char *suffix) {
  char name_str[600];
  int i;
  float max;
  seedMd(mdLong, AT_STOPPED, 0.0f, "");
  snprintf(name_str, sizeof name_str, "%s-longo-topo%s.bmp", out2, suffix);
  capture(name_str, w, art_img);
  max = scrollMax();
  // Focus starts on the primary, the notes window ends before the footer and the
  // 1.4.5 text does not fit in it (otherwise this case would prove nothing).
  assert(focus == 0);
  assert(max > 0.0f);
  assert(AT_Y + AT_H - AT_FOOTER_H <= AT_Y + AT_H - 96.0f);
  for (i = 0; i < 40; i++) keycode(SDLK_DOWN);
  assert(scrollTarget == max);
  assert(focus == 0);            // scrolling does not move the buttons' focus
  snprintf(name_str, sizeof name_str, "%s-longo-fim%s.bmp", out2, suffix);
  capture(name_str, w, art_img);
  // Reached the end (the drawing re-clamps with the frame's viewH, hence the slack).
  assert(scroll > max - 1.0f && scroll <= max + 1.0f);
  // NO INSTALLER (the Tizen case): same fixed footer, with the address.
  seedMd(mdLong, AT_STOPPED, 0.0f, "");
  ipkUrl[0] = 0;
  snprintf(name_str, sizeof name_str, "%s-longo-tizen%s.bmp", out2, suffix);
  capture(name_str, w, art_img);
  for (i = 0; i < 3; i++) keycode(SDLK_UP);
  assert(scrollTarget == 0.0f);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-update";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  GLuint art_img;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: cartao de atualizacao", SDL_WINDOWPOS_CENTERED,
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
  mtx = SDL_CreateMutex();

  art_img = tex_get("deploy/app/art/00.jpg");
  { int i; for (i = 0; i < 40 && !art_img; i++) { tex_pump(6);
      art_img = tex_get("deploy/app/art/00.jpg"); SDL_Delay(16); } }

  seed(AT_STOPPED, 0.0f, "");
  snprintf(name_str, sizeof name_str, "%s-aviso.bmp", out2);
  capture(name_str, w, art_img);

  focus = 1;   // "Depois"
  snprintf(name_str, sizeof name_str, "%s-depois.bmp", out2);
  capture(name_str, w, art_img);

  seed(AT_INSTALLING, 62.0f, "Downloading");
  snprintf(name_str, sizeof name_str, "%s-baixando.bmp", out2);
  capture(name_str, w, art_img);

  seed(AT_READY, 100.0f, "");
  snprintf(name_str, sizeof name_str, "%s-pronto.bmp", out2);
  capture(name_str, w, art_img);

  readRatingsLong();
  longs(w, art_img, out2, "");
  capW = 1280; capH = 720;
  SDL_SetWindowSize(w, capW, capH);
  glViewport(0, 0, capW, capH);
  gfx_size_target(capW, capH);
  longs(w, art_img, out2, "-720p");

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas do cartao de atualizacao gravadas.");
  return 0;
}
