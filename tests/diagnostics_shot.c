// CAPTURES OF THE "Diagnostico e otimizacao" SCREEN, with no network and no
// interaction.
//
// The states are built by hand in `d` (the .c is included) with the NUMBERS FROM
// THE C9 REPORT OF 22/09 (manifests 2513 ms, catalogs 1402, arts 1886, sources
// 5446, 35 of 300 MB), so the screen is judged with real-size values — the
// overlap defects only showed up with them. English by default, because that's
// how the owner's app is; NUVIO_SHOT_PT=1 switches.
//
// NUVIO_DADOS is a temporary folder (see the .sh): ajustes.txt and the approved
// profile are written there, never into the data of whoever runs it.
#include "../src/diagnostics.c"
#include "rail_shot.h"
#include <SDL2/SDL_image.h>
#include <assert.h>

// Hidden window and drawing into an FBO (explorar_shot's pattern): nothing
// appears on the screen of whoever runs it.
static GLuint fbo, fboTex;

static void capture(const char *name_str, SDL_Window *win, int screen) {
  int i;
  rail_shot_apply();
  for (i = 0; i < 40; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (screen) settings_draw(SDL_GetTicks());
    else diagnostics_draw(SDL_GetTicks());
    rail_shot_draw(MENU_SETTINGS);
    if (i == 39) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glFinish();
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    (void)win;
  }
  printf("captura: %s\n", name_str);
}

