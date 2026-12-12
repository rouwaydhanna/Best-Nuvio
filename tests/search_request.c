// The Magic Remote click focuses the poster and synthesizes OK in the same event.
// The choice must be the clicked poster, even before the next draw.
#include <assert.h>
#include <string.h>
#include "../src/search.c"

int main(void) {
  CatItem items[2];
  HomeItem focused;
  SDL_Event ok;
  int idx_ = -1;
  memset(items, 0, sizeof items);
  snprintf(items[0].title_text, sizeof items[0].title_text, "Primeiro");
  snprintf(items[0].poster, sizeof items[0].poster, "poster-primeiro");
  snprintf(items[1].title_text, sizeof items[1].title_text, "Monstros");
  snprintf(items[1].poster, sizeof items[1].poster, "poster-monstros");
  cat_set(items, 2);
  discover_start();

  nRow = 1;
  row_i[0].n = 2;
  row_i[0].items[0] = 0;
  row_i[0].items[1] = 1;
  focus_start(&focusRes, 1, (int[]){2});
  panel = 1;
  request = -1;
  rectRes[0][1] = (GfxRect){300, 400, 220, 330};
  pointerResultFocus(0, 1);

  SDL_zero(ok);
  ok.type = SDL_KEYDOWN;
  ok.key.keysym.sym = SDLK_RETURN;
  search_event(&ok);
  assert(search_asked_open(&idx_));
  assert(idx_ == 1);
  assert(search_item_focused(&focused));
  assert(focused.idx_ == idx_);
  assert(!strcmp(focused.title_text, "Monstros"));
  assert(focused.rect.x == 300);
  assert(!search_asked_open(NULL));
  return 0;
}
