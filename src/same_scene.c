#include "same_scene.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ACROSS 80                // the picture is read as this many squares
#define DOWN   45

// Tried on 256 pictures of two real episodes, sorted into scenes by eye: a picture of another
// scene is let in at 4 of 100 pauses, and 75 of 100 pictures of the same scene are found.
#define LIMIT         .85f       // so alike are the colors of two pictures of one scene
#define LIMIT_LEAST   .80f
#define LIMIT_MOST    .95f
#define DRESS_ALIKE   .75f       // so alike the clothes of one person in both...
#define DRESS_PLACE   .50f       // ...if the places are not too different either
#define BETWEEN       .72f       // enough for a picture with the scene before and after it
#define STEP            4        // pictures that a cut to elsewhere may last

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

int scene_colors(const unsigned char *px, int w, int h, int pitch, int x0, int y0, int x1, int y1, SceneColors *out) {
  float *bin, all = 0;
  int across, down;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > w) x1 = w;
  if (y1 > h) y1 = h;
  if (x1 - x0 < 4 || y1 - y0 < 4 || !(bin = calloc(SCENE_COLORS, sizeof *bin))) return 0;
  across = x1 - x0 < ACROSS ? x1 - x0 : ACROSS; down = y1 - y0 < DOWN ? y1 - y0 : DOWN;
  for (int j = 0; j < down; j++) for (int i = 0; i < across; i++) {
    int xa = x0 + i * (x1 - x0) / across, xb = x0 + (i + 1) * (x1 - x0) / across, ya = y0 + j * (y1 - y0) / down, yb = y0 + (j + 1) * (y1 - y0) / down;
    int sum[3] = { 0, 0, 0 }, n = (xb - xa) * (yb - ya), lo[3];
    float r, g, b, light, at[3], part[3];
    for (int y = ya; y < yb; y++) {
      const unsigned char *p = px + y * pitch + xa * 4;
      for (int x = xa; x < xb; x++, p += 4) { sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; }
    }
    r = (float)sum[0] / n; g = (float)sum[1] / n; b = (float)sum[2] / n; light = (r + g + b) / 3;
    at[0] = sqrtf(light / 255);
    at[1] = clamp01((r - g) / (light + 16) * .8f + .5f);
    at[2] = clamp01(((r + g) / 2 - b) / (light + 16) * .6f + .4f);
    // Shared between the bins it lies between, so that a little more light changes little.
    for (int k = 0; k < 3; k++) { float v = at[k] * SCENE_BINS - .5f; lo[k] = (int)floorf(v); part[k] = v - lo[k]; }
    for (int c = 0; c < 8; c++) {
      float share = 1;
      int where = 0;
      for (int k = 0; k < 3; k++) {
        int up = c >> k & 1, q = lo[k] + up;
        share *= up ? part[k] : 1 - part[k];
        where = where * SCENE_BINS + (q < 0 ? 0 : q >= SCENE_BINS ? SCENE_BINS - 1 : q);
      }
      bin[where] += share; all += share;
    }
  }
  for (int i = 0; i < SCENE_COLORS; i++) out->v[i] = (unsigned char)lrintf(sqrtf(bin[i] / all) * 255);
  free(bin);
  return 1;
}
float scene_colors_alike(const SceneColors *a, const SceneColors *b) {
  int sum = 0;
  for (int i = 0; i < SCENE_COLORS; i++) sum += a->v[i] * b->v[i];
  return sum / (255.0f * 255.0f);
}

static int upward(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return d > 0 ? 1 : d < 0 ? -1 : 0; }
float same_scene_limit(const SceneColors *picture, const unsigned char *known, int n) {
  float s[600], v;
  int m = 0, all = 0;
  // Some hundred pairs from all over the film are enough. From one part of it they are not:
  // the few that are known first come from the same few places.
  for (int gap = 14; gap < n && m < 600; gap += 7) for (int i = gap * 3 % 5; i + gap < n && m < 600; i += 5) {
    all++;
    if (known[i] && known[i + gap]) s[m++] = scene_colors_alike(&picture[i], &picture[i + gap]);
  }
  if (m < 100 || m < all * 4 / 5) return LIMIT;
  qsort(s, (size_t)m, sizeof *s, upward);
  v = s[m * 98 / 100];
  return v < LIMIT_LEAST ? LIMIT_LEAST : v > LIMIT_MOST ? LIMIT_MOST : v;
}

int same_scene(const SceneColors *picture, const unsigned char *known, int n, float limit,
               const SceneDress *dress, int nDress, int here, unsigned char *in) {
  enum { ROOM = SCENE_BACK + SCENE_AHEAD + 1 };
  float alike[ROOM][ROOM];
  unsigned char linked[ROOM][ROOM] = { { 0 } }, got[ROOM] = { 0 };
  int from = here - SCENE_BACK < 0 ? 0 : here - SCENE_BACK, to = here + SCENE_AHEAD >= n ? n - 1 : here + SCENE_AHEAD, m = to - from + 1, count = 0, more = 1, first, last;
  memset(in, 0, (size_t)(n > 0 ? n : 0));
  if (here < 0 || here >= n) return 0;
  for (int i = 0; i < m; i++) for (int j = 0; j < i; j++) {
    alike[i][j] = alike[j][i] = known[from + i] && known[from + j] ? scene_colors_alike(&picture[from + i], &picture[from + j]) : 0;
    linked[i][j] = linked[j][i] = alike[i][j] >= limit;
  }
  for (int a = 0; a < nDress; a++) {
    int i = dress[a].picture - from;
    if (i < 0 || i >= m || !dress[a].dressed || dress[a].group < 0) continue;
    for (int b = 0; b < a; b++) {
      int j = dress[b].picture - from;
      if (j < 0 || j >= m || j == i || !dress[b].dressed || dress[b].group != dress[a].group || linked[i][j] || alike[i][j] < DRESS_PLACE) continue;
      if (scene_colors_alike(&dress[a].clothes, &dress[b].clothes) >= DRESS_ALIKE) linked[i][j] = linked[j][i] = 1;
    }
  }
  got[here - from] = 1;
  while (more) {
    more = 0;
    for (int i = 0; i < m; i++) for (int j = 0; got[i] && j < m; j++)
      if (!got[j] && linked[i][j] && abs(i - j) <= STEP) got[j] = 1, more = 1;
  }
  for (first = 0; !got[first]; first++) { }
  for (last = m - 1; !got[last]; last--) { }
  { unsigned char chain[ROOM];
    memcpy(chain, got, sizeof chain);
    for (int j = first + 1; j < last; j++) for (int i = 0; i < m && !got[j]; i++) if (chain[i] && alike[i][j] >= BETWEEN) got[j] = 1; }
  for (int i = 0; i < m; i++) if (got[i]) in[from + i] = 1, count++;
  return count;
}
