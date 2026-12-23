#include "faces.h"
#include "face_net.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIND_AT 0.6f        // surer than this: a face
#define FIND_MAX 64
#define FACE_SIDE 112       // what the second model looks at

// Among 5,112 pairs of strangers (the 72 portraits in art/elenco, one of each pair as
// small as in a thumbnail) eight were over the 0.363 of the model's makers, and the
// highest was 0.41. The same person in two photos is mostly between 0.5 and 0.9.
#define SURE           0.42f    // one picture is enough
#define LIKELY         0.39f    // it takes two
#define CLEAR          0.05f    // and nobody else may look nearly as much like it

static char dir[512];
static FaceNet *finder, *teller;
static int tried;

void faces_start(const char *dirArt) { snprintf(dir, sizeof dir, "%s", dirArt ? dirArt : ""); }
int faces_ready(void) {
  char f[560];
  if (tried) return finder && teller;
  tried = 1;
  snprintf(f, sizeof f, "%s/faces/find.bin", dir); finder = face_net_open(f);
  snprintf(f, sizeof f, "%s/faces/tell.bin", dir); teller = face_net_open(f);
  printf("[scene] face models: %s\n", finder && teller ? "ready" : "missing"); fflush(stdout);
  return finder && teller;
}

// The picture between its pixels; outside it everything is black.
static float between(const unsigned char *px, int w, int h, int pitch, float x, float y, int c) {
  int x0 = (int)floorf(x), y0 = (int)floorf(y);
  float fx = x - x0, fy = y - y0, sum = 0;
  for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
    int xx = x0 + i, yy = y0 + j;
    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
    sum += px[yy * pitch + xx * 4 + c] * (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
  }
  return sum;
}
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int byScore(const void *a, const void *b) { float d = ((const Face *)b)->score - ((const Face *)a)->score; return d > 0 ? 1 : d < 0 ? -1 : 0; }
static int bySize(const void *a, const void *b) { float d = ((const Face *)b)->h - ((const Face *)a)->h; return d > 0 ? 1 : d < 0 ? -1 : 0; }
static float shared(const Face *a, const Face *b) {
  float w = fminf(a->x + a->w, b->x + b->w) - fmaxf(a->x, b->x), h = fminf(a->y + a->h, b->y + b->h) - fmaxf(a->y, b->y);
  if (w <= 0 || h <= 0) return 0;
  return w * h / (a->w * a->h + b->w * b->h - w * h);
}
static float sigmoid(float v) { return 1 / (1 + expf(-v)); }

int faces_find(const unsigned char *px, int w, int h, int pitch, int zoom, Face *out, int max) {
  int W = (w * zoom + 31) / 32 * 32, H = (h * zoom + 31) / 32 * 32, n = 0, kept = 0;
  Face *all;
  FacePlanes r[12];
  float *in;
  if (!px || w < 16 || h < 16 || zoom < 1 || (long)W * H > 1300 * 1300 || !faces_ready()) return 0;
  in = calloc((size_t)W * H * 3, sizeof(float)); all = malloc(FIND_MAX * sizeof *all);
  if (in && all) {
    for (int c = 0; c < 3; c++) for (int y = 0; y < h * zoom; y++) for (int x = 0; x < w * zoom; x++)      // blue first
      in[((size_t)c * H + y) * W + x] = zoom == 1 ? px[y * pitch + x * 4 + 2 - c]
        : between(px, w, h, pitch, clampf((x + .5f) / zoom - .5f, 0, w - 1), clampf((y + .5f) / zoom - .5f, 0, h - 1), 2 - c);
    if (face_net_run(finder, in, 3, W, H, r, 12) == 12) {
      for (int s = 0; s < 3; s++) {
        const FacePlanes *cls = &r[s * 4], *obj = cls + 1, *box = cls + 2, *kps = cls + 3;
        int step = 8 << s, count = cls->w * cls->h;
        for (int i = 0; i < count && n < FIND_MAX; i++) {
          float score = sqrtf(sigmoid(cls->v[i]) * sigmoid(obj->v[i])), cx, cy, z = (float)step / zoom;
          int col = i % cls->w, row = i / cls->w;
          Face *f = &all[n];
          if (!(score >= FIND_AT)) continue;
          cx = (col + box->v[i]) * z; cy = (row + box->v[count + i]) * z;
          f->w = expf(box->v[count * 2 + i]) * z; f->h = expf(box->v[count * 3 + i]) * z;
          f->x = cx - f->w / 2; f->y = cy - f->h / 2; f->score = score;
          for (int k = 0; k < 10; k++) f->at[k] = ((k & 1 ? row : col) + kps->v[count * k + i]) * z;
          n++;
        }
      }
      for (int i = 0; i < 12; i++) free(r[i].v);
    }
    qsort(all, (size_t)n, sizeof *all, byScore);
    for (int i = 0; i < n; i++) {               // the same face is found by several neighbours
      int twin = 0;
      for (int j = 0; j < kept && !twin; j++) twin = shared(&all[i], &all[j]) > .3f;
      if (!twin) all[kept++] = all[i];
    }
    qsort(all, (size_t)kept, sizeof *all, bySize);
    if (kept > max) kept = max;
    memcpy(out, all, (size_t)kept * sizeof *all);
  }
  free(in); free(all);
  return kept;
}

