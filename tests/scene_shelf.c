// What was learned of the last films and episodes is still there after a start
// (src/scene_shelf.c). The files are here in memory.
#include "scene_shelf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(int ok, const char *what) { printf("  %-74s %s\n", what, ok ? "ok" : "FAILED"); if (!ok) bad = 1; }

static struct { char name[40], *text; } file[16];
static int full;
static char **at(const char *name) {
  int i = 0;
  while (i < 15 && file[i].name[0] && strcmp(file[i].name, name)) i++;
  snprintf(file[i].name, sizeof file[i].name, "%s", name);
  return &file[i].text;
}
char *data_read(const char *name) { return *at(name) ? strdup(*at(name)) : NULL; }
int data_write_light(const char *name, const char *text) { if (full) return 0; free(*at(name)); *at(name) = strdup(text); return 1; }
static int files(void) { int n = 0; for (int i = 0; i < 16; i++) n += file[i].text && !strncmp(file[i].name, "scene-book-", 11); return n; }

// A film of `n` gray pictures, of which only the colors of the first `seen` are known.
static SceneBook *film(int n, int seen) {
  static unsigned char px[64 * 36 * 4];
  SceneBook *b = scene_book_open(n);
  for (int i = 0; i < seen; i++) { memset(px, i * 20 + 5, sizeof px); scene_book_colors(b, i, px, 64, 36, 64 * 4); }
  return b;
}
static int there(unsigned number, int n, int seen) {
  SceneBook *b = scene_shelf_get(number, n);
  int ok = b && scene_book_has_colors(b, seen - 1) && !scene_book_has_colors(b, seen);
  scene_book_close(b);
  return ok;
}

int main(void) {
  SceneBook *b = film(10, 4), *c = film(10, 7);
  check(!scene_shelf_get(100, 10) && !scene_shelf_whole(1), "nothing is on it yet");
  scene_shelf_put(1, 100, 0, b);
  check(there(100, 10, 4) && !scene_shelf_whole(1), "a book that is not finished");
  check(!scene_shelf_get(101, 10) && !scene_shelf_get(100, 11), "not of other pictures");
  scene_shelf_put(1, 100, 1, c);
  check(there(100, 10, 7) && scene_shelf_whole(1) && files() == 1, "finished, it takes the place of the one before");
  scene_shelf_forget();
  check(scene_shelf_whole(1) && there(100, 10, 7), "after a start it is still there");
  scene_shelf_put(1, 200, 1, b);
  check(!scene_shelf_get(100, 10) && there(200, 10, 4), "the same episode with other pictures: only the last");

  for (unsigned i = 2; i <= SCENE_SHELF; i++) scene_shelf_put(i, 200 + i, 1, b);
  check(there(200, 10, 4) && there(202, 10, 4) && files() == SCENE_SHELF, "as many as there is room for");
  check(there(200, 10, 4), "one of them is opened again");
  scene_shelf_put(50, 500, 1, b); scene_shelf_put(51, 501, 1, c);
  check(files() == SCENE_SHELF && there(501, 10, 7) && there(500, 10, 4) && there(200, 10, 4), "a new one takes the place of the one not opened for longest");
  { int gone = 0; for (unsigned i = 2; i <= SCENE_SHELF; i++) gone += !scene_shelf_whole(i); check(gone == 2, "  and of no other"); }

  full = 1; scene_shelf_put(60, 600, 1, b); full = 0;
  check(!scene_shelf_whole(60) && !scene_shelf_get(600, 10), "a TV without room for it: nothing is kept");
  scene_shelf_forget();
  for (int i = 0; i < 16; i++) if (file[i].text && !strncmp(file[i].name, "scene-book-", 11)) file[i].text[strlen(file[i].text) / 2] = 'x';
  check(!scene_shelf_get(501, 10) && !scene_shelf_whole(51), "a damaged book is no book, and is not counted any more");
  data_write_light("scene-books.txt", "rubbish\n1 9 1 1 1\n1 0 7 700 1\n1 0 8 800 1\n2 1 9 900 1\n");
  scene_shelf_forget();
  check(scene_shelf_whole(7) && !scene_shelf_whole(8) && !scene_shelf_whole(9) && !scene_shelf_get(700, 10), "nor is a damaged list a list");
  scene_book_close(b); scene_book_close(c);
  for (int i = 0; i < 16; i++) free(file[i].text);
  puts(bad ? "FAILED" : "PASS");
  return bad;
}
