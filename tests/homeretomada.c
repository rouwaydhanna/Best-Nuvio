// SPOTLIGHT DOWN AND THE "RESUME NOW" MENU (Roro, 2026-12-07).
//
//   1. Down from the spotlight lands on the card of the SAME title in the row
//      below (Continue watching), not on the card last focused there.
//   2. The poster menu opened on the "Resume now" card offers "Start from
//      beginning" and "Dismiss from Resume now". Start asks for playback from
//      zero; Dismiss drops only that row: the title keeps its progress and its
//      Continue watching card.
//   3. "Remove from Continue Watching" takes it out of Tonight and of "Resume now"
//      too, and Undo brings it back.
//
// No window or network: includes src/home.c (its focus state is static) and
// links the rest of the app, like tests/hold.sh.
#include "../src/home.c"
#include "ctxmenu.h"
#include "data.h"
#include "undo.h"
#include <assert.h>

static Uint32 clock_ = 1000;
static void frame_(void) { clock_ += 16; home_update(0.016f, clock_); }
static void keycode(void (*f)(const SDL_Event *), int kind, int k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = kind; e.key.keysym.sym = k;
  f(&e);
}
static void undoKey(const SDL_Event *e) { assert(undo_event(e)); }
static const Row *inHome(const char *key2) {
  for (int r = 0; r < nRows; r++) if (!strcmp(rows[r].key2, key2)) return &rows[r];
  return NULL;
}

// The look on this TV: 0 = 2.0 (one row at a time, "Tonight" first), 1 = 1.6.
static void look(int old) {
  static char dir[] = "/tmp/nuvio-homeretomada-XXXXXX";
  static int made;
  char path_str[600];
  FILE *f;
  if (!made++) { assert(mkdtemp(dir)); setenv("NUVIO_DADOS", dir, 1); data_start(NULL); }
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dir);
  f = fopen(path_str, "w");
  assert(f);
  fprintf(f, "estilo16Local 0\nbarraDireitaLocal 0\npaginaAbasLocal 0\nstyle20Local %d\n"
             "oneRowLocal %d\ntonightLocal %d\n", old, old, old);
  fclose(f);
  settings_dir(dir);
}

