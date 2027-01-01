// Which way the big picture comes in (src/art_stack.h). The focus moves a few frames
// before its picture is there: in 2.26.0 the new place had already been taken for the old
// picture's by then, and everything faded.
#include "art_stack.h"
#include <assert.h>

float gfx_slide_current[3], gfx_over_current[2][4];
float gfx_quad_height = 1.0f;
int   anim_policy_reduced;
static int slides = 1, decoded = 1;
static Uint32 now = 1000;
Uint32 SDL_GetTicks(void) { return now; }
int settings_art_slides(void) { return slides; }
int app_snap_held(void) { return 0; }
GLuint tex_get_hero(const char *path) { return path[0] && decoded ? 1u : 0u; }

static ArtStack s;
static float seen[3];
static void draw(const ArtLayer *l, float a, void *ctx) { (void)a; (void)ctx; if (l == &s.l[0]) memcpy(seen, gfx_slide_current, sizeof seen); }
static void show(const char *path, int row, int col, int frames) {
  ArtLayer w;
  memset(&w, 0, sizeof w);
  snprintf(w.path, sizeof w.path, "%s", path);
  w.placed = 1; w.row = row; w.col = col;
  while (frames--) { now += 16; art_stack_draw(&s, &w, 1.0f, 0, draw, NULL); }
}
static void way(const char *what, int dx, int dy) {
  if (s.l[0].dx != dx || s.l[0].dy != dy) { printf("FAIL %s: %d %d\n", what, s.l[0].dx, s.l[0].dy); exit(1); }
  printf("ok   %s\n", what);
}

int main(void) {
  show("a", 0, 0, 60);
  show("b", 0, 1, 1);                 way("Right, at once", 1, 0);
  assert(seen[0] > 0.3f);
  show("b", 0, 1, 90);                assert(seen[0] == 0.0f && s.n == 1);
  show("b", 0, 2, 12);                // the focus is there, its picture not yet
  show("c", 0, 2, 1);                 way("Right, the picture later", 1, 0);
  show("c", 0, 2, 90);
  decoded = 0; show("d", 1, 0, 20); decoded = 1;
  show("d", 1, 0, 1);                 way("Down, decoded later", 0, 1);
  show("d", 1, 0, 90);
  show("d", 0, 2, 8); show("c", 0, 2, 1); way("Up", 0, -1);
  show("c", 0, 2, 90);
  show("e", 0, 2, 1);                 way("Another picture of the same title fades", 0, 0);
  show("e", 0, 2, 90);
  show("e", 0, 5, 120);               // the list changed around it: that is its place now
  show("f", 0, 4, 1);                 way("Left, after the list changed", -1, 0);
  show("f", 0, 4, 90);
  slides = 0; show("g", 0, 5, 1);     way("Setting off: fades", 0, 0);
  puts("art_stack: all ok");
  return 0;
}
