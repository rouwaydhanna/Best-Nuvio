// SETTINGS SCREEN CAPTURE, with no interaction and no network.
//
// It exists for the reason tests/player_regression.c already records: a TV interface
// judged by code alone comes out unreadable at 3 m. Here the two screens that change in this
// work — Settings and Addons > Reorder Home — are drawn with fake data
// and saved as BMP, to be LOOKED AT.
//
// IT DOES NOT CALL data_start ON PURPOSE. Without it `data_dir()` is "", so
// rows.c neither reads nor writes any file: the list starts empty (the state
// of someone who never opened the app) and the capture does not touch the fileirasui.txt of whoever
// runs the test.
#include "settings.h"
#include "live_color.h"
#include "addons_ui.h"
#include "rail_shot.h"
#include "rows.h"
#include "cat_order.h"
#include "collections.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void keycode(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  settings_event(&e);
  // The script only photographs Settings: when it goes up beyond the first row,
  // the real app consumes the request and hands focus to the top menu.
  if (k == SDLK_UP) (void)settings_wants_quit();
}

static int captureAddons;
static void keyAddons(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  addons_ui_event(&e);
}

static void goTab(int idx_) {
  int i;
  if (!settings_focus_no_index()) keycode(SDLK_LEFT);
  // Categories are a column (1.6 layout): up to the first, down to the one asked.
  for (i = 0; i < 12; i++) keycode(SDLK_UP);
  for (i = 0; i < idx_; i++) keycode(SDLK_DOWN);
}