int main(void) {
  static CatItem it[5];
  static CatRow fs[2];
  const Row *cw;
  int i;
  row_set_limit(ROW_LIMIT_MAX);
  look(1);
  settings_apply_blob("{\"continueWatchingEnabled\":true}");
  for (i = 0; i < 5; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%07d", 100 + i);
    snprintf(it[i].title_text, sizeof it[i].title_text, "S%d", i);
    snprintf(it[i].kind, sizeof it[i].kind, "movie");
    it[i].progress = i < 4 ? 40 : 0;
  }
  snprintf(fs[0].key2, sizeof fs[0].key2, "continue_watching");
  snprintf(fs[0].title_text, sizeof fs[0].title_text, "Continue Watching");
  fs[0].ini = 0; fs[0].n = 4;
  snprintf(fs[1].key2, sizeof fs[1].key2, "lista");
  snprintf(fs[1].title_text, sizeof fs[1].title_text, "List");
  snprintf(fs[1].base, sizeof fs[1].base, "https://addon.invalid");
  snprintf(fs[1].catId, sizeof fs[1].catId, "top");
  fs[1].ini = 4; fs[1].n = 1;
  cat_set_all(it, 5, fs, 2);
  frame_(); frame_();
  cw = inHome("continue_watching");
  assert(cw && rows[0].key2 == cw->key2);

  // 1. Last focus in the row was card 0; the spotlight shows card 3.
  focusHero = 1;
  focus.columnRemembered[0] = 0;
  heroCurrent = 3;
  keycode(home_event, SDL_KEYDOWN, SDLK_DOWN);
  if (focusHero || focus.row != 0 || focus.column != 3) {
    fprintf(stderr, "Down from the spotlight went to row %d column %d (expected 0/3)\n",
            focus.row, focus.column);
    return 1;
  }
  puts("ok  descer do destaque foca o mesmo titulo em Continuar assistindo");
  // A title that is not in the row: the remembered column, as before.
  keycode(home_event, SDL_KEYDOWN, SDLK_UP);
  assert(focusHero);
  focus.columnRemembered[0] = 1;
  heroCurrent = 4;
  keycode(home_event, SDL_KEYDOWN, SDLK_DOWN);
  assert(!focusHero && focus.row == 0 && focus.column == 1);
  puts("ok  title outside the row: column remembered");

  // 2. A session that stopped midway: the "Resume now" row on top.
  home_register_ret(2, 600.0, 3000.0);
  frame_();
  assert(inHome("last_session") && rows[0].kind == ROW_RET);
  ctx_mark_resumed();
  ctx_open(2);
  assert(ctx_is_open());
  keycode(ctx_event, SDL_KEYUP, SDLK_RETURN);     // the OK that opened it
  keycode(ctx_event, SDL_KEYDOWN, SDLK_RETURN);   // 1st option: Start from beginning
  assert(!ctx_is_open() && ctx_asked_of_start() == 2 && ctx_asked_of_start() == -1);
  puts("ok  resume menu: Start from the beginning asks for the title");

  ctx_mark_resumed();
  ctx_open(2);
  keycode(ctx_event, SDL_KEYUP, SDLK_RETURN);
  keycode(ctx_event, SDL_KEYDOWN, SDLK_DOWN);
  keycode(ctx_event, SDL_KEYDOWN, SDLK_RETURN);   // 2nd: Dismiss from Resume now
  assert(!ctx_is_open());
  frame_();
  assert(!inHome("last_session"));
  cw = inHome("continue_watching");
  assert(cw && cw->n == 4 && cat_item(2)->progress == 40);
  puts("ok  dispensar tira so a Retomar agora; Continuar assistindo fica igual");

  // An ordinary card's menu does not carry the two rows.
  ctx_open(0);
  keycode(ctx_event, SDL_KEYUP, SDLK_RETURN);
  keycode(ctx_event, SDL_KEYDOWN, SDLK_RETURN);   // 1st option is "Ver detalhes" again
  assert(ctx_asked_details() == 0 && ctx_asked_of_start() == -1);
  puts("ok  card comum: menu de sempre");

  // 3. The same in 2.0: "Tonight" comes first and takes over both rows, and its
  //    first card, the one that stopped midway, still offers the resume menu.
  look(0);
  keyPressed = 0;
  home_register_ret(2, 600.0, 3000.0);
  frame_(); frame_();
  assert(!strcmp(rows[0].key2, "tonight") && rows[0].n == 4);
  assert(!inHome("last_session") && !inHome("continue_watching"));
  assert(!focusHero && focus.row == 0 && focus.column == 0);
  assert(!strcmp(cat_item(rowItemIndex(&rows[0], 0))->imdb, it[2].imdb));
  assert(cardResumed(0, 0) && !cardResumed(0, 1));
  assert(home_at_top());
  puts("ok  2.0: Tonight leads with what stopped midway, without repeating rows");

  // 4. "Remove from Continue Watching" on that first card (Roro, 2026-12-25): the title
  //    leaves Tonight, and "Resume now" in the older looks; Undo brings both back.
  { const Row *t; int old, k, there;
    for (old = 0; old < 2; old++) {
      look(old);
      assert(prog_write_local(it[2].imdb, 0, 0, 600.0, 3000.0));
      home_register_ret(2, 600.0, 3000.0);
      frame_(); frame_();
      assert(old ? !!inHome("last_session") : !strcmp(rows[0].key2, "tonight"));
      ctx_mark_resumed();
      ctx_open(cat_index_by_imdb(it[2].imdb));
      keycode(ctx_event, SDL_KEYUP, SDLK_RETURN);
      for (k = 0; k < 5; k++) keycode(ctx_event, SDL_KEYDOWN, SDLK_DOWN);
      keycode(ctx_event, SDL_KEYDOWN, SDLK_RETURN);
      assert(!ctx_is_open());
      frame_(); frame_();
      assert(!inHome("last_session"));
      t = inHome(old ? "continue_watching" : "tonight");
      assert(t);
      for (k = there = 0; k < t->n; k++) there |= !strcmp(cat_item(rowItemIndex(t, k))->imdb, it[2].imdb);
      assert(!there && t->n == 3);
      keycode(undoKey, SDL_KEYDOWN, SDLK_PAGEUP);     // CH+
      cat_swap_resume(it, 4);                         // what cw_service_pump does with it
      frame_(); frame_();
      assert(old ? !!inHome("last_session") : !strcmp(cat_item(rowItemIndex(&rows[0], 0))->imdb, it[2].imdb));
    }
  }
  puts("ok  removed from Continue Watching: gone from Tonight and Resume now, back with Undo");
  puts("homeretomada: tudo ok");
  return 0;
}
