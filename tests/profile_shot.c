// CAPTURES OF THE PROFILE AND STATS SCREEN, no network and no Trakt account.
//
// It exists for the same reason as tests/profile_picker_visual.c: TV interface is not
// reviewed by reading code. The screen is looked at from 3 m, and text collisions,
// gray on gray and focus that cannot be found are invisible when reading the source — that is how
// the top notice ended up drawn TWICE and how the streak numeral
// went over its own caption.
//
// The snapshot is a fake ProfileData, with the shape trakt.c really produces:
// `parcial` on, `aviso` filled in (both together were the case where the notice
// appeared duplicated), name + user + period, a full month of
// irregular activity and four highlights with art from the PACKAGE — no network
// URL, no personal data.
//
// WHERE IT WRITES. This test does NOT write app data, but it calls data_start()
// as the app does, and so it refuses to run if data_dir() is not the
// disposable folder that tests/profile_shot.sh exports. The repo rule: never ~/.nuvio.
//
//   bash tests/profile_shot.sh [prefix]
#include "profile.h"
#include "settings.h"
#include "rail_shot.h"
#include "data.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *win;

static void keycode(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  profile_event(&e);
}

// 90 frames: enough for the entry spring to settle (NV_SPRING_SCREEN), for the focus one
// to close the measured 120 ms and for the art decode to go up to the GPU.
static void capture(const char *name_str) {
  int i;
  rail_shot_apply();
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame(); tex_new_frame(); tex_pump(6); gfx_new_frame();
    profile_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f); glClear(GL_COLOR_BUFFER_BIT);
    profile_draw(SDL_GetTicks());
    rail_shot_draw(MENU_PROFILE);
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
      SDL_FreeSurface(s); free(pix);
    }
    SDL_GL_SwapWindow(win); SDL_Delay(2);
  }
  printf("  %s  (preenchimento %.2f telas, %d desenhos)\n",
         name_str, gfx_fill, gfx_n_rect);
}

// THE REAL SHAPE of trakt.c's snapshot: a 30-day month starting on a Tuesday
// (firstDayWeek = 2), irregular activity with a peak, a streak in progress and
// the clipping notices the producer always turns on.
static void build(ProfileData *d) {
  static const unsigned short ATIV[30] = {
    0,2,0,1,0,0,3, 1,0,0,0,4,1,0, 0,1,1,0,7,2,0, 0,0,1,2,3,1, 2,1,1
  };
  static const char *TITLE[4] = {
    "Pluribus", "A Casa do Dragão", "Duna: Parte Dois",
    "Uma Série de Eventos Muito Longos com Nome Enorme"
  };
  static const char *DET[4] = { "T1E6", "T2E4", "Filme", "T3E11" };
  static const char *GEN[4] = { "Drama", "Science Fiction", "Action", "Comedy" };
  static const int GQ[4] = { 34, 21, 17, 9 };
  int i;
  memset(d, 0, sizeof *d);
  snprintf(d->name_str, sizeof d->name_str, "Perfil de teste");
  snprintf(d->user, sizeof d->user, "usuario-de-teste");
  snprintf(d->period, sizeof d->period, "SETEMBRO 2026");
  d->minutes = 2384; d->plays = 41; d->movies = 6; d->episodes = 35;
  d->nDays = 30; d->firstDayWeek = 2;
  for (i = 0; i < 30; i++) {
    d->activity[i] = ATIV[i];
    if (ATIV[i]) d->daysActiveMonth++;
  }
  d->streakCurrent = 3;
  d->nGenres = PROFILE_MAX_GENRES;
  for (i = 0; i < d->nGenres; i++) {
    snprintf(d->genres[i].name_str, sizeof d->genres[i].name_str, "%s", GEN[i]);
    d->genres[i].amount = GQ[i];
  }
  d->nHighlights = PROFILE_MAX_HIGHLIGHTS;
  for (i = 0; i < d->nHighlights; i++) {
    ProfileHighlight *p = &d->highlights[i];
    snprintf(p->id, sizeof p->id, "tt000000%d", i);
    snprintf(p->title_text, sizeof p->title_text, "%s", TITLE[i % 4]);
    snprintf(p->detail, sizeof p->detail, "%s", DET[i % 4]);
    snprintf(p->backdrop, sizeof p->backdrop, "deploy/app/art/0%d.jpg", i);
    p->plays = 9 - i * 2; p->minutes = 480 - i * 90;
  }
  // The two that trakt.c always turns on, and that made the notice come out duplicated.
  d->partial = 1;
  snprintf(d->notice, sizeof d->notice,
           "Recorte das 100 reproduções mais recentes do mês. Durações informadas pelo Trakt.");
}