static void capture(const char *name_str, SDL_Window *win) {
  int i;
  static int modalCaptured;
  rail_shot_apply();
  for (i = 0; i < 60; i++) {
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    if (captureAddons) addons_ui_update(1.0f / 60.0f, SDL_GetTicks());
    else settings_update(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    int modal = captureAddons ? addons_ui_modal_is_open() : settings_modal_is_open();
    int blur = modal && gfx_snap_ok() && gfx_blur_available(2);
    if (!modal) modalCaptured = 0;
    if (!blur || !modalCaptured) {
      if (blur) {
        gfx_snap_begin();
        gfx_no_crop();
        glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      if (captureAddons) addons_ui_draw(SDL_GetTicks());
      else {
        settings_draw(SDL_GetTicks());
        rail_shot_draw(MENU_SETTINGS);
      }
      if (blur) {
        gfx_no_crop();
        gfx_snap_finish();
        gfx_blur_generate(2, gfx_snap_texture(), 0.0f);
        modalCaptured = 1;
      }
    }
    if (blur) {
      gfx_snap_draw();
      gfx_blur_draw(2, (GfxRect){0, 0, 1920, 1080}, 0.10f);
    }
    if (modal) {
      if (captureAddons) addons_ui_modal_draw(SDL_GetTicks());
      else settings_modal_draw(SDL_GetTicks());
    }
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

int main(int argc, char **argv) {
  const char *out2 = argc > 1 ? argv[1] : "/tmp/nuvio-ajustes";
  char name_str[600];
  SDL_Window *w;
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
  w = SDL_CreateWindow("Nuvio: revisao dos Ajustes", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_size_target(1920, 1080);
  assert(gfx_start());
  assert(gfx_snap_start(1920, 1080));
  assert(gfx_blur_start(480, 270));
  assert(txt_start("deploy/app", 1));
  tex_start(64);
  gfx_icons_dir("deploy/app/art");

  // FAKE ROWS covering the origins the sheet knows how to tell apart: the
  // addon catalog (with addon name and type), the collections group, and the
  // rows the app itself builds.
  row_register("continue_watching", "Continue Watching", "", "", 12);
  row_register("social_activity", "Among friends", "", "", 6);
  row_register("com.linvo.cinemeta_movie_top", "Popular", "Cinemeta", "movie", 40);
  row_register("xperience_series_foryou", "For You", "Xperience", "series", 24);
  row_register("collection_a24", "A24", "", "", 9);
  row_register("tmdb.addon_movie_trending", "Trending", "TMDB", "movie", 20);
  row_register("aiostreams_series_novos", "Séries novas", "AIOStreams", "series", 18);
  row_register("akashi_movie_anime", "Anime", "Akashi", "movie", 30);
  row_register("mdblist_movie_oscar", "Vencedores do Oscar", "MDBList", "movie", 15);
  row_register("sem.nome_movie_x", "", "", "", -1);
  // More catalogs than the limit (7): the ones over it stay IN THE QUEUE. And two
  // removed, so the "Fora da Home" tab has something to group by addon.
  row_register("xperience_movie_acao", "Action", "Xperience", "movie", 12);
  row_register("xperience_movie_terror", "Horror", "Xperience", "movie", 12);
  row_register("xperience_series_animes", "Animes", "Xperience", "series", 12);
  row_register("aiostreams_movie_top", "Top 100", "AIOStreams", "movie", 12);
  row_register("akashi_series_dorama", "Doramas", "Akashi", "series", 12);
  row_register("akashi_movie_bollywood", "Bollywood", "Akashi", "movie", 12);
  row_remove(7);   // Anime
  row_remove(9);   // sem nome
  row_remove(12);  // Animes

  settings_start();

  if (argc > 2 && !strcmp(argv[2], "--addons")) {
    // Hundreds of Xperience declarations, zero chosen rows, 14 groups
    // with 296 folders and one available catalog from FenixFlix.
    char json[80000] = "{\"collections\":[";
    for (i = 0; i < 700; i++) {
      char key2[96];
      snprintf(key2, sizeof key2, "xperience_movie_fake_%03d", i);
      row_register(key2, "Catálogo não escolhido", "Xperience", "movie", -1);
    }
    for (i = 0; i < 14; i++) {
      char span[600], key2[96], title_text[96];
      snprintf(span, sizeof span,
        "%s{\"id\":\"c%02d\",\"title\":\"Coleção %02d\",\"folders\":[",
        i ? "," : "", i, i);
      strncat(json, span, sizeof json - strlen(json) - 1);
      for (int p = 0; p < (i == 13 ? 23 : 21); p++) {
        snprintf(span, sizeof span,
          "%s{\"id\":\"f%02d_%02d\",\"title\":\"Pasta\",\"sources\":["
          "{\"provider\":\"addon\",\"addonId\":\"xperience\","
          "\"type\":\"movie\",\"catalogId\":\"fake_%03d\"}]}",
          p ? "," : "", i, p, i);
        strncat(json, span, sizeof json - strlen(json) - 1);
      }
      strncat(json, "]}", sizeof json - strlen(json) - 1);
      snprintf(key2, sizeof key2, "collection_c%02d", i);
      snprintf(title_text, sizeof title_text, "Coleção %02d", i);
      row_register(key2, title_text, "", "", 1);
    }
    row_register("fenixflix_movie_popular", "Populares (Fenix)",
                  "FenixFlix", "movie", -1);
    strncat(json, "]}", sizeof json - strlen(json) - 1);
    assert(col_set_json(json) == 296);
    assert(col_has_key_group("collection_c13"));
    assert(cat_order_read("[{\"settings_json\":{\"items\":[]}}]"));
    captureAddons = 1;
    addons_ui_open();
    snprintf(name_str, sizeof name_str, "%s-addons.bmp", out2);
    capture(name_str, w);
    keyAddons(SDLK_DOWN);
    snprintf(name_str, sizeof name_str, "%s-addons-foco.bmp", out2);
    capture(name_str, w);
    keyAddons(SDLK_RETURN);
    assert(addons_ui_reorder_total() >= 15);
    assert(addons_ui_reorder_contains("collection_c13"));
    assert(addons_ui_reorder_contains("fenixflix_movie_popular"));
    assert(!addons_ui_reorder_contains("xperience_movie_fake_000"));
    snprintf(name_str, sizeof name_str, "%s-reordenar.bmp", out2);
    capture(name_str, w);
    keyAddons(SDLK_DOWN);
    snprintf(name_str, sizeof name_str, "%s-reordenar-segundo.bmp", out2);
    capture(name_str, w);
    for (i = 0; i < addons_ui_reorder_total(); i++) keyAddons(SDLK_DOWN);
    snprintf(name_str, sizeof name_str, "%s-reordenar-fenix.bmp", out2);
    capture(name_str, w);
    tex_end(); txt_end(); gfx_end();
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(w); SDL_Quit();
    return 0;
  }

  // Short inspection of the new composition: horizontal tabs, visual theme
  // selector and cards for the other categories, without running the long script.
  if (argc > 2 && !strcmp(argv[2], "--quick")) {
    snprintf(name_str, sizeof name_str, "%s-conta.bmp", out2);
    capture(name_str, w);
    keycode(SDLK_DOWN);                          // Aparencia na coluna
    snprintf(name_str, sizeof name_str, "%s-aparencia-aba.bmp", out2);
    capture(name_str, w);
    keycode(SDLK_RIGHT);                         // seletor de cor
    snprintf(name_str, sizeof name_str, "%s-aparencia-cor.bmp", out2);
    capture(name_str, w);
    keycode(SDLK_LEFT);
    keycode(SDLK_DOWN);                          // Layout
    keycode(SDLK_RIGHT);
    snprintf(name_str, sizeof name_str, "%s-layout.bmp", out2);
    capture(name_str, w);
    tex_end(); txt_end(); gfx_end();
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(w); SDL_Quit();
    return 0;
  }

  // A three-item selector and a real switch, through the controller path.
  if (argc > 2 && !strcmp(argv[2], "--choices")) {
    keycode(SDLK_DOWN);                          // Aparencia
    keycode(SDLK_RIGHT);                         // cor (excecao: segue lateral)
    keycode(SDLK_DOWN);                          // Fonte do App
    keycode(SDLK_RETURN);
    assert(settings_modal_is_open());
    snprintf(name_str, sizeof name_str, "%s-escolha-fonte.bmp", out2);
    capture(name_str, w);
    keycode(SDLK_DOWN);
    keycode(SDLK_ESCAPE);                        // cancela sem mudar
    assert(!settings_modal_is_open() && settings_source_app() == 0);
    keycode(SDLK_RETURN);
    keycode(SDLK_DOWN);
    keycode(SDLK_RETURN);                        // escolhe DM Sans
    assert(!settings_modal_is_open() && settings_source_app() == 1);
    keycode(SDLK_UP);                            // cor mantem a galeria lateral
    keycode(SDLK_RETURN);
    assert(!settings_modal_is_open());
    keycode(SDLK_RIGHT);
    keycode(SDLK_RETURN);
    goTab(8);                                  // Sobre
    keycode(SDLK_DOWN);
    keycode(SDLK_DOWN); keycode(SDLK_DOWN); keycode(SDLK_DOWN);
    snprintf(name_str, sizeof name_str, "%s-interruptor.bmp", out2);
    capture(name_str, w);
    assert(!settings_send_auto());
    keycode(SDLK_RETURN);
    assert(settings_send_auto());
    snprintf(name_str, sizeof name_str, "%s-interruptor-ligado.bmp", out2);
    capture(name_str, w);
    tex_end(); txt_end(); gfx_end();
    SDL_GL_DeleteContext(gl); SDL_DestroyWindow(w); SDL_Quit();
    return 0;
  }

  // THE SCREEN OPENS WITH FOCUS ON THE CATEGORIES COLUMN, on the first (Account), and the
  // list shows what is in it.
  snprintf(name_str, sizeof name_str, "%s-lista.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_LEFT);                            // left edge stays on screen
  assert(!settings_wants_quit());
  keycode(SDLK_RETURN);                          // Conta > Trocar perfil
  keycode(SDLK_RETURN);
  assert(settings_asked_swap_profile());
  keycode(SDLK_LEFT);                            // volta ao indice

  // Every path from here on is the CONTROLLER's: arrows, OK and Back. The
  // categories are those of TELA[] in settings.c, in the web's order: 0 Account,
  // 1 Appearance, 2 Layout, 3 Content, 4 Integrations, 5 Playback, 6 Trakt and
  // Simkl, 7 Advanced, 8 About. Whoever changes the order there fixes the numbers here.
  goTab(2);                                    // Layout, ainda nas abas
  snprintf(name_str, sizeof name_str, "%s-indice.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_RETURN);                          // entra: foco no 1o grupo, fechado
  snprintf(name_str, sizeof name_str, "%s-secao.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_RETURN);                          // abre "Layout da Home"
  snprintf(name_str, sizeof name_str, "%s-grupo.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_DOWN);                            // Posteres horizontais: interruptor
  snprintf(name_str, sizeof name_str, "%s-interruptor.bmp", out2);
  capture(name_str, w);

  // Back closes the group and returns focus to the header. In the next group,
  // Home Content, are the other preferences; the order moved to Addons.
  keycode(SDLK_ESCAPE);
  keycode(SDLK_DOWN);
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN);                            // Mostrar destaque
  snprintf(name_str, sizeof name_str, "%s-conteudo-home.bmp", out2);
  capture(name_str, w);

  // "MEMORY USED BY IMAGES" (Advanced, 5th row): the right-hand panel
  // gets a bar, chart and cache statistics. Two Backs: closes the group
  // (focus goes up to the header) and returns to the index.
  keycode(SDLK_ESCAPE);
  keycode(SDLK_ESCAPE);
  goTab(7);                                    // Avancado
  keycode(SDLK_RETURN);
  for (i = 0; i < 4; i++) keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-imagens.bmp", out2);
  capture(name_str, w);

  // THE POSTER PREVIEW: Layout > Card style (6th group) > Width.
  keycode(SDLK_LEFT);                            // left also leads to the index
  goTab(2);                                    // Layout
  keycode(SDLK_RETURN);
  for (i = 0; i < 5; i++) keycode(SDLK_DOWN);    // grupos todos fechados
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN);
  snprintf(name_str, sizeof name_str, "%s-previa-cartaz.bmp", out2);
  capture(name_str, w);

  // MODO EDICAO numa lista de valores: Reproducao > Qualidade maxima.
  keycode(SDLK_ESCAPE); keycode(SDLK_ESCAPE);      // grupo -> cabecalho -> indice
  goTab(5);                                    // Reproducao
  keycode(SDLK_RETURN);
  for (i = 0; i < 4; i++) keycode(SDLK_DOWN);    // skips the two block labels
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-edicao.bmp", out2);
  capture(name_str, w);

  // LOGGING OUT TAKES TWO OKs: the first only arms. The capture stops at armed.
  keycode(SDLK_ESCAPE); keycode(SDLK_ESCAPE);
  goTab(0);                                    // Conta
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN); keycode(SDLK_DOWN);
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-sair-armado.bmp", out2);
  capture(name_str, w);
  assert(!settings_wants_quit());                // one OK does not log out

  // PINK ACCENT COLOR (the one from the capture approved in DESIGN.md), and the two
  // main screens again with it: Appearance > Accent color, six steps.
  keycode(SDLK_LEFT);
  goTab(1);                                    // Aparencia
  keycode(SDLK_RETURN);
  keycode(SDLK_RETURN);
  for (i = 0; i < 6; i++) keycode(SDLK_RIGHT);
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-rosa-aparencia.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_LEFT);
  goTab(2);                                    // Layout
  keycode(SDLK_RETURN);
  keycode(SDLK_DOWN);                            // Conteudo da Home
  keycode(SDLK_RETURN);
  for (i = 0; i < 4; i++) keycode(SDLK_DOWN);    // Barra lateral moderna
  snprintf(name_str, sizeof name_str, "%s-rosa-grupo.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_LEFT);
  snprintf(name_str, sizeof name_str, "%s-rosa-indice.bmp", out2);
  capture(name_str, w);

  // Conteudo agora mostra apenas Addons.
  goTab(3);                                    // Conteudo
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-conteudo.bmp", out2);
  capture(name_str, w);

  // In the dynamic theme the logo color is applied automatically, without a row
  // of its own in the interface. The capture checks the simplified Appearance list.
  keycode(SDLK_ESCAPE);
  goTab(1);                                    // Aparencia
  keycode(SDLK_RETURN);
  keycode(SDLK_RETURN);                          // edits the color (it is on Pink)
  for (i = 0; i < 6; i++) keycode(SDLK_RIGHT);   // Rosa(6) -> Dinamica imersiva(12)
  keycode(SDLK_RETURN);
  snprintf(name_str, sizeof name_str, "%s-aparencia-cor.bmp", out2);
  capture(name_str, w);
  assert(settings_color_live() == LIVE_COLOR_IMMERSIVE);
  assert(settings_color_logo());
  // Back to Pink: with no title in scene the dynamic has no art to take
  // the color from, and the pages below are for judging the screen, not the live color.
  keycode(SDLK_RETURN);
  for (i = 0; i < 6; i++) keycode(SDLK_LEFT);
  keycode(SDLK_RETURN);
  assert(settings_color_live() == 0);
  keycode(SDLK_DOWN);

  // ADVANCED > DIAGNOSTICS: the speed test attached to the diagnostics.
  keycode(SDLK_LEFT);
  goTab(7);                                    // Avancado
  keycode(SDLK_RETURN);
  for (i = 0; i < 6; i++) keycode(SDLK_DOWN);    // skips the "Diagnóstico" label
  snprintf(name_str, sizeof name_str, "%s-avancado-velocidade.bmp", out2);
  capture(name_str, w);
  keycode(SDLK_RETURN);                          // OK asks for the test screen
  assert(settings_asked_speed());

  // ALL THE ROWS, category by category and group by group, to be looked at
  // (the 1.5 merge removed the icon from the rows and the pos on the categories and
  // the groups). Pages of 6 steps. `LINHAS` is how many items with focus the
  // category has at the top level (groups count as one); `GRUPOS`, the rows of
  // each group — a mirror of TELA[] in settings.c.
  { static const int LINES[9] = { 3, 4, 6, 8, 3, 9, 3, 7, 4 };
    static const int GROUPS[9][6] = {
      [2] = { 5, 15, 9, 9, 3, 11 },            // Layout
      [4] = { 14, 10, 1 },                     // Integracoes
    };
    int c, g, p, k;
    for (c = 0; c < 9; c++) {
      goTab(c);
      keycode(SDLK_RETURN);
      for (p = 0; p * 6 < LINES[c]; p++) {
        snprintf(name_str, sizeof name_str, "%s-todas-c%d-%d.bmp", out2, c, p);
        capture(name_str, w);
        for (k = 0; k < 6; k++) keycode(SDLK_DOWN);
      }
      // AND THE LAST ROW: the jumps of 6 stop before it when the count does not
      // come out even (Playback has 9 — the languages were left out).
      if (LINES[c] > 6) {
        for (k = 0; k < 12; k++) keycode(SDLK_DOWN);
        snprintf(name_str, sizeof name_str, "%s-todas-c%d-fim.bmp", out2, c);
        capture(name_str, w);
      }
      for (g = 0; g < 6 && GROUPS[c][g]; g++) {
        goTab(c);
        keycode(SDLK_RETURN);
        for (i = 0; i < g; i++) keycode(SDLK_DOWN);
        keycode(SDLK_RETURN);                    // abre o grupo g
        for (p = 0; p * 6 < GROUPS[c][g]; p++) {
          for (k = 0; k < (p ? 6 : 1); k++) keycode(SDLK_DOWN);
          snprintf(name_str, sizeof name_str, "%s-todas-c%d-g%d-%d.bmp", out2, c, g, p);
          capture(name_str, w);
        }
        // Here WITHOUT going past the end: below the last option comes the next
        // group's header, and from it Back would go to the index instead of closing.
        if (GROUPS[c][g] > 6 && GROUPS[c][g] > 1 + 6 * (p - 1)) {
          for (k = 1 + 6 * (p - 1); k < GROUPS[c][g]; k++) keycode(SDLK_DOWN);
          snprintf(name_str, sizeof name_str, "%s-todas-c%d-g%d-fim.bmp", out2, c, g);
          capture(name_str, w);
        }
        keycode(SDLK_ESCAPE);                    // fecha; foco volta ao cabecalho
      }
    } }

  // "TRY THE LIVE COLOR" (what's-new card): the screen reopens already on
  // Appearance, with focus on the list, on the color row.
  settings_open_in_color();
  settings_start();
  assert(!settings_focus_no_index());
  snprintf(name_str, sizeof name_str, "%s-abrir-na-cor.bmp", out2);
  capture(name_str, w);

  tex_end();
  txt_end();
  gfx_end();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas da tela de Ajustes gravadas.");
  return 0;
}
