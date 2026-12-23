// The two face models as src/face_net.c runs them, against what the original software
// (OpenCV) says of the same pictures, and who is named and who is not.
#include "faces.h"
#include <SDL2/SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int bad;
static void check(int ok, const char *what) { printf("  %-60s %s\n", what, ok ? "ok" : "FAILED"); if (!ok) bad = 1; }

// Place and size of the face, and its 128 numbers times 300, from OpenCV 5.1 with the
// files that tools/faces/make-model.py names.
static const struct { const char *name; int at[4]; signed char v[FACE_NUMBERS]; } OPENCV[] = {
  { "00_1", { 60, 78, 102, 143 }, {
    35, -16, 17, 1, -8, 2, -49, 10, -13, 50, -29, 1, 3, 24, -13, 15, -17, 30, -34, 22, 22, 24, -19, -38,
    24, -32, 7, -19, -17, -38, 17, -14, -14, -61, 39, 43, -26, 4, -9, 22, -19, -13, -7, 11, 5, -14, 37,
    66, 32, 56, -41, 16, 38, 3, -18, 16, -15, -27, -8, -7, -24, -20, -17, 19, 32, -10, 19, -30, -6, -3,
    76, 1, -21, -14, 28, 20, 20, 34, -16, -14, -14, 0, 35, -5, 26, -11, -5, 1, -28, -30, -10, 25, 18, 6,
    22, -28, 23, 12, 62, -42, 15, 11, -36, 9, -7, 35, 12, 50, 51, -12, 26, 5, -4, -15, 19, 26, 25, -4,
    39, 36, -41, -25, -41, 22, 33, -37, 4, -5 } },
  { "00_3", { 45, 44, 129, 181 }, {
    -6, 36, 23, -37, 18, -35, -28, 45, 48, 1, 20, 44, 26, 45, 28, 28, -48, -12, -20, 18, 30, 52, 36,
    -10, -25, 1, -2, -10, 5, 22, 47, 40, -35, -11, 18, 0, -34, 31, 32, 2, 5, -16, 16, -3, 6, -33, 33,
    -19, 9, 8, 9, -22, 19, 33, -1, 21, -5, -9, -38, 13, -26, -4, -29, -6, 9, -7, -14, 6, -29, -30, 36,
    -15, 0, -28, -1, -42, 17, -33, -7, 24, 29, 11, -28, -30, -20, 17, 13, -24, -1, 57, -45, 21, 41, -15,
    -14, -43, 4, 28, -17, 24, 35, 25, -42, 40, 23, -21, -43, 12, 21, -64, -8, 13, 5, -44, -34, 31, 35,
    -2, -2, -12, -21, -14, -27, -45, 5, -20, -17, 15 } },
};

static SDL_Surface *picture(const char *art, const char *name, int w, int h) {
  char f[600];
  SDL_Surface *s, *c, *o;
  snprintf(f, sizeof f, "%s/elenco/%s.jpg", art, name);
  if (!(s = IMG_Load(f))) { printf("no picture %s\n", f); exit(1); }
  c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0); SDL_FreeSurface(s);
  if (!w) return c;
  // As a thumbnail has it: small, somewhere in a dark picture of 320 x 180.
  o = SDL_CreateRGBSurfaceWithFormat(0, 320, 180, 32, SDL_PIXELFORMAT_ABGR8888);
  SDL_FillRect(o, NULL, SDL_MapRGBA(o->format, 12, 12, 16, 255));
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    int x0 = x * c->w / w, x1 = (x + 1) * c->w / w, y0 = y * c->h / h, y1 = (y + 1) * c->h / h, sum[3] = { 0, 0, 0 }, n = 0;
    unsigned char *to = (unsigned char *)o->pixels + (y + 30) * o->pitch + (x + 120) * 4;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++, n++) for (int k = 0; k < 3; k++) sum[k] += ((unsigned char *)c->pixels)[j * c->pitch + i * 4 + k];
    for (int k = 0; k < 3 && n; k++) to[k] = (unsigned char)(sum[k] / n);
  }
  SDL_FreeSurface(c);
  return o;
}

