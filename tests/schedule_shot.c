// AGENDA CAPTURES, with no interaction and no network.
//
// It exists for the reason tests/settings_shot.c and tests/social_shot.c already
// record: a TV interface judged by code alone comes out unreadable at 3 m. Two
// traps already caught in this repository ONLY show up by looking: the
// gfx_color radius is a FRACTION OF THE HEIGHT (passing pixels draws a capsule), and light text
// on a light surface disappears.
//
// What each photo proves:
//   -vazia          the state of someone who follows nothing — the screen must
//                   explain what to do, not stay black;
//   -hoje           the TIMELINE at the top: the "HOJE" origin strip, the node with
//                   the aura of today's premiere, the numerals aligned against the axis
//                   and the synopsis the focused row opens;
//   -curta          the SAME right column with a ONE-line synopsis: it is the
//                   case that left the old slab with its bottom third
//                   empty, and now the row has the same height as the others;
//   -mes            the month strip when the calendar rolls over, the long wait
//                   ("em N semanas") without the long-form date swallowing the column,
//                   and the focused row WITHOUT a synopsis — the right column stays
//                   empty on purpose, instead of getting filler;
//   -mesvazio       today in AUGUST with the first premiere in SEPTEMBER. Proves the
//                   defect the owner photographed: TWO month headers came out
//                   and the upper one had no row beneath it. It must come out ONE.
//   -semdata        the separator, the DASHED axis and the ended /
//                   canceled series with the STATUS in place of the numeral;
//   -reduzido       the same screen with "reduce animations": the alarm clock does not
//                   shake and the waves stay still and opaque — the reminder's state
//                   MUST NOT depend on animating;
//   -aviso          the expired reminder card, which is the only notice that a
//                   TV with no push can give;
//   -menu           the sidebar open with the Agenda item and the new icon;
//   -semchave       the Agenda WITHOUT a TMDB key (the owner's Samsung, 22/09):
//                   series that only progress/reminder knows, filled in
//                   by this capture's FAKE Cinemeta — name, poster, date and
//                   genre in place of "Serie" and the gray rectangle —, the
//                   amber source notice under the caption and "Sem data
//                   confirmada" on the series that no source dated;
//   -tmdbdesligado  the same with the key in the package and the TMDB setting off:
//                   the notice now points to Ajustes > Integracoes > TMDB;
//   -lembrete-*     the four states of the circular reminder button in the hero:
//                   off/on, at rest/focused. On at rest is
//                   the EMERALD circle; focused is the light surface with the
//                   dark clock, and the line above it becomes the button's
//                   caption — which is the only name a mute circular button has.
//
// THE DATA COMES IN THROUGH THE DISK (agenda-p1.txt and lembretes-p1.txt inside
// NUVIO_DADOS), as in social_shot.c: that way the photo also proves the file
// FORMAT — if it changes and the reading does not follow, the screen comes out empty.
#include "schedule.h"
#include "schedule_ui.h"
#include "news.h"
#include "layout.h"
#include "schedule_notice.h"
#include "menu.h"
#include "detail.h"
#include "home.h"
#include "catalog.h"
#include "data.h"
#include "settings.h"
#include "rail_shot.h"
#include "profiles.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "discovery.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DES_SCHEDULE = 0, DES_NOTICE, DES_MENU, DES_DETAIL };
// Settings written to disk and read by settings_dir: it is the public path for
// choosing language and "reduce animations" without a test setter. The keys are the
// same as ajustes.txt on the device.
// NUVIO_SHOT_THEME is optional to prove the accent states without changing the default.
// LANGUAGE BY ENVIRONMENT VARIABLE, with Portuguese as the default.
//
// The captures from this harness serve TWO audiences: the work's check,
// which is done in Portuguese like the rest of the repository, and the post's
// English album. Recompiling to switch language is the kind of friction that gets someone
// to publish the wrong capture — NUVIO_SHOT_EN=1 solves it without touching the code.
static void settingsOfTest(int langEnglish, int animReduced) {
  char path_str[600];
  const char *themeEnv = getenv("NUVIO_SHOT_THEME");
  FILE *f;
  { const char *en = getenv("NUVIO_SHOT_EN");
    if (en && *en && *en != '0') langEnglish = 1; }
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
  f = fopen(path_str, "w");
  if (!f) return;
  fprintf(f, "idioma %d\nanimacoes %d\n", langEnglish, animReduced);
  if (themeEnv && *themeEnv) {
    char *end_pos;
    long theme = strtol(themeEnv, &end_pos, 10);
    if (*end_pos == '\0' && theme >= 0 && theme < 12)
      fprintf(f, "selected_theme %ld\n", theme);
  }
  fclose(f);
  settings_dir(data_dir());
}
static int oThat;

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  if (oThat == DES_MENU) menu_event(&e);
  else { schedule_ui_event(&e); e.type = SDL_KEYUP; schedule_ui_event(&e); }
}
// OK HELD on the Agenda: KEYDOWN, wait for NV_HOLD_MS to pass, KEYUP — and it is on
// KEYUP that agendaui decides between reminder (tap) and context menu.
static void holdOk(void) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
  schedule_ui_event(&e);
  SDL_Delay(NV_HOLD_MS + 100);
  e.type = SDL_KEYUP;
  schedule_ui_event(&e);
}

