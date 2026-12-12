// CAPTURE OF THE SOURCES SHEET with the "Sua escolha anterior" mark.
//
// It exists because two regressions in this repository were only seen by LOOKING: the
// gfx_color radius is a FRACTION OF THE HEIGHT (not pixels), and a white focus ring
// over a light pill is invisible. A new text mark at 3 m distance falls into the
// same category — does it fit on the line? does it vanish under the highlight? does it collide with the
// provider?
//
// IT IS NOT IN THE SUITE (tools/test-all.sh skips *_shot.sh): it needs a GL window
// and a human eye. It does not call data_start: with no data folder, fontepref neither
// reads nor writes any file and the capture does not touch the ~/.nuvio of whoever runs it.
#include "streams.h"
#include "source_pref.h"
#include "badges.h"
#include "source_badges.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void source2(Stream *s, const char *provider, const char *label2,
                  const char *description, int height_px, int mp4, int dv) {
  memset(s, 0, sizeof *s);
  snprintf(s->provider, sizeof s->provider, "%s", provider);
  snprintf(s->label2, sizeof s->label2, "%s", label2);
  snprintf(s->description, sizeof s->description, "%s", description);
  snprintf(s->url, sizeof s->url, "https://exemplo.invalido/%s.mkv", provider);
  s->height_px = height_px; s->mp4 = mp4; s->dolbyVision = dv;
  s->sizeMB = height_px >= 2160 ? 11264 : 2048;
  // THE BADGE ROW IS THE SECOND ITEM THE CAPTURE NEEDS TO SHOW: in the app
  // it is filled in by stream_parse, which this capture does not use. Without this
  // line the base of the row comes out empty and the "white badge on a light row"
  // regression goes invisible in exactly the tool that exists to see it.
  s->badges = badges_detect(description);
  // Seeders come from the same text in the app (stream_parse).
  { int sd = source_seeders(description); if (sd >= 0) { s->seeders = sd; s->hasSeeders = 1; } }
}

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  for (i = 0; i < 60; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    stream_sheet_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    stream_sheet_draw(SDL_GetTicks());
    if (i == 59) {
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

static void keycode(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  stream_sheet_event(&e);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-fontepref";
  char name_str[600];
  SDL_Window *w;
  SDL_GLContext gl;
  Stream v[5];
  int i;

  // The focus capture uses the same Ocean accent as the sidebar album when
  // NUVIO_DADOS comes from the wrapper; the theme is still selectable from the environment.
  { const char *dir = getenv("NUVIO_DADOS");
    if (dir && *dir) {
      const char *themeEnv = getenv("NUVIO_SHOT_THEME");
      char path_str[700];
      FILE *f;
      int theme = themeEnv && *themeEnv ? atoi(themeEnv) : 2;
      if (theme < 0 || theme >= 12) theme = 2;
      snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
      f = fopen(path_str, "w"); assert(f);
      fprintf(f, "idioma 0\nselected_theme %d\n", theme);
      fclose(f);
      settings_dir(dir);
    } }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
#ifdef __APPLE__
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
#else
  // Linux preview (xvfb): the same GLES2 profile main.c asks for off macOS.
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
#endif
  w = SDL_CreateWindow("Nuvio: folha de fontes", SDL_WINDOWPOS_CENTERED,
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
  badges_load("deploy/app/art");   // whoever does this in the app is home.c

  source2(&v[0], "Torrentio", "Torrentio\n4k",
        "Silo.S02E05.2160p.ATVP.WEB-DL.DV.HDR10.DDP5.1.Atmos.HEVC.mp4\n\xf0\x9f\x91\xa4 152 \xf0\x9f\x92\xbe 11.2 GB", 2160, 1, 1);
  source2(&v[1], "Torrentio", "Torrentio\n1080p",
        "Silo.S02E05.1080p.WEB.x264.AAC5.1.mkv\n\xf0\x9f\x91\xa4 14 English", 1080, 0, 0);
  source2(&v[2], "AIOStreams", "AIOStreams\n1080p",
        "Silo.S02E05.1080p.DUAL.mkv\nDual Audio", 1080, 0, 0);
  // THE REMEMBERED ONE CARRIES BADGES ON PURPOSE: it is the row that receives THE MARK and the
  // highlight at the same time, so it is there that "light pill on light row" and
  // "white badge on light row" show up together.
  // THE ADDON NAME IS LONG ON PURPOSE: it is the wProv cut that decides whether
  // the provider line touches the mark, and with a 9-letter "Torrentio" the
  // slack is never exercised — the capture passed without proving anything.
  source2(&v[3], "Torrentio · RealDebrid · Cached", "Torrentio\n1080p",
        "Silo.S02E05.1080p.WEB-DL.x265.DDP5.1.DUBLADO.mkv\n\xf0\x9f\x91\xa4 3 \xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado", 1080, 0, 0);
  source2(&v[4], "Outro Addon", "Outro Addon 720p", "Silo.S02E05.720p.BluRay.DTS-HD.MA.5.1.mkv", 720, 0, 0);
  stream_set_list(v, 5);
  stream_sheet_context("T2:E5 · Silo");

  // THE DUBBED ONE IS THE REMEMBERED ONE (index 3), and the one PLAYING is the 4K (index 0):
  // it is the case worth looking at, because the two marks appear in the same
  // column on different rows.
  stream_set_current(0);
  stream_prefer(3);
  stream_sheet_open();
  // stream_sheet_open puts the focus on the one that is playing; going down to the remembered one
  // also shows how the mark behaves UNDER the highlight.
  keycode(SDLK_DOWN);   // from the button group to the list
  snprintf(name_str, sizeof name_str, "%s-folha.bmp", out2);
  capture(name_str, w);

  // THE REMEMBERED ONE (index 3) UNDER THE HIGHLIGHT. It is the only combination that proves
  // both things at once: the mark and the badge row over the LIGHT surface.
  // Without this capture only row 1 is left (badges without a mark) and row 4 (no mark
  // at all) — and that is how "light pill on light row" slipped by.
  for (i = 0; i < 2; i++) keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-folha-marca.bmp", out2);
  capture(name_str, w);

  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-folha-foco.bmp", out2);
  capture(name_str, w);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas da folha de fontes gravadas.");
  return 0;
}
