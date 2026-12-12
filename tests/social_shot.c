// CAPTURE OF THE BLUE KEY PANEL with the SOCIAL tab, without interaction and
// without network.
//
// It exists for the reason tests/settings_shot.c already records: a TV interface
// judged only by code comes out unreadable at 3 m. Here both tabs are drawn
// with fake data and saved as BMP, to be LOOKED AT.
//
// THE DATA GOES IN THROUGH THE DISK, and not through a test port: the test
// writes `recomendacoes.txt` and `salvos.txt` inside NUVIO_DADOS and lets the
// modules read them as they would at startup. This way the capture also proves
// the file FORMAT — if it changes and the reading does not follow, the tab
// comes out empty in the photo.
//
// THE ART IS LOCAL (deploy/app/art/*.jpg): tex_get loads a local path without
// network, and a capture that depends on metahub fails at the first offline
// test. The compiled URL is what turns the tab on: without it recommend_active()
// is 0 and the panel draws the usual — which is the right behavior of the
// package without a service and not what this photo wants to prove.
#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recommend.c"
#include "saved_panel.h"
#include "saved.h"
#include "ctxmenu.h"
#include "rec_send.h"
#include "keyboard.h"
#include "detail.h"
#include "home.h"
#include "catalog.h"
#include "data.h"
#include "settings.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void keycode(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  spanel_event(&e);
}

static void keyCtx(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  ctx_event(&e);
}

// The shared send/friends modal (rec_send.c). The context menu opens it and
// gets out of the way, so from here on the keys go to it.
static void keyEnv(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  rec_send_event(&e);
}

// Runs `quadros` frames of texture pumping only. tex_pump is what makes the
// decode queue MOVE: without it no texture leaves PENDENTE, all art stays gray
// and a set of blank-art captures passes as approved.
static void pump(int frames) {
  int i;
  for (i = 0; i < frames; i++) {
    SDL_PumpEvents();
    tex_new_frame();
    tex_pump(6);
    SDL_Delay(4);
  }
}

// HOW MUCH THE MODAL'S POSTER COSTS, MEASURED. The hypothesis to test is that
// it is free because the art is already decoded — the person just came from the
// row where that same poster was drawn. The cache is indexed by PATH and only
// re-decodes with a LARGER ceiling (PROMOCAO note in tex_cache.c), so asking for
// the same file with a smaller ceiling should not create an item nor spend a
// byte.
//
// The second pair measures the COLD case: a poster nobody asked for before,
// requested directly at 102px. That is the real price when the modal opens over
// a work whose art left the cache.
static void measurePoster(void) {
  int it0, pd0, qt0, it1, pd1, qt1;
  long by0, bq0, by1, bq1;

  // As the HOME ROW asks: card width, high ceiling.
  tex_get_larg("deploy/app/art/poster/00.jpg", 248.0f);
  pump(90);
  tex_stats(&it0, &pd0, &by0, &qt0, &bq0);
  // As THIS MODAL asks: 102px, the largest value that still falls under the 128
// ceiling.
  tex_get_larg("deploy/app/art/poster/00.jpg", 102.0f);
  pump(90);
  tex_stats(&it1, &pd1, &by1, &qt1, &bq1);
  printf("cartaz QUENTE: %d -> %d itens, %ld -> %ld bytes (delta %d itens, "
         "%ld bytes)\n", it0, it1, by0, by1, it1 - it0, by1 - by0);

  // COLD: file never requested, straight to 102.
  tex_stats(&it0, &pd0, &by0, &qt0, &bq0);
  tex_get_larg("deploy/app/art/poster/07.jpg", 102.0f);
  pump(90);
  tex_stats(&it1, &pd1, &by1, &qt1, &bq1);
  printf("cartaz FRIO:   %d -> %d itens, %ld -> %ld bytes (delta %d itens, "
         "%ld bytes = %.0f KB)\n", it0, it1, by0, by1, it1 - it0, by1 - by0,
         (double)(by1 - by0) / 1024.0);
}