int main(int argc, char **argv) {
  static float own[2][FACE_NUMBERS];
  const char *art = argc > 1 ? argv[1] : "deploy/app/art";
  char line[90];
  faces_start(art);
  check(faces_ready(), "the two models open");
  if (bad) return 1;
  for (int i = 0; i < 2; i++) {
    SDL_Surface *s = picture(art, OPENCV[i].name, 0, 0);
    Face f[4];
    float them[FACE_NUMBERS], len = 0, v[FACE_NUMBERS];
    int n = faces_find(s->pixels, s->w, s->h, s->pitch, 1, f, 4);
    snprintf(line, sizeof line, "%s: one face, where OpenCV finds it", OPENCV[i].name);
    check(n == 1 && fabsf(f[0].x - OPENCV[i].at[0]) < 6 && fabsf(f[0].y - OPENCV[i].at[1]) < 6 &&
          fabsf(f[0].w - OPENCV[i].at[2]) < 8 && fabsf(f[0].h - OPENCV[i].at[3]) < 8, line);
    if (n != 1) return 1;
    check(faces_describe(s->pixels, s->w, s->h, s->pitch, f, own[i]), "  it has numbers");
    for (int k = 0; k < FACE_NUMBERS; k++) len += (float)OPENCV[i].v[k] * OPENCV[i].v[k];
    for (int k = 0; k < FACE_NUMBERS; k++) them[k] = OPENCV[i].v[k] / sqrtf(len);
    snprintf(line, sizeof line, "  and they are OpenCV's: %.3f", faces_alike(own[i], them));
    check(faces_alike(own[i], them) > .97f, line);
    SDL_FreeSurface(s);
    s = picture(art, OPENCV[i].name, 74, 110);
    n = faces_find(s->pixels, s->w, s->h, s->pitch, 2, f, 4);
    check(n == 1 && f[0].x > 115 && f[0].x + f[0].w < 200 && faces_describe(s->pixels, s->w, s->h, s->pitch, f, v), "  small in a thumbnail it is found");
    if (n != 1) return 1;
    snprintf(line, sizeof line, "  %.0f px tall and still the same person: %.2f", f[0].h, faces_alike(v, own[i]));
    check(faces_alike(v, own[i]) > .55f, line);
    SDL_FreeSurface(s);
  }
  snprintf(line, sizeof line, "the two are not each other: %.2f", faces_alike(own[0], own[1]));
  check(faces_alike(own[0], own[1]) < .3f, line);
  { SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 320, 180, 32, SDL_PIXELFORMAT_ABGR8888);
    Face f[4];
    for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w * 4; x++) ((unsigned char *)s->pixels)[y * s->pitch + x] = (unsigned char)(x * 7 ^ y * 13);
    check(faces_find(s->pixels, s->w, s->h, s->pitch, 2, f, 4) == 0, "nobody in a picture of nothing");
    SDL_FreeSurface(s); }

  { int who[4];
    //                     Ann   Ben   Cy
    const float sure[] = { .71f, .10f, .05f,   .12f, .45f, .02f };
    const int one[] = { 0, 0 }, apart[] = { 1, 0 }, late[] = { 0, 2 };
    const float once[] = { .40f, .1f, 0 }, twice[] = { .40f, .1f, 0,  .39f, .1f, 0 }, close[] = { .52f, .49f, 0 };
    const float both[] = { .60f, .1f, 0,  .80f, .2f, 0 }, low[] = { .36f, 0, 0,  .37f, 0, 0,  .36f, 0, 0 };
    const int three[] = { 0, 1, 2 };
    check(faces_decide(sure, one, 2, 3, who, 4) == 2 && who[0] == 0 && who[1] == 1, "two in one picture, the surest first");
    check(faces_decide(sure, apart, 2, 3, who, 4) == 2 && who[0] == 1 && who[1] == 0, "the nearest picture comes first");
    check(faces_decide(sure, one, 2, 3, who, 1) == 1 && who[0] == 0, "no more than there is room for");
    check(faces_decide(once, one, 1, 3, who, 4) == 0, "a likely face in one picture is nobody");
    check(faces_decide(twice, late, 2, 3, who, 4) == 1 && who[0] == 0, "in two pictures it is somebody");
    check(faces_decide(twice, one, 2, 3, who, 4) == 0, "twice in the same picture does not count");
    check(faces_decide(close, one, 1, 3, who, 4) == 0, "like two people: nobody");
    check(faces_decide(both, one, 2, 3, who, 4) == 1, "nobody is in one picture twice");
    check(faces_decide(low, three, 3, 3, who, 4) == 0, "too little, however often");
    check(faces_decide(sure, one, 0, 3, who, 4) == 0, "no faces, nobody"); }
  puts(bad ? "FAILED" : "PASS");
  return bad;
}