static void keyDet(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  detail_event(&e);
  e.type = SDL_KEYUP;
  detail_event(&e);
}

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  rail_shot_apply();
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    // WIDE decode BUDGET per frame. With 6 (the device's value,
    // where artwork arrives over several seconds) the hero captures came out
    // with the background empty or not, depending on the luck of the race — and a photo that
    // changes from one run to the next is no use for judging anything.
    tex_pump(32);
    gfx_new_frame();
    switch (oThat) {
      case DES_NOTICE:   schedule_notice_update(1.0f / 60.0f, SDL_GetTicks()); break;
      case DES_MENU:    menu_update(1.0f / 60.0f, SDL_GetTicks());       break;
      case DES_DETAIL: detail_update(1.0f / 60.0f, SDL_GetTicks());     break;
      default:          schedule_ui_update(1.0f / 60.0f, SDL_GetTicks());   break;
    }
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    switch (oThat) {
      case DES_NOTICE:   schedule_notice_draw(SDL_GetTicks()); break;
      case DES_MENU:    menu_draw(SDL_GetTicks());       break;
      case DES_DETAIL: detail_draw(SDL_GetTicks());     break;
      default:          schedule_ui_draw(SDL_GetTicks());   break;
    }
    if (oThat != DES_MENU && oThat != DES_DETAIL) rail_shot_draw(MENU_SCHEDULE);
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
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
  // SCREEN TEXTURE COST, per capture. The Agenda draws a poster per row
  // and the decode ceiling comes from the drawing WIDTH (tex_get_larg), so
  // changing the poster size changes the screen's memory — and without a number the
  // discussion becomes taste. `quentes` is what was drawn in this frame or in the
  // previous one, which is exactly the set the screen needs.
  { int it, pend, q; long b, bq;
    tex_stats(&it, &pend, &b, &q, &bq);
    printf("[tex] %s: quentes=%d %ld KB (cache %d itens, %ld KB)\n",
           name_str, q, bq / 1024, it, b / 1024); }
}

// A line of agenda-p1.txt, in the format schedule.c reads:
// imdb TAB titulo TAB poster TAB situacao TAB temp TAB ep TAB nameEp TAB
// dataNext TAB dataUlt TAB visto TAB sinopse TAB kindEp TAB rede TAB duracao
// TAB temporadas
//
// The last five came in with the timeline. Writing through HERE, and not through
// schedule_register_extra, is what makes the photo also prove the file
// FORMAT: if writing and reading disagree, the screen comes out without a synopsis and the
// capture shows it.
static void putsLine(char *dst, size_t size, const char *imdb, const char *title_text,
                     const char *poster, int sit, int t, int e,
                     const char *nameEp, const char *next, const char *ult,
                     const char *synopsis, const char *kindEp, const char *net,
                     int duration, int seasons) {
  size_t n = strlen(dst);
  snprintf(dst + n, size - n,
           "%s\t%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%lld\t%s\t%s\t%s\t%d\t%d\n",
           imdb, title_text, poster, sit, t, e, nameEp, next, ult, 4000000000LL,
           synopsis, kindEp, net, duration, seasons);
}

