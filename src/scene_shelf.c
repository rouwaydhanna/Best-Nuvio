#include "scene_shelf.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST_FILE "scene-books.txt"      // a line for each: where it is, and what it is of
#define KIND      1                      // another way of finding or describing faces: another number

typedef struct { int place, whole; unsigned title, film; } Kept;
static Kept kept[SCENE_SHELF];           // the oldest first
static int nKept, loaded;

static void nameOf(char *dst, size_t size, int place) { snprintf(dst, size, "scene-book-%d.txt", place); }

static void load(void) {
  char *all;
  if (loaded) return;
  loaded = 1;
  if (!(all = data_read(LIST_FILE))) return;
  for (char *line = all, *next; line && *line && nKept < SCENE_SHELF; line = next) {
    Kept k;
    int kind = 0, twice = 0;
    if ((next = strchr(line, '\n'))) *next++ = 0;
    if (sscanf(line, "%d %d %u %u %d", &kind, &k.place, &k.title, &k.film, &k.whole) != 5 || kind != KIND || k.place < 0 || k.place >= SCENE_SHELF) continue;
    for (int i = 0; i < nKept; i++) twice |= kept[i].place == k.place;
    if (!twice) kept[nKept++] = k;
  }
  free(all);
}

static void saveList(void) {
  char all[SCENE_SHELF * 64], *p = all;
  *p = 0;
  for (int i = 0; i < nKept; i++) p += sprintf(p, "%d %d %u %u %d\n", KIND, kept[i].place, kept[i].title, kept[i].film, kept[i].whole);
  data_write_light(LIST_FILE, all);
}

static void takeOut(int i) { memmove(&kept[i], &kept[i + 1], (size_t)(nKept - i - 1) * sizeof *kept); nKept--; }

void scene_shelf_put(unsigned title, unsigned film, int whole, const SceneBook *b) {
  Kept k = { .title = title, .film = film, .whole = whole != 0 };
  char name[32], *text = scene_book_text(b), *file;
  int used = 0;
  if (!text) return;
  load();
  // The same film again, or the same title with other pictures: one of them is enough.
  for (int i = nKept - 1; i >= 0; i--) if (kept[i].film == film || kept[i].title == title) takeOut(i);
  if (nKept == SCENE_SHELF) takeOut(0);
  for (int i = 0; i < nKept; i++) used |= 1 << kept[i].place;
  while (used >> k.place & 1) k.place++;
  nameOf(name, sizeof name, k.place);
  if ((file = malloc(strlen(text) + 32))) {
    // The number is in the book as well: the list may be older than the file.
    sprintf(file, "%u\n%s", film, text);
    if (data_write_light(name, file)) kept[nKept++] = k;
    free(file);
  }
  saveList();
  free(text);
}

SceneBook *scene_shelf_get(unsigned film, int pictures) {
  SceneBook *b = NULL;
  load();
  for (int i = 0; i < nKept && !b; i++) {
    char name[32], *text, *rest;
    if (kept[i].film != film) continue;
    nameOf(name, sizeof name, kept[i].place);
    text = data_read(name); rest = text ? strchr(text, '\n') : NULL;
    if (rest && strtoul(text, NULL, 10) == film) b = scene_book_read(rest + 1, pictures);
    free(text);
    if (b) { Kept k = kept[i]; takeOut(i); kept[nKept++] = k; }     // used last
    else { takeOut(i); i--; }
  }
  return b;
}

int scene_shelf_whole(unsigned title) {
  load();
  for (int i = 0; i < nKept; i++) if (kept[i].title == title) return kept[i].whole;
  return 0;
}
void scene_shelf_forget(void) { nKept = loaded = 0; }
