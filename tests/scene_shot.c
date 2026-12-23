// scene_shot_has_film: is the film in the TV's screenshot, or a black hole?
// js_bytes: the picture out of the service's answer.
#include "../src/js.h"
#include "../src/scene_shot.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char px[540][960][4];
static void fill(int y0, int y1, int x0, int x1, int v, int noise) {
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
    for (int k = 0; k < 3; k++) px[y][x][k] = (unsigned char)(v + (noise ? (x * 7 + y * 13 + k) % noise : 0));
}
static int film(void) { return scene_shot_has_film(&px[0][0][0], 960, 540, 960 * 4); }

int main(void) {
  size_t n; unsigned char *b;
  memset(px, 0, sizeof px);                 assert(!film());       // a hole
  fill(330, 540, 0, 960, 180, 60);          assert(!film());       // a hole with the player's controls under it
  fill(20, 75, 300, 660, 230, 20);          assert(!film());       // and a notice at the top
  memset(px, 0, sizeof px); fill(0, 540, 0, 960, 90, 0);   assert(!film());   // one flat gray is no film
  memset(px, 0, sizeof px); fill(70, 470, 0, 960, 40, 90); assert(film());    // a film with its black bars
  memset(px, 0, sizeof px); fill(100, 260, 380, 640, 12, 40); assert(film()); // a dark scene with one lit face
  b = js_bytes("{\"a\":\"x\",\"jpg\":\"aGVsbG8=\"}", NULL, "jpg", &n);
  assert(b && n == 5 && !memcmp(b, "hello", 5)); free(b);
  assert(!js_bytes("{\"jpg\":\"aGVsbG8", NULL, "jpg", &n) && !n);
  assert(!js_bytes("{\"jpg\":null}", NULL, "jpg", &n));
  { const char *two = "{\"error\":\"no\"},{\"jpg\":\"aGk=\"}";
    assert(!js_bytes(two, js_end(two), "jpg", &n)); }              // the next one's picture is not this one's
  puts("scene_shot: ok");
  return 0;
}
