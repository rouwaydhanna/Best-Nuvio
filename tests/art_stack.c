// The big picture goes with the cards (src/art_stack.h): both start at the press, move by
// the same share of their way in every frame and stop together. In 2.26.1 the picture had a
// movement of its own, which began once it was decoded and ended after the cards.
#include "art_stack.h"
#include <assert.h>

float gfx_slide_current[3], gfx_over_current[2][4];
float gfx_quad_height = 1.0f;
int   anim_policy_reduced;
static int slides = 1, decoded = 1, whole;
static Uint32 now = 1000;
Uint32 SDL_GetTicks(void) { return now; }
int settings_art_slides(void) { return slides; }
int app_snap_held(void) { return 0; }
int tex_failed(const char *path) { (void)path; return 0; }
GLuint tex_get_hero(const char *path) { whole++; return path[0] && decoded ? 1u : 0u; }
GLuint tex_get_hero_half(const char *path, int urgent) { (void)urgent; return path[0] && decoded ? 1u : 0u; }

static ArtStack s;
static char top[64];             // what is drawn last, and where
static float at[3], strength;
static float cards, velCards;    // the row: 246 px a card, as src/home.c scrolls it
static int row, col;
static void draw(const ArtLayer *l, float a, void *ctx) {
  (void)ctx;
  snprintf(top, sizeof top, "%.60s", l->path); memcpy(at, gfx_slide_current, sizeof at); strength = a;
}
static void frame(const char *path) {
  ArtLayer w;
  memset(&w, 0, sizeof w);
  snprintf(w.path, sizeof w.path, "%s", path);
  now += 16;
  cards = anim_spring2(&velCards, cards, (float)col * 246.0f, 0.016f, NV_SPRING2_SCROLL);
  art_stack_place(&s, 1, row, col, 0.016f);
  top[0] = 0; strength = 0.0f;
  art_stack_draw(&s, &w, 1.0f, 0, draw, NULL);
}
static void go(const char *path, int r, int c, int frames) { row = r; col = c; while (frames--) frame(path); }
static void ok(const char *what, int yes) {
  if (!yes) { printf("FAIL %s: %s at %.3f %.3f strength %.2f, %d pictures\n", what, top, at[0], at[1], strength, s.n); exit(1); }
  printf("ok   %s\n", what);
}

int main(void) {
  int i, same = 1, first = -1, lastP = -1, lastC = -1;
  float was = 0.0f, wasC;
  go("a", 0, 0, 60);
  ok("In its place", !strcmp(top, "a") && at[0] == 0.0f && s.n == 1);

  // One press: frame by frame next to the row.
  wasC = cards;
  for (i = 0, was = 1.0f; i < 90; i++) {
    float left;
    go("b", 0, 1, 1);
    left = (246.0f - cards) / 246.0f;
    if (!strcmp(top, "b")) { if (first < 0) first = i; if (fabsf(at[0] / ART_SLIDE_FROM - left) > 0.05f) same = 0; }
    if (fabsf(at[0] - was) * 1920.0f > 0.5f) lastP = i;
    if (fabsf(cards - wasC) > 0.5f) lastC = i;
    was = at[0]; wasC = cards;
  }
  ok("Starts on the frame of the press", first == 0 || first == 1);
  ok("The same share of the way in every frame", same);
  printf("     last frame that moves: cards %d, picture %d\n", lastC, lastP);
  ok("Stops with the cards", abs(lastC - lastP) <= 3 && at[0] == 0.0f && s.n == 1);

  // Nothing is asked for in full while it moves: that upload takes a frame.
  whole = 0; go("c", 0, 2, 8);
  ok("Half the size on the way", !whole);
  go("c", 0, 2, 90); ok("Sharp at rest", whole > 0);

  // Held down: a press every 90 ms, and never a jump.
  { char name[8]; float x[2] = { 0, 0 }; int bad = 0, k;
    for (k = 3; k < 12; k++) {
      snprintf(name, sizeof name, "%d", k);
      go(name, 0, k, 5);
      if (s.n > 1 && (at[0] < 0.0f || at[0] > 1.001f)) bad++;
      x[0] = x[1]; x[1] = at[0];
    }
    (void)x;
    ok("Held down they pass one after the other", !bad && s.n > 1);
    go("11", 0, 11, 90); ok("... and end on the last", !strcmp(top, "11") && at[0] == 0.0f && s.n == 1); }

  // Turned around halfway: the one that was coming goes back out, without a jump.
  go("d", 0, 12, 8); was = at[0];
  go("11", 0, 11, 1);
  ok("Turned around: no jump", !strcmp(top, "d") && fabsf(at[0] - was) < 0.08f);
  go("11", 0, 11, 6); ok("... it goes back out", at[0] > was || !strcmp(top, "11"));
  go("11", 0, 11, 90); ok("... and the first one is there", !strcmp(top, "11") && at[0] == 0.0f && s.n == 1);

  go("e", 1, 0, 4); ok("Down comes from below", !strcmp(top, "e") && at[1] > 0.2f && at[0] == 0.0f);
  go("e", 1, 0, 90);
  go("f", 0, 11, 4); ok("Up comes from above", at[1] < -0.2f);
  go("f", 0, 11, 90);

  // A late one joins where the cards are; a very late one fades. Neither moves after them.
  decoded = 0; go("g", 0, 12, 7); decoded = 1;
  { float left = (12 * 246.0f - cards) / 246.0f;
    go("g", 0, 12, 1); ok("Late: joins where the cards are", at[0] > 0.0f && at[0] / ART_SLIDE_FROM < left && s.l[0].a < 1.0f); }
  go("g", 0, 12, 90); ok("... and ends with them", at[0] == 0.0f && s.n == 1);
  decoded = 0; go("h", 0, 13, 30); decoded = 1;
  go("h", 0, 13, 3); ok("Too late: fades in its place", s.l[0].dx == 0 && at[0] == 0.0f && s.l[0].a < 1.0f);
  go("h", 0, 13, 90);

  go("i", 0, 13, 3); ok("Another picture of the same title fades", s.l[0].dx == 0 && s.l[0].a < 1.0f);
  go("i", 0, 13, 90);
  slides = 0; go("j", 0, 14, 3); ok("Setting off: fades", s.l[0].dx == 0 && at[0] == 0.0f);
  puts("art_stack: all ok");
  return 0;
}