static void resultC9(void) {
  atomic_store(&d.state, 2);
  d.intro = 0;
  d.mode = DIAG_QUALITY;
  atomic_store(&d.total, 12 + 15);
  atomic_store(&d.made_ones, 12 + 15);
  d.nAddon = 12;
  d.manifestMs = 2513; d.catalogMs = 1402; d.assetsMs = 1886; d.streamMs = 5446;
  d.imagesOk = 4; d.streamOk = 2;
  d.source2[PTV_SOURCE_CATALOG] = (PtvSource){ 3, 0, 0, 1260, 2550000, 1920, 1080 };
  d.source2[PTV_SOURCE_METAHUB]  = (PtvSource){ 3, 0, 0, 1320, 2550000, 1920, 1080 };
  d.source2[PTV_SOURCE_TMDB]     = (PtvSource){ 3, 0, 2610, 3180, 910000, 1280, 720 };
  d.source2[PTV_SOURCE_TRAKT]    = (PtvSource){ 2, 1, 2890, 2200, 640000, 1280, 720 };
  d.source2[PTV_SOURCE_LOGO]     = (PtvSource){ 3, 0, 0, 540, 96000, 800, 310 };
  d.sourcesMs = 1260 + 1320 + 2610 + 3180 + 2890 + 2200 + 540;
  d.perfBefore = (PtvProfile){ 128, 4, 1920 };
  d.perfCand = (PtvProfile){ 300, 4, 1920 };
  d.medCold = (PtvMeasure){ 3120, 10, 0, 41, 0 };
  d.medBefore = (PtvMeasure){ 1886, 10, 0, 33, 0 };
  d.medAfter = (PtvMeasure){ 1650, 10, 0, 30, 0 };
  d.app = DA_KEPT;
  d.sent = 1;
  d.sug = (PtvSuggestion){ 1, PTV_SOURCE_METAHUB, 1, PTV_SOURCE_TMDB, PTV_SOURCE_CATALOG, 1930, 420 };
  d.sugState = DS_PROPOSAL;
  d.report[0] = 'x';
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-diag";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  int pt = getenv("NUVIO_SHOT_PT") && *getenv("NUVIO_SHOT_PT") == '1';

  assert(dir && *dir);
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  data_start(dir);
  assert(!strcmp(data_dir(), dir));
  { char path_str[600];
    FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
    f = fopen(path_str, "w");
    assert(f);
    fprintf(f, "idioma %d\nanimacoes 0\n", pt ? 0 : 1);
    fclose(f); }
  settings_dir(dir);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: captura do diagnostico", 0, 0, 64, 64,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");
  // The C9: 2245 MB of RAM don't exist on the Mac (no /proc); what the screen
  // shows of the profile comes from this machine's real tex_cache, the times are
  // the TV's.

  diagnostics_start();
  d.intro = 0;
  snprintf(name_str, sizeof name_str, "%s-1-inicio.bmp", out2);
  capture(name_str, w, 0);

  focusMode = 1;
  snprintf(name_str, sizeof name_str, "%s-2-inicio-desempenho.bmp", out2);
  capture(name_str, w, 0);
  focusMode = 0;

  atomic_store(&d.state, 1);
  atomic_store(&d.phase, 4);
  atomic_store(&d.total, 27);
  atomic_store(&d.made_ones, 27);
  snprintf(name_str, sizeof name_str, "%s-3-rodando.bmp", out2);
  capture(name_str, w, 0);

  resultC9();
  snprintf(name_str, sizeof name_str, "%s-4-resultado.bmp", out2);
  capture(name_str, w, 0);

  // The other outcome: worse retest, restored on its own; suggestion undone;
  // submission without a receipt, with the resend button; focus on the second
  // button.
  resultC9();
  d.medAfter = (PtvMeasure){ 2710, 10, 0, 64, 0 };
  d.app = DA_RESTORED_AUTO;
  d.reason = "Artwork got slower after the change";
  d.sugState = DS_UNDONE;
  d.sugReason = "Artwork got slower after the change";
  d.sent = 0; d.sendFailed = 1;
  d.button = 1;
  snprintf(name_str, sizeof name_str, "%s-5-restaurado.bmp", out2);
  capture(name_str, w, 0);

  // SPEED TEST. Fake addons just for the name on the line (no request goes out:
  // the thread isn't created, the state is built by hand).
  d.button = 0;
  atomic_store(&d.state, 0);
  focusLine = 1;
  snprintf(name_str, sizeof name_str, "%s-7-inicio-velocidade.bmp", out2);
  capture(name_str, w, 0);
  focusLine = 0;
  addons_add("Torrentio", "https://exemplo.invalid/a/manifest.json");
  addons_add("AIOStreams", "https://exemplo.invalid/b/manifest.json");
  addons_add("Comet", "https://exemplo.invalid/c/manifest.json");
  addons_add("MediaFusion", "https://exemplo.invalid/d/manifest.json");
  addons_add("OpenSubtitles v3", "https://exemplo.invalid/e/manifest.json");
  memset(&vz, 0, sizeof vz);
  vz.is_open = 1;
  vz.nAddon = 5;
  vz.addon[0] = (EmptyAddon){ 1, 812, 200, 1, 34, 3 };
  vz.addon[1] = (EmptyAddon){ 1, 2410, 200, 1, 112, 3 };
  vz.addon[2] = (EmptyAddon){ 1, 1333, 200, 1, 18, 2 };
  vz.addon[3] = (EmptyAddon){ 1, 6004, 0, 0, 0, 0 };
  vz.addon[4] = (EmptyAddon){ 1, 390, 404, 0, 0, 0 };
  { static const int A[8] = { 41000, 44000, 39000, 22000, 45000, 43000, 40000, 38000 };
    static const int B[8] = { 30000, 29000, 12000, 31000, 33000, 28000, 30000, 27000 };
    memcpy(vz.source2[0].kbps, A, sizeof A); vz.source2[0].n = 8;
    memcpy(vz.source2[1].kbps, B, sizeof B); vz.source2[1].n = 8;
    throughput_summarize(A, 8, &vz.source2[0].r);
    throughput_summarize(B, 8, &vz.source2[1].r);
    memcpy(vz.sample, A, sizeof A); memcpy(vz.sample + 8, B, sizeof B);
    vz.nSample = 16; }
  atomic_store(&vz.state, 1);
  atomic_store(&vz.phase, 2);
  atomic_store(&vz.total, 8);
  atomic_store(&vz.made_ones, 6);
  atomic_store(&vz.nSource, 1);
  vz.sourceIniMs = SDL_GetTicks();
  snprintf(name_str, sizeof name_str, "%s-8-velocidade-rodando.bmp", out2);
  capture(name_str, w, 0);

  atomic_store(&vz.nSource, 2);
  vz.tried = 3;
  throughput_summarize(vz.sample, vz.nSample, &vz.summary);
  vz.result = VR_OK;
  atomic_store(&vz.state, 2);
  snprintf(name_str, sizeof name_str, "%s-9-velocidade-resultado.bmp", out2);
  capture(name_str, w, 0);

  // Samsung with a CDN without CORS: says it didn't measure, no invented number.
  atomic_store(&vz.nSource, 0);
  vz.nSample = 0;
  memset(&vz.summary, 0, sizeof vz.summary);
  vz.result = VR_BROWSER;
  snprintf(name_str, sizeof name_str, "%s-10-velocidade-navegador.bmp", out2);
  capture(name_str, w, 0);
  memset(&vz, 0, sizeof vz);

  // Settings header with the category count.
  settings_start();
  snprintf(name_str, sizeof name_str, "%s-6-ajustes.bmp", out2);
  capture(name_str, w, 1);

  diagnostics_end();
  tex_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