// Opens the direct-send modal, with the work the capture wants to photograph. It
// is the SAME door that detail.c uses (rec_send_open), so it is not a test
// shortcut: it is the second of the two real paths.
static void openSend(const char *title_text, const char *logo, const char *meta) {
  CatItem ci;
  memset(&ci, 0, sizeof ci);
  snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0111161");
  snprintf(ci.kind, sizeof ci.kind, "%s", "movie");
  snprintf(ci.title_text, sizeof ci.title_text, "%s", title_text);
  snprintf(ci.logo, sizeof ci.logo, "%s", logo);
  snprintf(ci.meta, sizeof ci.meta, "%s", meta);
  assert(rec_send_open(&ci));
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

// `cartao` = 1 draws the opening notice instead of the panel. The two screens
// share the loop because the capture is the same; what changes is who draws.
enum { DES_PANEL = 0, DES_CARD, DES_CTX, DES_DETAIL };
static int drawCard;

// Hidden window and drawing into an FBO (detail_eps_shot pattern): nothing
// shows up on the screen of whoever runs it.
static GLuint fbo, fboTex;

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  for (i = 0; i < 150; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    spanel_update(1.0f / 60.0f, SDL_GetTicks());
    recommend_update(1.0f / 60.0f, SDL_GetTicks());
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, 1920, 1080);
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ctx_update(1.0f / 60.0f, SDL_GetTicks());
    rec_send_update(1.0f / 60.0f, SDL_GetTicks());
    if (drawCard == DES_DETAIL) {
      detail_update(1.0f / 60.0f, SDL_GetTicks());
      detail_draw(SDL_GetTicks());
    }
    else if (drawCard == DES_CARD) recommend_draw(SDL_GetTicks());
    else if (drawCard == DES_CTX)    ctx_draw(SDL_GetTicks());
    else                                   spanel_draw(SDL_GetTicks());
    // The shared modal stays ON TOP of all of them, as in app.c.
    rec_send_draw(SDL_GetTicks());
    if (i == 149) {
      unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glFinish();
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
               1920 * 4);
      assert(SDL_SaveBMP(s, name_str) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", name_str);
}

// Writes the cache as the app would write it. The fields, in order:
//   v2: id criado visto modelo tipo ano de ofName imdb poster texto
//       nota ofAvatar titulo
//   v1: the same, WITHOUT nota and WITHOUT ofAvatar.
//
// THE FOUR LINES COVER THE FOUR STATES the photo needs to prove, and not four
// pretty titles:
//   7 — unread, WITH photo, movie, rating 9.3
//   6 — unread, WITHOUT photo (Nuvio account), series, rating 9.5, free text
//   5 — already read, with photo, movie, rating 8.5
//   4 — already read, in v1 format: the cache that the version installed on the
//       owner's TV wrote. It must show up whole, without rating and without
//       photo, and neither vanish nor come out with the title in place of the
//       rating.
// CATALOG TITLE IN THE CAPTURE'S LANGUAGE. It is not a detail: the post's album
// is in English, and a card saying "Um Sonho de Liberdade" in the middle of it
// gives away that the photo came from a Portuguese test. The title is CONTENT
// (it comes from the catalog, not from the translation table), so switching the
// interface language does not reach it — it has to be the seed.
static int shotEnglish(void) {
  const char *en = getenv("NUVIO_SHOT_EN");
  return (en && *en && *en != '0');
}
static const char *titleFixed(const char *pt, const char *en) {
  return shotEnglish() ? en : pt;
}

static void seed(const char *dir) {
  char path_str[700];
  long long now = (long long)time(NULL);
  FILE *f;
  snprintf(path_str, sizeof path_str, "%s/recomendacoes.txt", dir);
  f = fopen(path_str, "wb");
  assert(f);
  fprintf(f, "# nuvio recomendacoes v2\n");
  fprintf(f, "7\t%lld\t0\t2\tmovie\t1994\ttrakt:gustavo\tGustavo\ttt0111161\t"
             "deploy/app/art/00.jpg\t\t93\tdeploy/app/art/elenco/00_0.jpg\t"
             "%s\n", now - 900, titleFixed("Um Sonho de Liberdade",
                                                "The Shawshank Redemption"));
  fprintf(f, "6\t%lld\t0\t-1\tseries\t2008\tnuvio:9a1c\tMarina\ttt0903747\t"
             "deploy/app/art/01.jpg\t%s\t95\t\t"
             "Breaking Bad\n", now - 9000,
          titleFixed("isso e melhor que tudo", "this beats everything"));
  fprintf(f, "5\t%lld\t1\t4\tmovie\t2014\ttrakt:gustavo\tGustavo\ttt2582802\t"
             "deploy/app/art/02.jpg\t\t85\tdeploy/app/art/elenco/00_0.jpg\t"
             "%s\n", now - 200000,
          titleFixed("Whiplash: Em Busca da Perfeição", "Whiplash"));
  fprintf(f, "4\t%lld\t1\t0\tseries\t2016\tnuvio:3b2d\tCarolina Menezes\t"
             "tt4574334\tdeploy/app/art/03.jpg\t\tStranger Things\n",
          now - 400000);
  fclose(f);

  snprintf(path_str, sizeof path_str, "%s/salvos.txt", dir);
  f = fopen(path_str, "wb");
  assert(f);
  fprintf(f, "# nuvio salvos v1\n");
  fprintf(f, "tt0110912\tmovie\t%lld\t89\t1994\tdeploy/app/art/04.jpg\t"
             "Pulp Fiction: Tempo de Violência\n", now - 3600);
  fprintf(f, "tt0068646\tmovie\t%lld\t92\t1972\tdeploy/app/art/05.jpg\t"
             "O Poderoso Chefão\n", now - 90000);
  fprintf(f, "tt0944947\tseries\t%lld\t92\t2011 · 8 temporadas\t"
             "deploy/app/art/06.jpg\tGame of Thrones\n", now - 500000);
  fclose(f);
}

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-social";
  const char *dir = getenv("NUVIO_DADOS");
  char name_str[700];
  SDL_Window *w;
  SDL_GLContext gl;

  // THE SAME LOCK as tests/recommend.sh, and for the same reason: this capture
  // WRITES recomendacoes.txt and salvos.txt. Without the check it would write
  // over the real list of whoever runs it.
  if (!dir || !dir[0]) {
    printf("social_shot: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("social_shot: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           data_dir(), dir);
    return 2;
  }
  seed(dir);

  // LANGUAGE AND ACCENT FROM DISK, through the real path. The factory default is
  // ENGLISH (settings.c:620) and whoever reviews these captures reads Portuguese
  // — without this the tab comes out "SAVED" and the model's phrase comes out
  // "Trust me". The default accent is OCEANO; NUVIO_SHOT_THEME allows repeating
  // the same fixture in AMBAR, BRANCO or another theme to check contrast without
  // editing the test. NUVIO_SHOT_EN=1 SWITCHES TO ENGLISH, as in agenda_shot:
  // these captures serve two audiences — the work's review, done in Portuguese,
  // and the post's album, which is in English. Recompiling to switch the
  // language is the friction that gets the capture published in the wrong
  // language.
  { char path_str[700]; FILE *f;
    const char *en = getenv("NUVIO_SHOT_EN");
    const char *themeEnv = getenv("NUVIO_SHOT_THEME");
    int english = (en && *en && *en != '0');
    int theme = themeEnv && *themeEnv ? atoi(themeEnv) : 2;
    if (theme < 0 || theme >= 12) theme = 2;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    f = fopen(path_str, "w");
    assert(f);
    fprintf(f, "idioma %d\nselected_theme %d\n", english, theme);
    fclose(f);
    settings_dir(data_dir());
    printf("idioma: %s, acento: %d\n", settings_lang_english() ? "en" : "pt", theme); }

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  w = SDL_CreateWindow("Nuvio: aba Social", 0, 0, 64, 64,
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
  tex_start(64);
  // Without this gfx_icon finds nothing and the circular ones come out EMPTY — the
  // new button would come out in the photo as a plain disc and look right.
  gfx_icons_dir("deploy/app/art");

  saved_start();
  recommend_start();
  printf("semeado: %d salvos, %d recomendacoes (%d novas)\n",
         saved_n(), recommend_n(), recommend_n_new());

  // RESUME FIXTURE FOR THE BAR: the saved list has a realistic progress entry
  // in the catalog, with 35% and 65 minutes remaining. The panel must derive
  // "≈35 min assistidos" and keep the remainder on the next line; the separate
  // capture makes this visual contract reviewable without confusing it with the
  // other social screens.
  { CatItem c;
    memset(&c, 0, sizeof c);
    snprintf(c.imdb, sizeof c.imdb, "%s", "tt0110912");
    snprintf(c.kind, sizeof c.kind, "%s", "movie");
    snprintf(c.title_text, sizeof c.title_text, "%s", "Pulp Fiction: Tempo de Violência");
    snprintf(c.poster, sizeof c.poster, "%s", "deploy/app/art/poster/00.jpg");
    snprintf(c.meta, sizeof c.meta, "%s", "1994");
    c.progress = 35;
    c.remainingMin = 65;
    cat_set_all(&c, 1, NULL, 0);
  }

  // THE OPENING CARD FIRST: it only appears with an UNSEEN recommendation, and
  // opening the Social tab marks all as seen. In the opposite order the capture
  // would come out blank and there would be no way to tell that from a defect.
  recommend_show_if_any();
  printf("cartao aberto: %d\n", recommend_is_open());
  drawCard = DES_CARD;
  snprintf(name_str, sizeof name_str, "%s-cartao.bmp", out2);
  capture(name_str, w);

  // THE SAME CARD WITH A FRIEND WITHOUT A PHOTO. `cardItem` is swapped from the
  // inside (this test includes recommend.c whole) because mostrar_se_houver
  // always picks the NEWEST unread, and the newest is precisely the one that has
  // a photo — the initial-on-a-colored-disc path would never show up in any
  // capture.
  cardItem = items[1];
  cardIsOpen = 1;
  snprintf(name_str, sizeof name_str, "%s-cartao-sem-foto.bmp", out2);
  capture(name_str, w);
  cardIsOpen = 0;
  drawCard = DES_PANEL;

  spanel_open();
  snprintf(name_str, sizeof name_str, "%s-salvos-progresso.bmp", out2);
  capture(name_str, w);
  snprintf(name_str, sizeof name_str, "%s-salvos.bmp", out2);
  capture(name_str, w);

  // UP takes the focus to the tab row; RIGHT switches to SOCIAL. It is exactly
  // the path the TV's D-pad takes.
  //
  // ON FIRST ENTRY THE TAB IS THE QUESTION, and not the list: `aparecer` is born
  // as REC_APPEAR_NOT_ASKED because there is no `recomendacoes-aparecer.txt`
  // in NUVIO_DADOS. This capture is the proof that the question arrives before
  // anything else — even before the four recommendations already seeded.
  keycode(SDLK_UP);
  keycode(SDLK_RIGHT);
  printf("consent on screen: %d (appear=%d)\n",
         recommend_appear() == REC_APPEAR_NOT_ASKED, appear);
  snprintf(name_str, sizeof name_str, "%s-social-consentimento.bmp", out2);
  capture(name_str, w);

  // WITH THE FOCUS ON THE FIRST ANSWER, which is "NO". Going down once lands on
  // it: an OK given without reading refuses, and refusing is the side where
  // being wrong costs nothing.
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-social-consentimento-foco.bmp", out2);
  capture(name_str, w);

  // THE ANSWER IS GIVEN FROM INSIDE, and not with an OK: recommend_answer_appear
  // enqueues a POST and wakes the network thread, and a capture cannot depend on
  // a server being up (the same reason as the contacts and the code seeded
  // further below). What the photo has to prove is the drawing of the list AFTER
  // the yes.
  appear = REC_APPEAR_YES;

  // THE SUGGESTIONS, seeded inside the module. The three cover the three states
  // the row needs to know how to draw:
  //   0 — followed on Trakt, WITH photo
  //   1 — friend of a contact, WITHOUT photo (Nuvio account falls back to the initial)
  //   2 — friend of a contact whose name the server does not have: the origin phrase
  //       must become "Amigo de um contato seu" and not "Amigo de "
  nSuggestions = 3;
  memset(suggestions, 0, sizeof suggestions);
  snprintf(suggestions[0].name_str,   sizeof suggestions[0].name_str,   "%s", "Rafael Pires");
  snprintf(suggestions[0].id,     sizeof suggestions[0].id,     "%s", "trakt:rafael-pires");
  snprintf(suggestions[0].avatar, sizeof suggestions[0].avatar, "%s",
           "deploy/app/art/elenco/00_0.jpg");
  snprintf(suggestions[0].origin, sizeof suggestions[0].origin, "%s", "trakt");
  snprintf(suggestions[1].name_str,    sizeof suggestions[1].name_str,    "%s", "Marina Duarte");
  snprintf(suggestions[1].id,      sizeof suggestions[1].id,      "%s", "nuvio:9a1c");
  snprintf(suggestions[1].origin,  sizeof suggestions[1].origin,  "%s", "amigo");
  snprintf(suggestions[1].viaName, sizeof suggestions[1].viaName, "%s", "Gustavo");
  snprintf(suggestions[2].name_str,   sizeof suggestions[2].name_str,   "%s", "pedrinho_23");
  snprintf(suggestions[2].id,     sizeof suggestions[2].id,     "%s", "trakt:pedrinho-23");
  snprintf(suggestions[2].origin, sizeof suggestions[2].origin, "%s", "amigo");

  spanel_close();
  spanel_open();
  keycode(SDLK_UP);
  keycode(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-social.bmp", out2);
  capture(name_str, w);

  // And with the focus ALREADY in the list, which is the state where the person
  // spends the most time.
  keycode(SDLK_DOWN);
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-social-foco.bmp", out2);
  capture(name_str, w);

  // THE SUGGESTIONS, with the focus on the first of them. Four recommendations
  // in front, so the fifth step down lands on the first suggestion.
  keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-social-sugestoes.bmp", out2);
  capture(name_str, w);

  // THE END OF THE LIST, where "Adicionar um amigo" and the appear switch live.
  // The first exists ALSO with the list full: without it, the only door to the
  // friends screen would be a poster's menu, that is, choosing a movie in order
  // to add someone. The second is the only place where the consent answer can
  // be changed afterwards.
  // Three steps down from the first suggestion: the other two suggestions and
  // then "Adicionar um amigo". The fourth would land straight on the switch, and
  // the two captures would come out the same — which is what the first round
  // showed.
  keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-social-adicionar.bmp", out2);
  capture(name_str, w);

  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-social-aparecer.bmp", out2);
  capture(name_str, w);

  // --- THE SWITCH IN THE FOUR STATES ----------------------------------------
  //
  // THE LIST SHRINKS TO THREE RECOMMENDATIONS AND ZERO SUGGESTIONS, and not for
  // convenience: with the full list the scroll ONLY shows the switch when it is
  // in focus, because the scroll target is the focused row. Measured with the
  // full list — switch top at 1214 px of list, bottom at 1318, window of 832:
  // with the focus on "Adicionar um amigo" the scroll stops at 340 and the
  // switch is born at 1074, outside the window. The two captures WITHOUT FOCUS
  // would come out empty, and an empty capture looks like a defect.
  //
  // With three recommendations: switch at 598..702 and "Adicionar" at 480..556,
  // both inside the 832 — zero scroll, focus anywhere.
  nSuggestions = 0;
  nItems = 3;
  { int is_on;
    for (is_on = 1; is_on >= 0; is_on--) {
      appear = is_on ? REC_APPEAR_YES : REC_APPEAR_NOT;
      spanel_close();
      spanel_open();
      keycode(SDLK_UP); keycode(SDLK_RIGHT);
      // Five steps down: three recommendations, "Adicionar um amigo" and the
      // switch. The first takes the focus from the tab row to row 0.
      keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
      keycode(SDLK_DOWN); keycode(SDLK_DOWN);
      snprintf(name_str, sizeof name_str, "%s-sw-%s-foco.bmp", out2,
               is_on ? "on" : "off");
      capture(name_str, w);
      // Goes up to "Adicionar um amigo": the switch stays AT REST and the action
      // row just above it gets the focus. It is the capture that proves the two
      // no longer have the same silhouette.
      keycode(SDLK_UP);
      snprintf(name_str, sizeof name_str, "%s-sw-%s-repouso.bmp", out2,
               is_on ? "on" : "off");
      capture(name_str, w);
    } }

  // --- THE SAME SWITCH WITH REDUCED ANIMATIONS ------------------------------
  //
  // The state must stay readable with no motion at all: with "animacoes 1" the
  // focus and the knob JUMP to the final value instead of settling on the
  // spring. If the reading depended on the slide, this capture would come out
  // different from the ones above — and that is exactly why it exists.
  { char path_str[700]; FILE *fa;
    const char *en = getenv("NUVIO_SHOT_EN");
    int english = (en && *en && *en != '0');
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    fa = fopen(path_str, "w");
    assert(fa);
    fprintf(fa, "idioma %d\nselected_theme 2\nanimacoes 1\n", english);
    fclose(fa);
    settings_dir(data_dir()); }
  printf("animacoes reduzidas: %d\n", settings_animations_reduced());
  appear = REC_APPEAR_YES;
  spanel_close();
  spanel_open();
  keycode(SDLK_UP); keycode(SDLK_RIGHT);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-sw-reduzida.bmp", out2);
  capture(name_str, w);
  // BACK TO THE CAPTURE'S LANGUAGE AND THEME, and not to hard-coded Portuguese:
  // with "idioma 0" here, NUVIO_SHOT_EN=1 only held up to this point and the
  // poster's menu and the send modal came out in Portuguese in the English run.
  { char path_str[700]; FILE *fa;
    const char *en = getenv("NUVIO_SHOT_EN");
    const char *themeEnv = getenv("NUVIO_SHOT_THEME");
    int english = (en && *en && *en != '0');
    int theme = themeEnv && *themeEnv ? atoi(themeEnv) : 2;
    if (theme < 0 || theme >= 12) theme = 2;
    snprintf(path_str, sizeof path_str, "%s/ajustes.txt", data_dir());
    fa = fopen(path_str, "w");
    assert(fa);
    fprintf(fa, "idioma %d\nselected_theme %d\n", english, theme);
    fclose(fa);
    settings_dir(data_dir()); }

  // The list goes back to what it was for the following captures.
  nItems = 4;
  nSuggestions = 3;
  spanel_close();

  // --- THE TWO SEND SCREENS, in the poster's context menu ------------------
  //
  // The contacts are seeded INSIDE the module: the list only exists after a
  // network cycle, and a capture must not depend on a server being up.
  { CatItem ci;
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", "tt0111161");
    snprintf(ci.kind, sizeof ci.kind, "%s", "movie");
    snprintf(ci.title_text, sizeof ci.title_text, "%s", "Um Sonho de Liberdade");
    // A REAL POSTER, and not deploy/app/art/00.jpg. That file is a 1600x900
    // BACKDROP: the `poster` field of CatItem is always a 2:3 TMDB poster (the
    // art/poster/*.jpg here are 288x432), and seeding 16:9 there made this
    // capture validate with total confidence a shape the TV never draws. The
    // 16:9 case is still photographed, but as the ABNORMAL CASE it is — see the
    // "arte-deitada" capture further below.
    snprintf(ci.poster, sizeof ci.poster, "%s", "deploy/app/art/poster/00.jpg");
    snprintf(ci.meta, sizeof ci.meta, "%s", "1994 · 2h22");
    cat_set_all(&ci, 1, NULL, 0); }
  nContacts = 4;
  snprintf(contacts[0].name_str, sizeof contacts[0].name_str, "%s", "Gustavo");
  snprintf(contacts[0].id,   sizeof contacts[0].id,   "%s", "trakt:gustavo");
  snprintf(contacts[0].avatar, sizeof contacts[0].avatar, "%s",
           "deploy/app/art/elenco/00_0.jpg");
  snprintf(contacts[1].name_str, sizeof contacts[1].name_str, "%s", "Marina Duarte");
  snprintf(contacts[1].id,   sizeof contacts[1].id,   "%s", "nuvio:9a1c");
  snprintf(contacts[2].name_str, sizeof contacts[2].name_str, "%s", "Carolina Menezes");
  snprintf(contacts[2].id,   sizeof contacts[2].id,   "%s", "nuvio:3b2d");
  snprintf(contacts[3].name_str, sizeof contacts[3].name_str, "%s", "pedrinho_23");
  snprintf(contacts[3].id,   sizeof contacts[3].id,   "%s", "trakt:pedrinho-23");

  drawCard = DES_CTX;
  ctx_open(0);
  // The OK that opened the menu is still "sunk"; a KEYUP releases it, as on the TV.
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYUP;
    e.key.keysym.sym = SDLK_RETURN;
    ctx_event(&e); }
  // Goes down to "Recomendar a um amigo". There are FOUR options on this item
  // (details, save, watched, recommend) — the title has no progress, so "Tirar
  // de Continuar assistindo" does not appear.
  keyCtx(SDLK_DOWN); keyCtx(SDLK_DOWN); keyCtx(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-ctx-opcoes.bmp", out2);
  capture(name_str, w);

  // OK on "Recomendar a um amigo" CLOSES the menu and opens the shared modal
  // (rec_send.c). From here down the keys go to it — and this is exactly the
  // path that the detail screen's circular button also takes.
  keyCtx(SDLK_RETURN);
  printf("menu do cartaz aberto: %d; modal de envio aberta: %d\n",
         ctx_is_open(), rec_send_is_open());
  keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-envio-contatos.bmp", out2);
  capture(name_str, w);

  keyEnv(SDLK_RETURN);
  keyEnv(SDLK_DOWN); keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-envio-modelos.bmp", out2);
  capture(name_str, w);

  // --- ADD A FRIEND ---------------------------------------------------------
  //
  // The code is seeded INSIDE the module, like the contacts: it only exists
  // after /v1/eu answers, and the capture cannot depend on a server being up. It
  // is the owner's real code, which is what he will check in the photo.
  snprintf(myCode, sizeof myCode, "%s", "uv8scv");
  keyEnv(SDLK_AC_BACK);                 // back from "O que dizer?"
  keyEnv(SDLK_DOWN); keyEnv(SDLK_DOWN);
  keyEnv(SDLK_DOWN); keyEnv(SDLK_DOWN);   // ate "Adicionar um amigo"
  keyEnv(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-envio-amigos.bmp", out2);
  capture(name_str, w);

  // The code keyboard, on top of the friends screen.
  keyEnv(SDLK_DOWN);                    // "Digitar o código de um amigo"
  keyEnv(SDLK_RETURN);
  printf("teclado aberto: %d\n", keyboard_is_open());
  keyEnv(SDLK_RETURN);                  // 'a'
  keyEnv(SDLK_RIGHT); keyEnv(SDLK_RIGHT); keyEnv(SDLK_RETURN);   // 'c'
  keyEnv(SDLK_DOWN); keyEnv(SDLK_RETURN);                          // 'i'
  snprintf(name_str, sizeof name_str, "%s-envio-teclado.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);                 // fecha o teclado

  // THE REMOVE CONFIRMATION, which is the second press on a contact.
  keyEnv(SDLK_DOWN); keyEnv(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-envio-remover.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);                 // gives up the removal
  keyEnv(SDLK_AC_BACK);                 // back to "Para quem?"

  // --- THE EMPTY STATE, which is the owner's REAL state today --------------
  //
  // 1 person registered and 0 contacts on the server: the list is empty because
  // it IS empty, and the screen must say why and what to do. Without this capture
  // the only proof of the feature's most important screen would be the code.
  nContacts = 0;
  snprintf(name_str, sizeof name_str, "%s-envio-vazio.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);
  printf("modal fechada: %d\n", !rec_send_is_open());

  // --- THE EMPTY SOCIAL TAB -------------------------------------------------
  //
  // Same reason: whoever opens the panel and received nothing must leave knowing
  // why, and with the code on the screen to dictate.
  drawCard = DES_PANEL;
  nItems = 0;                 // the local list goes away; the panel rebuilds by itself
  // AND THE SUGGESTIONS TOO. The real emptiness is "nothing received AND nobody to
  // suggest" — with three suggestions on the screen the photo would prove
  // something else, and the row the D-pad reaches with one step down would stop
  // being the one that matters.
  nSuggestions = 0;
  // CLOSE BEFORE OPENING: spanel_open exits early with the panel already open (it
  // has been up since the "salvos" capture), and without this the D-pad path
  // below starts from an inherited focus — the first version of this capture came
  // out with the "Adicionar um amigo" row WITHOUT focus because of that.
  spanel_close();
  spanel_open();
  keycode(SDLK_UP); keycode(SDLK_RIGHT);
  keycode(SDLK_DOWN);           // focus on the "Adicionar um amigo" row
  snprintf(name_str, sizeof name_str, "%s-social-vazio.bmp", out2);
  capture(name_str, w);
  spanel_close();

  // --- THE BUTTON ON THE DETAIL SCREEN --------------------------------------
  //
  // THE FIFTH CIRCULAR, focused. Four RIGHTs from the primary on a MOVIE with no
  // progress: play, save, watched, sources, recommend.
  { HomeItem it;
    memset(&it, 0, sizeof it);
    it.idx_ = 0;
    it.rect = (GfxRect){ 760.0f, 340.0f, 248.0f, 372.0f };
    it.title_text = "Um Sonho de Liberdade";
    it.art_img = "deploy/app/art/00.jpg";
    detail_open(&it); }
  drawCard = DES_DETAIL;
  // The second circular is Save. It shows the two states of the same button:
  // + before and check after the local mirror confirms inList.
  keyDet(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-detalhe-salvar.bmp", out2);
  capture(name_str, w);
  cat_set_in_list(0, 1);
  snprintf(name_str, sizeof name_str, "%s-detalhe-salvo-check.bmp", out2);
  capture(name_str, w);
  cat_set_in_list(0, 0);
  keyDet(SDLK_RIGHT); keyDet(SDLK_RIGHT);
  keyDet(SDLK_RIGHT); keyDet(SDLK_RIGHT);
  snprintf(name_str, sizeof name_str, "%s-detalhe-botao.bmp", out2);
  capture(name_str, w);

  // --- THE HEADER POSTER, ON THE REAL FLOOR ---------------------------------
  //
  // THE MODAL DOES NOT LIVE OVER BLACK. All the send captures above come out over
  // glClearColor (0.025) because the context menu had already closed when it
  // opened — and a 0.72 veil over near-black is still near-black. On the device it
  // opens over the HOME (rows of posters and hero) or over the DETAIL page, which
  // is a full-screen backdrop. From here down the detail stays drawn behind: it is
  // the LIGHTER of the two real floors, and it decides whether the card still
  // separates from the background and whether the poster still has a silhouette.
  nContacts = 4;   // was zeroed by the empty-state capture

  openSend("Fallout", "deploy/app/art/logo/00.png", "2024 · 56 min");
  keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-arte-real.bmp", out2);
  capture(name_str, w);

  // THE NEXT STEP OF THE SAME GESTURE. The title's art identifies the work next to
  // the friend's name without repeating the text; both captures prove the frame.
  keyEnv(SDLK_RETURN);
  keyEnv(SDLK_DOWN); keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-arte-modelos.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);
  keyEnv(SDLK_AC_BACK);

  // WITHOUT A LOGO, the work's name remains as the typographic fallback.
  openSend("Breaking Bad", "", "2008 · 5 temporadas");
  keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-arte-deitada.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);

  // WITHOUT A LOGO, do not reserve space nor replace the identification with a poster.
  openSend("Whiplash: Em Busca da Perfeição", "", "2014 · 1h47");
  keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-arte-ausente.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);

  // LONG TITLE without a logo: fallback still readable on two lines.
  openSend("O Senhor dos Anéis: A Sociedade do Anel", "", "2001 · 2h58");
  snprintf(name_str, sizeof name_str, "%s-titulo-longo.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);

  // WITHOUT A LOGO, the header goes back to using the title at full width.
  openSend("Stranger Things", "", "2016 · 4 temporadas");
  keyEnv(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-sem-poster.bmp", out2);
  capture(name_str, w);
  keyEnv(SDLK_AC_BACK);

  measurePoster();

  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