int faces_describe(const unsigned char *px, int w, int h, int pitch, const Face *f, float out[FACE_NUMBERS]) {
  // Where the eyes, the nose and the mouth sit in the pictures the model learned from.
  static const float HOME[10] = { 38.2946f, 51.6963f, 73.5318f, 51.5014f, 56.0252f, 71.7366f, 41.5493f, 92.3655f, 70.7299f, 92.2041f };
  float mx = 0, my = 0, hx = 0, hy = 0, a = 0, b = 0, size = 0, len = 0, *in;
  FacePlanes r;
  int ok = 0;
  if (!faces_ready()) return 0;
  for (int i = 0; i < 5; i++) { mx += HOME[i * 2] / 5; my += HOME[i * 2 + 1] / 5; hx += f->at[i * 2] / 5; hy += f->at[i * 2 + 1] / 5; }
  // Turn, size and place that bring the picture's five points closest to home, the other
  // way round: for each pixel of the result, where in the picture it comes from.
  for (int i = 0; i < 5; i++) {
    float x = HOME[i * 2] - mx, y = HOME[i * 2 + 1] - my, u = f->at[i * 2] - hx, v = f->at[i * 2 + 1] - hy;
    a += u * x + v * y; b += u * y - v * x; size += u * u + v * v;
  }
  if (size < 1e-3f || a * a + b * b < 1e-6f) return 0;
  a /= size; b /= size;                          // home = [a -b; b a] * picture
  if (!(in = malloc(FACE_SIDE * FACE_SIDE * 3 * sizeof(float)))) return 0;
  { float d = a * a + b * b, ia = a / d, ib = b / d;
    for (int y = 0; y < FACE_SIDE; y++) for (int x = 0; x < FACE_SIDE; x++) {
      float u = x - mx, v = y - my, sx = hx + ia * u + ib * v, sy = hy - ib * u + ia * v;
      for (int c = 0; c < 3; c++) in[(c * FACE_SIDE + y) * FACE_SIDE + x] = (between(px, w, h, pitch, sx, sy, c) - 127.5f) / 128;
    } }
  if (face_net_run(teller, in, 3, FACE_SIDE, FACE_SIDE, &r, 1) == 1) {
    if (r.c * r.w * r.h == FACE_NUMBERS) {
      for (int i = 0; i < FACE_NUMBERS; i++) len += r.v[i] * r.v[i];
      len = sqrtf(len);
      if (len > 1e-6f && isfinite(len)) { for (int i = 0; i < FACE_NUMBERS; i++) out[i] = r.v[i] / len; ok = 1; }
    }
    free(r.v);
  }
  free(in);
  return ok;
}
float faces_alike(const float a[FACE_NUMBERS], const float b[FACE_NUMBERS]) {
  float s = 0;
  for (int i = 0; i < FACE_NUMBERS; i++) s += a[i] * b[i];
  return s;
}

int faces_decide(const float *score, const int *picture, int faces, int people, int *who, int max) {
  int n = 0;
  float top[FACES_PEOPLE] = { 0 };
  int times[FACES_PEOPLE] = { 0 }, first[FACES_PEOPLE], owner[FACES_SEEN];
  if (people > FACES_PEOPLE) return 0;
  if (faces > FACES_SEEN) faces = FACES_SEEN;
  for (int f = 0; f < faces; f++) {
    const float *s = score + f * people;
    int best = -1;
    float second = -1;
    for (int p = 0; p < people; p++) if (best < 0 || s[p] > s[best]) { if (best >= 0) second = s[best]; best = p; } else if (s[p] > second) second = s[p];
    owner[f] = best >= 0 && s[best] >= LIKELY && s[best] - second >= CLEAR ? best : -1;
  }
  // Nobody is in one picture twice: the face most like the person is the person.
  for (int f = 0; f < faces; f++) for (int g = f + 1; g < faces && owner[f] >= 0; g++) {
    if (owner[g] != owner[f] || picture[g] != picture[f]) continue;
    if (score[g * people + owner[g]] > score[f * people + owner[f]]) owner[f] = -1; else owner[g] = -1;
  }
  for (int f = 0; f < faces; f++) {
    int p = owner[f];
    if (p < 0) continue;
    if (!times[p]++ || picture[f] < first[p]) first[p] = picture[f];
    if (score[f * people + p] > top[p]) top[p] = score[f * people + p];
  }
  // The nearest picture first, and in it the surest.
  for (;;) {
    int next = -1;
    for (int p = 0; p < people; p++) {
      if (!times[p] || (top[p] < SURE && times[p] < 2)) continue;
      if (next < 0 || first[p] < first[next] || (first[p] == first[next] && top[p] > top[next])) next = p;
    }
    if (next < 0 || n >= max) return n;
    who[n++] = next; times[next] = 0;
  }
}