// The FAKE CINEMETA of the -semchave capture. The posters are local files: the
// capture has no network, and tex_get_larg reads a disk path the same way.
// tt5550004 does not exist (404): it is the series that is left with the fallback name.
static char *cinemetaFake(const char *url, int seconds, const char *const *cab, int *st) {
  static const struct { const char *id, *json; } R[] = {
    { "tt5550001", "{\"meta\":{\"name\":\"Slow Horses\",\"status\":\"Continuing\","
      "\"poster\":\"deploy/app/art/07.jpg\",\"genres\":[\"Thriller\"],\"runtime\":\"48 min\","
      "\"videos\":[{\"season\":5,\"episode\":2,\"name\":\"Missing Persons\",\"released\":\"2026-09-10T05:00:00.000Z\"},"
      "{\"season\":5,\"episode\":3,\"name\":\"Uncle Sam\",\"released\":\"2026-09-18T05:00:00.000Z\","
      "\"overview\":\"Lamb descobre quem mandou seguir River.\"}]}}" },
    { "tt5550002", "{\"meta\":{\"name\":\"The Diplomat\",\"status\":\"Continuing\","
      "\"poster\":\"deploy/app/art/08.jpg\",\"genres\":[\"Drama\"],\"runtime\":\"50 min\","
      "\"videos\":[{\"season\":3,\"episode\":1,\"name\":\"Estreia\",\"released\":\"2026-10-02T08:00:00.000Z\"}]}}" },
    { "tt5550003", "{\"meta\":{\"name\":\"Only Murders in the Building\","
      "\"poster\":\"deploy/app/art/09.jpg\",\"genres\":[\"Comedy\"],"
      "\"videos\":[{\"season\":6,\"episode\":1,\"name\":\"Sem dia\"}]}}" },
    { "tt5550005", "{\"meta\":{\"name\":\"Mindhunter\",\"status\":\"Ended\","
      "\"poster\":\"deploy/app/art/10.jpg\",\"genres\":[\"Crime\"],\"runtime\":\"60 min\","
      "\"videos\":[{\"season\":2,\"episode\":9,\"name\":\"Final\",\"released\":\"2019-08-16T07:00:00.000Z\"}]}}" },
  };
  size_t i;
  (void)seconds; (void)cab;
  *st = 404;
  if (!strstr(url, "v3-cinemeta.strem.io/meta/series/")) return NULL;
  for (i = 0; i < sizeof R / sizeof R[0]; i++)
    if (strstr(url, R[i].id)) { *st = 200; return strdup(R[i].json); }
  return NULL;
}

