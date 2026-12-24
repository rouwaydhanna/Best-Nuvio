#include "faces.h"
#include "face_net.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIND_AT 0.6f        // surer than this: a face
#define FIND_MAX 64
#define FACE_SIDE 112       // what the second model looks at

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

// The picture as the first model wants it, blue first, `zoom` times as large. The same as
// asking between() for each number, row by row.
static int enlarge(const unsigned char *px, int w, int h, int pitch, int zoom, float *in, int W, int H) {
  int wide = w * zoom, *from = malloc((size_t)wide * sizeof *from);
  float *part = malloc((size_t)wide * sizeof *part), *row = malloc((size_t)wide * 6 * sizeof *row);
  int ok = from && part && row, have[2] = { -1, -1 };
  if (ok) {
    for (int x = 0; x < wide; x++) {
      float at = clampf((x + .5f) / zoom - .5f, 0, w - 1);
      from[x] = (int)at < w - 1 ? (int)at : w > 1 ? w - 2 : 0; part[x] = at - from[x];
    }
    for (int y = 0; y < h * zoom; y++) {
      float at = clampf((y + .5f) / zoom - .5f, 0, h - 1), low;
      int y0 = (int)at < h - 1 ? (int)at : h - 2;
      low = at - y0;
      for (int i = 0; i < 2; i++) {                 // two rows of the picture, each made wide once
        int own = (y0 + i) & 1;
        const unsigned char *p = px + (y0 + i) * pitch;
        if (have[own] == y0 + i) continue;
        have[own] = y0 + i;
        for (int c = 0; c < 3; c++) { float *r = row + (own * 3 + c) * wide; for (int x = 0; x < wide; x++) { const unsigned char *q = p + from[x] * 4 + 2 - c; r[x] = q[0] + (q[4] - q[0]) * part[x]; } }
      }
      for (int c = 0; c < 3; c++) {
        const float *a = row + ((y0 & 1) * 3 + c) * wide, *b = row + (((y0 + 1) & 1) * 3 + c) * wide;
        float *to = in + ((size_t)c * H + y) * W;
        for (int x = 0; x < wide; x++) to[x] = a[x] + (b[x] - a[x]) * low;
      }
    }
  }
  free(from); free(part); free(row);
  return ok;
}

int faces_find(const unsigned char *px, int w, int h, int pitch, int zoom, Face *out, int max) {
  int W = (w * zoom + 31) / 32 * 32, H = (h * zoom + 31) / 32 * 32, n = 0, kept = 0;
  Face *all;
  FacePlanes r[12];
  float *in;
  if (!px || w < 16 || h < 16 || zoom < 1 || (long)W * H > 1300 * 1300 || !faces_ready()) return 0;
  in = calloc((size_t)W * H * 3, sizeof(float)); all = malloc(FIND_MAX * sizeof *all);
  if (in && all && enlarge(px, w, h, pitch, zoom, in, W, H)) {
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
int faces_describe_small(const unsigned char *px, int w, int h, int pitch, const Face *f, float out[FACE_NUMBERS]) {
  float less = f->h > 0 ? FACE_TINY / f->h : 1;
  int W = (int)(w * less + .5f), H = (int)(h * less + .5f), ok;
  unsigned char *small;
  Face g = *f;
  if (less >= 1) return faces_describe(px, w, h, pitch, f, out);
  if (W < 8 || H < 8 || !(small = malloc((size_t)W * H * 4))) return 0;
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    int x0 = x * w / W, x1 = (x + 1) * w / W, y0 = y * h / H, y1 = (y + 1) * h / H, sum[4] = { 0, 0, 0, 0 };
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) for (int c = 0; c < 4; c++) sum[c] += px[j * pitch + i * 4 + c];
    for (int c = 0; c < 4; c++) small[(y * W + x) * 4 + c] = (unsigned char)(sum[c] / ((x1 - x0) * (y1 - y0)));
  }
  for (int i = 0; i < 10; i++) g.at[i] = f->at[i] * (i & 1 ? (float)H / h : (float)W / w);
  ok = faces_describe(small, W, H, W * 4, &g, out);
  free(small);
  return ok;
}
float faces_alike(const float a[FACE_NUMBERS], const float b[FACE_NUMBERS]) {
  float s = 0;
  for (int i = 0; i < FACE_NUMBERS; i++) s += a[i] * b[i];
  return s;
}

// Tried on 414 faces in the previews of two real episodes: the heads from behind and the
// profiles that ended up together with other people's have their eyes this close to each
// other and were hardly found; a good profile the finder is still sure of.
int faces_turned_away(const Face *f) {
  float eyes = hypotf(f->at[0] - f->at[2], f->at[1] - f->at[3]);
  return eyes < .13f * f->h && f->score < .85f;
}
