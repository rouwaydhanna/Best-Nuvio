// A film of 40 made-up pictures: rooms in different colors, and in them portraits from
// deploy/app/art/elenco. Which pictures are one scene (src/same_scene.c), and who is in it
// (src/scene_book.c).
#include "scene_book.h"
#include <SDL2/SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(int ok, const char *what) { printf("  %-74s %s\n", what, ok ? "ok" : "FAILED"); if (!ok) bad = 1; }

#define W 320
#define H 180
static unsigned char px[W * H * 4];
static SDL_Surface *portrait[3];
// A room: its wall, its floor, and something in it that stands elsewhere in each picture.
static const unsigned char ROOM[][3][3] = {
  { { 60, 90, 150 }, { 40, 50, 80 }, { 200, 190, 160 } }, { { 170, 120, 70 }, { 90, 50, 30 }, { 220, 60, 50 } },
  { { 70, 120, 60 }, { 110, 100, 60 }, { 160, 200, 230 } }, { { 25, 25, 30 }, { 12, 12, 14 }, { 90, 70, 60 } } };
static void room(int r, int i) {
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    int at = y > 120 ? 1 : x > 200 + i * 37 % 90 && x < 235 + i * 37 % 90 && y > 40 ? 2 : 0;
    for (int c = 0; c < 3; c++) px[(y * W + x) * 4 + c] = (unsigned char)(ROOM[r][at][c] * (90 + x * 20 / W) / 100);
    px[(y * W + x) * 4 + 3] = 255;
  }
}
static void put(int who, int x0, int w, int h) {
  const SDL_Surface *s = portrait[who];
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    int xa = x * s->w / w, xb = (x + 1) * s->w / w, ya = y * s->h / h, yb = (y + 1) * s->h / h, sum[3] = { 0, 0, 0 }, n = 0;
    for (int j = ya; j < yb; j++) for (int i = xa; i < xb; i++, n++) for (int c = 0; c < 3; c++) sum[c] += ((unsigned char *)s->pixels)[j * s->pitch + i * 4 + c];
    for (int c = 0; c < 3 && n; c++) px[((y + H - h) * W + x + x0) * 4 + c] = (unsigned char)(sum[c] / n);
  }
}