// Waits for the agenda thread and lets the screen reassemble (schedule_ui_update reassembles
// on the 1 -> 0 edge of schedule_updating).
static void waitThread(void) {
  int k;
  for (k = 0; k < 300 && schedule_updating(); k++) SDL_Delay(10);
  printf("schedule thread finished: %d\n", !schedule_updating());
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-agenda";
  char name_str[600];
  char cache[20000] = "";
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
  w = SDL_CreateWindow("Nuvio: Schedule review", SDL_WINDOWPOS_CENTERED,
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
  tex_start(160);
  gfx_icons_dir("deploy/app/art");

  data_start(".");
  { const char *expected = getenv("NUVIO_DADOS");
    if (!expected || !expected[0] || strcmp(data_dir(), expected)) {
      printf("FAILED: dados_dir() is [%s], expected [%s]. Run through tests/schedule_shot.sh.\n",
             data_dir(), expected ? expected : "(vazia)");
      return 1;
    } }
  schedule_set_today("2026-09-16");
  // Portuguese: the translation table's key IS Portuguese, and it is in it that the owner
  // judges the screen. With the English build the new words (the ones that have not yet
  // entered lang_tab.h) would show up loose in the middle of English and the photo
  // would say more about the table than about the design.
  settingsOfTest(0, 0);

  // --- 1. THE EMPTY STATE ----------------------------------------------------
  schedule_start();
  schedule_build();
  snprintf(name_str, sizeof name_str, "%s-vazia.bmp", out2);
  capture(name_str, w);

  // --- the data, through the disk -------------------------------------------
  //
  // The synopses are MADE UP, and may only be here: the TMDB body does not enter
  // the test (there is no network) and what the photo needs to prove is that two lines of
  // synopsis fit and get cut. None of them gets anywhere near the device.
  putsLine(cache, sizeof cache, "tt10255564", "Foundation",
           "deploy/app/art/00.jpg", AG_RETURNING, 3, 9, "The Last Empress",
           "2026-09-16", "2026-09-12",
           "Gaal and Salvor reach Trantor on the day the Empire announces the "
           "end of the genetic dynasty, and the Foundation has to decide whether "
           "the Plan is still worth anything after three hundred years.",
           "finale", "Apple TV+", 58, 3);
  putsLine(cache, sizeof cache, "tt1520211", "The Last of Us",
           "deploy/app/art/01.jpg", AG_RETURNING, 2, 4, "Day One",
           "2026-09-17", "2026-09-10",
           "Ellie atravessa Seattle sozinha.",
           "standard", "HBO", 52, 2);
  putsLine(cache, sizeof cache, "tt2661044", "Severance",
           "deploy/app/art/02.jpg", AG_RETURNING, 3, 1, "The Other Half",
           "2026-09-19", "2025-03-21",
           "Mark acorda do outro lado do andar severado e encontra uma porta que "
           "não existia no mapa do departamento.",
           "premiere", "Apple TV+", 47, 3);
  putsLine(cache, sizeof cache, "tt7366338", "Andor",
           "deploy/app/art/03.jpg", AG_RETURNING, 3, 1, "", "2026-11-04", "",
           "", "premiere", "Disney+", 44, 2);
  putsLine(cache, sizeof cache, "tt0944947", "Succession",
           "deploy/app/art/04.jpg", AG_RETURNING, 0, 0, "", "", "2026-02-11",
           "", "", "HBO", 62, 4);
  putsLine(cache, sizeof cache, "tt0903747", "Breaking Bad",
           "deploy/app/art/05.jpg", AG_FINISHED, 0, 0, "", "", "2013-09-29",
           "", "", "AMC", 47, 5);
  putsLine(cache, sizeof cache, "tt9999991", "Uma Série Cancelada",
           "deploy/app/art/06.jpg", AG_CANCELLED, 0, 0, "", "", "2023-05-26",
           "", "", "", 0, 1);
  data_write("agenda-p1.txt", cache);
  // Two reminders on, one of them EXPIRED (premieres today) — it is what the opening
  // card will show.
  data_write("lembretes-p1.txt",
               "tt10255564\t2026-09-16\t0\n"
               "tt2661044\t2026-09-19\t0\n");
  // RE-READ THE DISK. schedule_start() only reloads when the PROFILE changes — it is what
  // avoids a file read per frame on the device. Here the files
  // were born after the first read, so the round trip to profile 2 is the
  // public path to force the re-read. The first version of this capture
  // came out with the card closed precisely because of this.
  profiles_set_active(2); schedule_start();
  profiles_set_active(1); schedule_start();

  // The catalog goes in too: the "series I follow" list comes from
  // CatItem.inList, and without it only the two with reminders would appear.
  { CatItem ci[7];
    static const char *ID[7] = { "tt10255564", "tt1520211", "tt2661044",
                                 "tt7366338", "tt0944947", "tt0903747",
                                 "tt9999991" };
    static const char *TITLE[7] = { "Foundation", "The Last of Us", "Severance",
                                  "Andor", "Succession", "Breaking Bad",
                                  "Uma Série Cancelada" };
    static const char *GEN[7] = {
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Ficcao cientifica",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Aventura",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Misterio",
      "Programa de TV \xc2\xb7 Drama \xc2\xb7 Ficcao cientifica",
      "Programa de TV \xc2\xb7 Drama",
      "Programa de TV \xc2\xb7 Crime \xc2\xb7 Drama",
      "Programa de TV \xc2\xb7 Drama" };
    static const int RATING[7] = { 84, 81, 0, 79, 0, 96, 0 };
    int i;
    memset(ci, 0, sizeof ci);
    for (i = 0; i < 7; i++) {
      snprintf(ci[i].imdb, sizeof ci[i].imdb, "%s", ID[i]);
      snprintf(ci[i].kind, sizeof ci[i].kind, "%s", "series");
      snprintf(ci[i].title_text, sizeof ci[i].title_text, "%s", TITLE[i]);
      snprintf(ci[i].poster, sizeof ci[i].poster, "deploy/app/art/0%d.jpg", i);
      snprintf(ci[i].genre_name, sizeof ci[i].genre_name, "%s", GEN[i]);
      snprintf(ci[i].meta, sizeof ci[i].meta, "%s", "2026 · 3 temporadas");
      ci[i].rating = RATING[i];
      ci[i].inList = 1;
      ci[i].nSeasons = 3;
    }
    cat_set_all(ci, 7, NULL, 0); }

  // --- 2. THE TOP OF THE AXIS: the "HOJE" origin and today's premiere in focus -
  schedule_ui_start();
  snprintf(name_str, sizeof name_str, "%s-hoje.bmp", out2);
  capture(name_str, w);

  // --- 2b. THE LATEST NEWS as a quote, the context menu and the panel --------
  // Real network (Google News): waits up to 8 s for the first row's
  // response. Without network the photo comes out with the synopsis, which is the right behavior.
  { int i; for (i = 0; i < 80 && !news_answered("tt10255564"); i++) SDL_Delay(100); }
  printf("noticias Foundation: %d manchete(s)\n", news_n("tt10255564"));
  snprintf(name_str, sizeof name_str, "%s-noticia.bmp", out2);
  capture(name_str, w);
  holdOk();
  snprintf(name_str, sizeof name_str, "%s-ctx.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_DOWN); keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-ctx-noticias.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_ESCAPE); keycode(SDLK_ESCAPE);

  // --- 3. A ONE-LINE SYNOPSIS: The Last of Us --------------------------------
  // The case the owner's request names. With the synopsis below, a short phrase
  // opened the same 86px and left a third of the slab blank; in the right
  // column it simply takes fewer lines and the height does not change.
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-curta.bmp", out2);
  capture(name_str, w);

  // --- 4. THE MONTH ROLLOVER: Andor premieres in November ------------------
  { int i; for (i = 0; i < 2; i++) keycode(SDLK_DOWN); }
  snprintf(name_str, sizeof name_str, "%s-mes.bmp", out2);
  capture(name_str, w);

  // --- 5. THE END OF THE LIST: the separator, the dashed axis and the undated -
  { int i; for (i = 0; i < 3; i++) keycode(SDLK_DOWN); }
  snprintf(name_str, sizeof name_str, "%s-semdata.bmp", out2);
  capture(name_str, w);

  // --- 6. THE MONTH HEADER WITH NO ROWS BENEATH IT --------------------------
  //
  // With "today" on August 30 and the first premiere on September 16, the origin
  // strip wrote AGOSTO 2026 and the rollover header wrote SETEMBRO
  // 2026 right below, with nothing between the two. It was what was in the
  // owner's capture (empty SETEMBRO, OUTUBRO with the first series). The photo must show
  // ONE header, that of the month that really begins there.
  schedule_set_today("2026-08-30");
  schedule_build();
  schedule_ui_start();
  snprintf(name_str, sizeof name_str, "%s-mesvazio.bmp", out2);
  capture(name_str, w);
  schedule_set_today("2026-09-16");
  schedule_build();

  // --- 7. REDUCE ANIMATIONS -------------------------------------------------
  // The alarm clock does not shake and the waves stay STILL and opaque. The photo exists
  // because the on state must not depend on motion: whoever turns this
  // setting on still needs to know which rows are marked.
  settingsOfTest(0, 1);
  schedule_ui_start();
  snprintf(name_str, sizeof name_str, "%s-reduzido.bmp", out2);
  capture(name_str, w);
  settingsOfTest(0, 0);

  // --- 8. THE EXPIRED REMINDER CARD ----------------------------------------
  oThat = DES_NOTICE;
  schedule_notice_show_if_any();
  printf("cartao de lembrete aberto: %d\n", schedule_notice_is_open());
  snprintf(name_str, sizeof name_str, "%s-aviso.bmp", out2);
  capture(name_str, w);

  // --- 9. THE TOP BAR with the Agenda item in focus ------------------------
  oThat = DES_MENU;
  menu_start();
  menu_open();
  keycode(SDLK_RIGHT); keycode(SDLK_RIGHT); keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-menu.bmp", out2);
  capture(name_str, w);

  // --- 10. THE FOUR STATES OF THE REMINDER BUTTON --------------------------
  //
  // The tt10255564 record in the cache gets a FUTURE date, which is the button's
  // condition: with today's date it would appear too, but the photo would be missing
  // the most common case ("em 3 dias").
  schedule_register("tt10255564", "Foundation", "", "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-19", "2026-09-12");
  oThat = DES_DETAIL;
  { HomeItem it;
    memset(&it, 0, sizeof it);
    it.idx_ = 0;
    it.rect = (GfxRect){ 760.0f, 340.0f, 248.0f, 372.0f };
    it.title_text = "Foundation";
    it.art_img = "deploy/app/art/00.jpg";
    detail_open(&it); }

  // ON at rest: the emerald circle. (tt10255564 already has a reminder in the
  // reminders file written above.)
  printf("lembrete de tt10255564: %d\n", schedule_reminder("tt10255564"));
  snprintf(name_str, sizeof name_str, "%s-lembrete-ligado.bmp", out2);
  capture(name_str, w);

  // ON in focus: light surface, dark-emerald clock, and the line above
  // becomes the button's caption.
  keyDet(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-lembrete-ligado-foco.bmp", out2);
  capture(name_str, w);

  // OFF in focus: OK on the focused button toggles and saves.
  keyDet(SDLK_RETURN);
  printf("reminder after the OK: %d\n", schedule_reminder("tt10255564"));
  snprintf(name_str, sizeof name_str, "%s-lembrete-desligado-foco.bmp", out2);
  capture(name_str, w);

  // OFF at rest: focus goes back to the primary button.
  keyDet(SDLK_LEFT);
  snprintf(name_str, sizeof name_str, "%s-lembrete-desligado.bmp", out2);
  capture(name_str, w);

  // --- 11. NO TMDB KEY --------------------------------------------------------
  //
  // Profile 3, EMPTY cache, catalog with no series on the list: the five rows
  // come only from the reminders (the third schedule_build source), which is the case of
  // series the owner follows and the TV's catalog did not publish. The thread runs
  // for real — only the GET is fake.
  schedule_net_test(cinemetaFake);
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0000001");
    snprintf(ci.kind, sizeof ci.kind, "%s", "movie");
    snprintf(ci.title_text, sizeof ci.title_text, "%s", "Fora da lista");
    cat_set_all(&ci, 1, NULL, 0); }
  profiles_set_active(3);
  data_write("lembretes-p3.txt",
               "tt5550001\t\t0\n" "tt5550002\t\t0\n" "tt5550003\t\t0\n"
               "tt5550004\t\t0\n" "tt5550005\t\t0\n");
  schedule_start();
  oThat = DES_SCHEDULE;
  schedule_ui_start();
  waitThread();
  snprintf(name_str, sizeof name_str, "%s-semchave.bmp", out2);
  capture(name_str, w);
  // The end of the list: the series no source knows and the undated one.
  { int i; for (i = 0; i < 4; i++) keycode(SDLK_DOWN); }
  snprintf(name_str, sizeof name_str, "%s-semchave-fim.bmp", out2);
  capture(name_str, w);

  // --- 12. KEY IN THE PACKAGE, TMDB SETTING OFF ----------------------------
  // tmdb_enabled 1 = "Desligado" (V_ON). The key is fake and never used:
  // with the setting off desc_key_tmdb() returns "".
  desc_tmdb_set("0123456789abcdef0123456789abcdef");
  { char path_str[600];
    FILE *f;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    f = fopen(path_str, "w");
    if (f) { fprintf(f, "idioma %d\nanimacoes 0\ntmdb_enabled 1\n",
                     getenv("NUVIO_SHOT_EN") && *getenv("NUVIO_SHOT_EN") != '0');
             fclose(f); settings_dir(data_dir()); } }
  printf("TMDB key for the thread: [%s]\n", desc_key_tmdb()[0] ? "yes" : "no");
  schedule_ui_start();
  snprintf(name_str, sizeof name_str, "%s-tmdbdesligado.bmp", out2);
  capture(name_str, w);
  schedule_net_test(NULL);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: Schedule captures written.");
  return 0;
}