int main(int argc, char **argv) {
  const char *prefix = argc > 1 ? argv[1] : "/tmp/nuvio-perfil";
  char name_str[600];
  ProfileData d;
  SDL_GLContext gl;
  int i;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  win = SDL_CreateWindow("Nuvio: revisão do Perfil e Stats",
                         SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(win);
  gl = SDL_GL_CreateContext(win); assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");

  // FOLDER GUARD. The argument of data_start is the ART folder, not a
  // diversion of the data: the diversion is the NUVIO_DADOS variable. Without this check
  // a graphical test writes to ~/.nuvio, the REAL data of whoever runs it.
  data_start(NULL);
  { const char *dir = data_dir();
    const char *tmp = getenv("NUVIO_TESTE_DIR");
    if (!tmp || !*tmp || !dir || strcmp(dir, tmp)) {
      fprintf(stderr,
              "perfil_shot: recusando rodar fora de uma pasta descartável.\n"
              "  dados_dir()=%s   NUVIO_TESTE_DIR=%s\n"
              "  Rode por tests/profile_shot.sh, que exporta NUVIO_DADOS.\n",
              dir && *dir ? dir : "(nenhuma)", tmp ? tmp : "(vazia)");
      return 1;
    } }

  // LANGUAGE AND THEME COMING FROM DISK, through the real path (settings_dir reads
  // ajustes.txt from the data folder). Two reasons:
  //   - "idioma 0" puts the interface in Portuguese; the factory default is ENGLISH
  //     (settings.c:620), and whoever reviews this screen reads Portuguese;
  //   - "selected_theme 2" is the OCEAN accent. The focus ring has to come out BLUE:
  //     it was hardcoded white on this screen (the old ring() used
  //     0.96/0.96/0.98), so the theme did nothing here. Blue next to the violet
  //     cells also shows that the THEME's accent and the DATA's violet
  //     are two roles, and not the same color.
  { char path_str[700]; FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    f = fopen(path_str, "w");
    assert(f);
    fprintf(f, "idioma 0\nselected_theme 2\n");
    fclose(f);
    settings_dir(data_dir()); }

  build(&d);

  // 1. LOADING: the skeleton has to fall into the same boxes as the real content.
  //    Compare this capture with the next one — nothing may jump out of place.
  profile_start(); profile_open(); profile_set_loading(1);
  snprintf(name_str, sizeof name_str, "%s-carregando.bmp", prefix);
  capture(name_str);

  // 2. READY, focus on the calendar (the first stop).
  profile_set_data(&d);
  snprintf(name_str, sizeof name_str, "%s-calendario.bmp", prefix);
  capture(name_str);

  // 3. Walking through the calendar: one week down and three days right,
  //    so the ring lands on a lit-up day in the middle of the grid.
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  for (i = 0; i < 4; i++) keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-dia.bmp", prefix);
  capture(name_str);

  // 4. The second stop: right until the end of the month passes to the highlights.
  for (i = 0; i < 40; i++) keycode(SDLK_RIGHT);
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-destaques.bmp", prefix);
  capture(name_str);

  // 5. NO IDENTITY AND NO GENRE: the Trakt case that only returns history.
  //    The numbers band must not collapse or shift the sections below.
  { ProfileData m = d;
    m.name_str[0] = m.user[0] = m.avatar[0] = 0;
    m.nGenres = 0; m.minutes = 0; m.streakComplete = 1;
    profile_set_data(&m); }
  snprintf(name_str, sizeof name_str, "%s-sem-identidade.bmp", prefix);
  capture(name_str);

  // 6. ESTADO VAZIO: sem snapshot, OK pede nova tentativa.
  profile_set_data(NULL);
  profile_set_state(PROFILE_STATE_DISCONNECTED, NULL);
  snprintf(name_str, sizeof name_str, "%s-vazio.bmp", prefix);
  capture(name_str);

  tex_end(); txt_end(); gfx_end();
  SDL_GL_DeleteContext(gl); SDL_DestroyWindow(win); SDL_Quit();
  puts("PASS: capturas do Perfil e Stats gravadas.");
  return 0;
}