int main(int argc, char **argv) {
  // 0-9 the blue room, 10-19 the brown one, 20-29 the green one, 30-39 the dark one.
  static const signed char IN[40][2] = { [3] = { 1, 0 }, [5] = { 2, 1 }, [6] = { 1, 0 }, [11] = { 3, 0 }, [13] = { 3, 1 }, [22] = { 2, 0 }, [24] = { 2, 0 } };
  static FaceKnown known[6];
  static unsigned char in[40];
  SceneBook *b = scene_book_open(40);
  int who[8], n, m, pictures = 0;
  char line[90];
  faces_start(argc > 1 ? argv[1] : "deploy/app/art");
  check(faces_ready() && b, "the models open");
  if (bad) return 1;
  for (int p = 0; p < 3; p++) {
    char f[600];
    float v[FACE_NUMBERS];
    Face face;
    SDL_Surface *s;
    snprintf(f, sizeof f, "%s/elenco/00_%d.jpg", argc > 1 ? argv[1] : "deploy/app/art", p + 1);
    s = IMG_Load(f);
    if (!s) { printf("no picture %s\n", f); return 1; }
    portrait[p] = s = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!faces_find(s->pixels, s->w, s->h, s->pitch, 1, &face, 1)) { check(0, "a face in the portrait"); return 1; }
    faces_describe(s->pixels, s->w, s->h, s->pitch, &face, v); face_code(v, known[p * 2].v);
    faces_describe_small(s->pixels, s->w, s->h, s->pitch, &face, v); face_code(v, known[p * 2 + 1].v);
    known[p * 2].person = known[p * 2 + 1].person = (unsigned char)p; known[p * 2 + 1].kind = FACE_PHOTO_SMALL;
  }
  check(face_codes_alike(known[0].v, known[1].v) > .5f && face_codes_alike(known[0].v, known[3].v) < .4f, "a face made small is still that face");

  for (int i = 0; i < 40; i++) {
    room(i / 10, i);
    for (int k = 0; k < 2; k++) if (IN[i][k]) put(IN[i][k] - 1, k ? 190 : 40, 80, 118);
    scene_book_colors(b, i, px, W, H, W * 4);
    if (i == 5) {
      check(!scene_book_looked(b, i), "nobody has looked at it yet");
      check(scene_book_look(b, i, px, W, H, W * 4) == 2, "two faces in one picture");
      check(scene_book_look(b, i, px, W, H, W * 4) == 0 && scene_book_faces(b) == 3, "the same picture is not looked at twice");
    } else if (i == 6) {                                   // as the hands of scene_cast.c do it
      SceneSeen seen;
      scene_book_see(i, px, W, H, W * 4, &seen);
      check(seen.n == 1 && !scene_book_looked(b, i) && scene_book_faces(b) == 3, "seeing alone puts nothing into the book");
      check(scene_book_add(b, i, &seen) == 1 && scene_book_looked(b, i) && scene_book_faces(b) == 4, "  that is done afterwards");
      check(scene_book_add(b, i, &seen) == 0 && scene_book_add(b, 40, &seen) == 0 && scene_book_faces(b) == 4, "  once, and not beyond the end");
    } else if (i != 14) scene_book_look(b, i, px, W, H, W * 4);
  }
  check(scene_book_has_colors(b, 39) && !scene_book_has_colors(b, 40) && !scene_book_looked(b, 14), "what has been seen and what has not");
  scene_book_name(b, known, 6, 3);

  n = scene_book_who(b, 5, 1, who, 8, &pictures);
  check(n == 2 && pictures == 9, "a minute before and half a minute after are the same scene");
  n = scene_book_who(b, 9, 1, who, 8, &pictures);
  snprintf(line, sizeof line, "the last picture before the cut: %d people, %d pictures", n, pictures);
  check(n == 2 && pictures == 7, line);
  n = scene_book_who(b, 10, 1, who, 8, &pictures);
  check(n == 2 && (who[0] == 2) + (who[1] == 2) == 1 && pictures == 4, "right after the cut nobody of the scene before is named");
  check(who[0] + who[1] == 2 && who[0] != 1 && who[1] != 1, "  but whoever comes in a moment is");
  n = scene_book_who(b, 13, 1, who, 8, NULL);
  check(n == 2, "both of them in the middle of it");
  n = scene_book_who(b, 21, 1, who, 8, NULL);
  check(n == 1 && who[0] == 1, "the third scene has one");
  check(scene_book_who(b, 35, 1, who, 8, NULL) == 0, "an empty room has nobody");
  { // The scene stays as it was while the question does, and the names in it do not.
    SceneBook *c = scene_book_open(40);
    int first, later;
    for (int i = 3; i < 8; i++) { room(0, i); for (int k = 0; k < 2; k++) if (IN[i][k]) put(IN[i][k] - 1, k ? 190 : 40, 80, 118); scene_book_colors(c, i, px, W, H, W * 4); scene_book_look(c, i, px, W, H, W * 4); }
    first = scene_book_who(c, 7, 1, who, 8, &pictures);
    scene_book_name(c, known, 6, 3);
    for (int i = 8; i < 10; i++) { room(0, i); scene_book_colors(c, i, px, W, H, W * 4); }
    later = scene_book_who(c, 7, 0, who, 8, &m);
    check(!first && later == 2 && pictures == 5 && m == 5, "a scene keeps its pictures, and gets names as they come");
    scene_book_who(c, 7, 1, who, 8, &m); check(m == 7, "  until it is asked for anew"); scene_book_who(c, 6, 0, who, 8, &m); check(m == 7, "  or for another place");
    scene_book_close(c); }
  check(scene_book_who(b, 13, 1, who, 1, NULL) == 1, "no more than there is room for");
  // Written down and read again: the same book, once the names are made again.
  { char *text = scene_book_text(b), *again, *mid;
    SceneBook *c = text ? scene_book_read(text, 40) : NULL;
    int same = c != NULL, w2[8], p1, p2;
    if (c) {
      scene_book_name(c, known, 6, 3);
      for (int i = 0; i < 40; i++) { n = scene_book_who(b, i, 1, who, 8, &p1); same = same && scene_book_who(c, i, 1, w2, 8, &p2) == n && p1 == p2 && !memcmp(who, w2, (size_t)n * sizeof *who); }
      check(same && !scene_book_looked(c, 14) && scene_book_looked(c, 13) && scene_book_faces(c) == scene_book_faces(b), "written down and read again it says the same");
      again = scene_book_text(c); check(again && !strcmp(again, text), "  and is written the same way"); free(again);
      scene_book_close(c);
    } else check(0, "written down and read again");
    check(!scene_book_read(text, 41) && !scene_book_read("", 40) && !scene_book_read("40 3\nrubbish\n", 40) && !scene_book_read(NULL, 40), "of another film, or no book at all");
    mid = strdup(text); same = 1;
    for (size_t k = 0, len = strlen(text); k < len; k += len / 60) {       // cut off, and with a wrong letter
      mid[k] = 0; c = scene_book_read(mid, 40); same = same && !c; scene_book_close(c);
      mid[k] = 'x'; c = scene_book_read(mid, 40); same = same && !c; scene_book_close(c);
      mid[k] = text[k];
    }
    check(same, "and a damaged one is no book");
    free(mid); free(text); }
  scene_book_name(b, known, 0, 0);
  check(scene_book_who(b, 5, 1, who, 8, NULL) == 0, "without a photo of anybody nobody has a name");
  scene_book_close(b);

  // The rules alone.
  { static SceneColors c[40];
    static unsigned char have[40];
    static SceneDress d[2];
    for (int i = 0; i < 40; i++) { room(i < 4 ? 0 : i == 4 ? 1 : i < 8 ? 0 : i / 10, i); have[i] = (unsigned char)scene_colors(px, W, H, W * 4, 0, 0, W, H, &c[i]); }
    check(scene_colors_alike(&c[0], &c[1]) > .9f && scene_colors_alike(&c[0], &c[4]) < .5f, "one room is like itself, and not like another");
    m = same_scene(c, have, 40, .85f, NULL, 0, 3, in);
    check(in[2] && !in[4] && in[5], "a cut to elsewhere and back does not end the scene, and is not in it");
    check(m == 6, "  and all of the others are");
    have[5] = 0;
    same_scene(c, have, 40, .85f, NULL, 0, 3, in);
    check(!in[5], "a picture nobody has seen is not in it");
    have[5] = 1;
    // Somebody in the same clothes in both, in places that are half alike.
    room(0, 0); for (int y = 0; y < H; y++) for (int x = 0; x < W / 3; x++) memcpy(&px[(y * W + x) * 4], ROOM[1][0], 3);
    scene_colors(px, W, H, W * 4, 0, 0, W, H, &c[9]);
    { float half = scene_colors_alike(&c[7], &c[9]);
      snprintf(line, sizeof line, "a place half like the other: %.2f", half); check(half > .5f && half < .85f, line); }
    for (int i = 0; i < 2; i++) { d[i].picture = i ? 9 : 7; d[i].group = 1; d[i].dressed = 1; scene_colors(px, W, H, W * 4, 0, 0, 40, 40, &d[i].clothes); }
    same_scene(c, have, 40, .85f, NULL, 0, 9, in); check(!in[7], "  is another scene");
    same_scene(c, have, 40, .85f, d, 2, 9, in); check(in[7], "  unless the same person wears the same there");
    d[1].group = 2; same_scene(c, have, 40, .85f, d, 2, 9, in); check(!in[7], "  the same clothes on somebody else say nothing");
    { static SceneColors film[120];
      static unsigned char all[120];
      for (int i = 0; i < 120; i++) { film[i] = c[i / 30 * 10]; all[i] = 1; }
      check(same_scene_limit(film, all, 120) > .94f, "a film that comes back to the same rooms asks for more");
      for (int i = 0; i < 120; i++) { for (int k = 0; k < SCENE_COLORS; k++) film[i].v[k] = 0; film[i].v[i] = 255; }
      check(same_scene_limit(film, all, 120) == .8f, "one that never does for less");
      memset(all, 0, 100); check(same_scene_limit(film, all, 120) == .85f, "and with little seen of it yet, for the usual");
      memset(all, 1, 100); memset(all, 0, 15); check(same_scene_limit(film, all, 120) == .85f, "  or with most of it"); }
    for (int i = 0; i < 40; i++) c[i] = c[0];
    check(same_scene(c, have, 40, .85f, NULL, 0, 0, in) == 4 && same_scene(c, have, 40, .85f, NULL, 0, 39, in) == 7, "at both ends of the film");
    check(!scene_colors(px, W, H, W * 4, 318, 0, 330, 40, &c[0]), "a sliver at the edge has no colors"); }
  puts(bad ? "FAILED" : "PASS");
  return bad;
}
