#include "face_net.h"
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// Four numbers at a time. GCC turns plain vector arithmetic on floats into single steps for
// ARMv7 (its vector unit rounds the tiniest numbers to zero), so there it is spelled out.
#if defined(__arm__)
#pragma GCC target("fpu=neon")
#include <arm_neon.h>
typedef float32x4_t V4;
#define V4_LOAD(p)      vld1q_f32(p)
#define V4_STORE(p, v)  vst1q_f32(p, v)
#define V4_ALL(x)       vdupq_n_f32(x)
#define V4_MORE(a, b, c) vmlaq_f32(a, b, c)
#else
typedef float V4 __attribute__((vector_size(16)));
static inline V4 V4_LOAD(const float *p) { V4 v; memcpy(&v, p, sizeof v); return v; }
static inline void V4_STORE(float *p, V4 v) { memcpy(p, &v, sizeof v); }
#define V4_ALL(x)       ((V4){ x, x, x, x })
#define V4_MORE(a, b, c) ((a) + (b) * (c))
#endif

enum { CONV, DEPTH, POOL, TWICE, ADD, SCALE, FULL };   // as in tools/faces/make-model.py
enum { NONE, RELU, PRELU };
#define MAX_THINGS 160
typedef struct {
  int32_t kind, a, b, out, cin, cout, k, stride, act;
  int32_t w, scale, bias, slope;                       // where in the weights, -1 = none
} Step;
struct FaceNet { unsigned char *file; size_t size; const unsigned char *weights; const Step *step; const int32_t *outs; int nSteps, nOuts; };

static const void *at(const FaceNet *n, int32_t where) { return where < 0 ? NULL : n->weights + where; }

// Every number of the file that is used as a place or a size is looked at once, here.
static int sound(const FaceNet *n) {
  size_t room = n->size - (size_t)(n->weights - n->file);
  for (int i = 0; i < n->nOuts; i++) if (n->outs[i] < 0 || n->outs[i] >= MAX_THINGS) return 0;
  for (int i = 0; i < n->nSteps; i++) {
    const Step *s = &n->step[i];
    size_t w = 0, one = s->scale >= 0 ? 1 : 4;
    if (s->a < 0 || s->a >= MAX_THINGS || s->out <= 0 || s->out >= MAX_THINGS || s->b >= MAX_THINGS || (s->kind == ADD && s->b < 0)) return 0;
    if (s->kind == POOL || s->kind == TWICE || s->kind == ADD) continue;
    if (s->kind < 0 || s->kind > FULL || s->cin < 1 || s->cin > 65536 || s->cout < 1 || s->cout > 4096 || s->bias < 0 || (s->act == PRELU && s->slope < 0)) return 0;
    if ((s->k != 1 && s->k != 3) || (s->stride != 1 && s->stride != 2)) return 0;
    if (s->kind == DEPTH && (s->k != 3 || s->cin != s->cout)) return 0;
    if (s->kind == FULL && s->scale < 0) return 0;
    if (s->kind == CONV && (s->k == 1) != (s->scale >= 0)) return 0;
    if (s->kind == CONV) w = (size_t)s->cin * s->cout * s->k * s->k;
    else if (s->kind == FULL) w = (size_t)s->cin * s->cout;
    else w = (size_t)s->cout * (s->kind == DEPTH ? 9 : 1);
    if (s->w < 0 || (size_t)s->w + w * one > room || (size_t)s->bias + s->cout * 4u > room) return 0;
    if (s->scale >= 0 && (size_t)s->scale + s->cout * 4u > room) return 0;
    if (s->act == PRELU && (size_t)s->slope + s->cout * 4u > room) return 0;
  }
  return 1;
}

FaceNet *face_net_open(const char *file) {
  int fd = open(file, O_RDONLY);
  struct stat st;
  FaceNet *n = NULL;
  void *m = MAP_FAILED;
  if (fd < 0) return NULL;
  if (!fstat(fd, &st) && st.st_size > 64) m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (m == MAP_FAILED) return NULL;
  if ((n = calloc(1, sizeof *n))) {
    const int32_t *head = m;
    size_t h = 0;
    n->file = m; n->size = (size_t)st.st_size;
    n->nSteps = head[1]; n->nOuts = head[2];
    if (!memcmp(m, "RFN1", 4) && n->nSteps > 0 && n->nSteps < 200 && n->nOuts > 0 && n->nOuts < 32) {
      n->outs = head + 3; n->step = (const Step *)(head + 3 + n->nOuts);
      h = 12 + 4u * n->nOuts + sizeof(Step) * n->nSteps;
      h += (16 - (h + 4) % 16) % 16;
    }
    if (h && h + 4 < n->size && (size_t)*(const int32_t *)(n->file + h) == h + 4) {
      n->weights = n->file + h + 4;
      if (sound(n)) return n;
    }
  }
  munmap(m, (size_t)st.st_size); free(n);
  return NULL;
}
void face_net_close(FaceNet *n) { if (n) { munmap(n->file, n->size); free(n); } }

// Right after the sums, while they are still in the processor.
static inline float slopeOf(const FaceNet *n, const Step *s, int c) { return s->act == PRELU ? ((const float *)at(n, s->slope))[c] : 0; }
static void activate(const Step *s, float k, float *v, int count) {
  int i = 0;
  if (s->act == NONE) return;
#if defined(__arm__)
  for (; i + 4 <= count; i += 4) {
    float32x4_t x = vld1q_f32(v + i);
    vst1q_f32(v + i, vbslq_f32(vcgtq_f32(x, vdupq_n_f32(0)), x, vmulq_n_f32(x, k)));
  }
#endif
  for (; i < count; i++) v[i] = v[i] > 0 ? v[i] : v[i] * k;
}

// WHERE THE TIME GOES. Four outputs for eight places at once: `in` has the inputs of those
// eight places side by side, `w` the weights of the four outputs, turn by turn.
static void fourByEight(const float *in, const float *w, int cin, const float *bias, float *o[4]) {
  V4 r[8];
  for (int k = 0; k < 4; k++) r[k * 2] = r[k * 2 + 1] = V4_ALL(bias[k]);
  for (int i = 0; i < cin; i++, in += 8, w += 4) {
    V4 a = V4_LOAD(in), b = V4_LOAD(in + 4);
#if defined(__arm__)
    float32x2_t lo = vld1_f32(w), hi = vld1_f32(w + 2);
    r[0] = vmlaq_lane_f32(r[0], a, lo, 0); r[1] = vmlaq_lane_f32(r[1], b, lo, 0);
    r[2] = vmlaq_lane_f32(r[2], a, lo, 1); r[3] = vmlaq_lane_f32(r[3], b, lo, 1);
    r[4] = vmlaq_lane_f32(r[4], a, hi, 0); r[5] = vmlaq_lane_f32(r[5], b, hi, 0);
    r[6] = vmlaq_lane_f32(r[6], a, hi, 1); r[7] = vmlaq_lane_f32(r[7], b, hi, 1);
#else
    for (int k = 0; k < 4; k++) { V4 x = V4_ALL(w[k]); r[k * 2] += a * x; r[k * 2 + 1] += b * x; }
#endif
  }
  for (int k = 0; k < 4; k++) { V4_STORE(o[k], r[k * 2]); V4_STORE(o[k] + 4, r[k * 2 + 1]); }
}

// The inputs of eight places side by side, from planes of w x h. For a 3x3 layer the nine
// neighbours of a place count as nine inputs each; outside the picture there is nothing.
typedef struct { const float *in; int cin, k, stride, w, h, ow, count; } Source;
static void pack(const Source *s, int b, float *p) {
  int many = s->count - b * 8 < 8 ? s->count - b * 8 : 8;
  if (many < 8 || s->k == 3) memset(p, 0, (size_t)s->cin * s->k * s->k * 8 * sizeof(float));
  if (s->k == 1) { for (int i = 0; i < s->cin; i++, p += 8) memcpy(p, s->in + (size_t)i * s->count + b * 8, (size_t)many * sizeof(float)); return; }
  for (int j = 0; j < many; j++) {
    int x = (b * 8 + j) % s->ow * s->stride, y = (b * 8 + j) / s->ow * s->stride;
    for (int c = 0; c < s->cin; c++) {
      const float *plane = s->in + (size_t)c * s->w * s->h;
      for (int k = 0; k < 9; k++) {
        int fx = x + k % 3 - 1, fy = y + k / 3 - 1;
        if (fx >= 0 && fy >= 0 && fx < s->w && fy < s->h) p[(c * 9 + k) * 8 + j] = plane[fy * s->w + fx];
      }
    }
  }
}

// Each output is a weighted sum of all inputs of the same place. What the TV waits for is
// its memory, not the sums: so a layer goes through the picture once, in chunks that stay
// in the processor, unless its weights are the larger part (the last layers of the second
// model); then four outputs go through all places at a time.
#define NEAR (96 * 1024)         // bytes that stay close at hand
static int mix(const FaceNet *n, const Step *s, const Source *src, float *out) {
  const float *bias = at(n, s->bias), *scale = at(n, s->scale), *fw = scale ? NULL : at(n, s->w);
  const int8_t *bw = scale ? at(n, s->w) : NULL;
  int cin = src->cin * src->k * src->k, count = src->count, blocks = (count + 7) / 8, fours = (s->cout + 3) / 4;
  size_t place = (size_t)cin * 8 * sizeof(float), sliver = (size_t)cin * 4 * sizeof(float);
  int once = sliver * fours <= NEAR * 2u;
  int chunk = !once ? blocks : place * blocks <= NEAR ? blocks : (int)(NEAR / place) > 0 ? (int)(NEAR / place) : 1;
  float *packed = malloc(place * chunk), *w = malloc(sliver * (once ? fours : 1));
  if (!packed || !w) { free(packed); free(w); return 0; }
  for (int from = 0; from < blocks; from += chunk) {
    int to = from + chunk < blocks ? from + chunk : blocks;
    for (int b = from; b < to; b++) pack(src, b, packed + (size_t)(b - from) * cin * 8);
    for (int o = 0; o < s->cout; o += 4) {
      float four[4] = { 0, 0, 0, 0 }, spare[8], *v = once ? w + (size_t)o * cin : w;
      for (int k = 0; k < 4 && o + k < s->cout; k++) four[k] = bias[o + k];
      for (int k = 0; k < 4 && (!once || !from); k++) {
        if (o + k >= s->cout) { for (int i = 0; i < cin; i++) v[i * 4 + k] = 0; continue; }
        if (bw) { const int8_t *x = bw + (size_t)(o + k) * cin; float by = scale[o + k]; for (int i = 0; i < cin; i++) v[i * 4 + k] = x[i] * by; }
        else { const float *x = fw + (size_t)(o + k) * cin; for (int i = 0; i < cin; i++) v[i * 4 + k] = x[i]; }
      }
      for (int b = from; b < to; b++) {
        float edge[4][8], *put[4];
        int many = count - b * 8 < 8 ? count - b * 8 : 8;
        for (int k = 0; k < 4; k++) put[k] = o + k >= s->cout ? spare : many < 8 ? edge[k] : out + (size_t)(o + k) * count + b * 8;
        fourByEight(packed + (size_t)(b - from) * cin * 8, v, cin, four, put);
        if (many < 8) for (int k = 0; k < 4 && o + k < s->cout; k++) memcpy(out + (size_t)(o + k) * count + b * 8, edge[k], (size_t)many * sizeof(float));
      }
      for (int k = 0; k < 4 && o + k < s->cout; k++) activate(s, slopeOf(n, s, o + k), out + (size_t)(o + k) * count + from * 8, (to * 8 < count ? to * 8 : count) - from * 8);
    }
  }
  free(packed); free(w);
  return 1;
}

static inline float three(const float *const r[3], int c, int w, const float *k, float sum) {
  for (int i = 0; i < 3; i++) {
    if (c > 0) sum += r[i][c - 1] * k[i * 3];
    sum += r[i][c] * k[i * 3 + 1];
    if (c + 1 < w) sum += r[i][c + 1] * k[i * 3 + 2];
  }
  return sum;
}
static void depth(const Step *s, float slope, const float *in, int w, int h, const float *k, float bias, float *out, int ow, int oh, const float *zero) {
  int stride = s->stride;
  for (int y = 0; y < oh; y++, out += ow) {
    int fy = y * stride, x = 0;
    const float *const r[3] = { fy > 0 ? in + (fy - 1) * w : zero, in + fy * w, fy + 1 < h ? in + (fy + 1) * w : zero };
    out[x++] = three(r, 0, w, k, bias);
    if (stride == 1)
      for (; x + 4 < w; x += 4) {
        V4 v = V4_ALL(bias);
        for (int i = 0; i < 3; i++) {
          v = V4_MORE(v, V4_LOAD(r[i] + x - 1), V4_ALL(k[i * 3]));
          v = V4_MORE(v, V4_LOAD(r[i] + x), V4_ALL(k[i * 3 + 1]));
          v = V4_MORE(v, V4_LOAD(r[i] + x + 1), V4_ALL(k[i * 3 + 2]));
        }
        V4_STORE(out + x, v);
      }
    for (; x < ow; x++) out[x] = three(r, x * stride, w, k, bias);
    activate(s, slope, out, ow);
  }
}

static float dot(const float *a, const int8_t *b, int n) {
  float sum = 0;
  int i = 0;
#if defined(__arm__)
  float32x4_t s0 = vdupq_n_f32(0), s1 = s0;
  float32x2_t two;
  for (; i + 8 <= n; i += 8) {
    int16x8_t w = vmovl_s8(vld1_s8(b + i));
    s0 = vmlaq_f32(s0, vld1q_f32(a + i), vcvtq_f32_s32(vmovl_s16(vget_low_s16(w))));
    s1 = vmlaq_f32(s1, vld1q_f32(a + i + 4), vcvtq_f32_s32(vmovl_s16(vget_high_s16(w))));
  }
  s0 = vaddq_f32(s0, s1); two = vadd_f32(vget_low_f32(s0), vget_high_f32(s0));
  sum = vget_lane_f32(vpadd_f32(two, two), 0);
#endif
  for (; i < n; i++) sum += a[i] * b[i];
  return sum;
}

static int one(const FaceNet *n, const Step *s, const FacePlanes *a, const FacePlanes *b, FacePlanes *o) {
  int count, ok = 1;
  *o = (FacePlanes){ .c = s->cout, .w = a->w, .h = a->h };
  if (s->kind == POOL) *o = (FacePlanes){ .c = a->c, .w = a->w / 2, .h = a->h / 2 };
  else if (s->kind == TWICE) *o = (FacePlanes){ .c = a->c, .w = a->w * 2, .h = a->h * 2 };
  else if (s->kind == ADD) { o->c = a->c; if (!b->v || b->c != a->c || b->w != a->w || b->h != a->h) return 0; }
  else if (s->kind == FULL) { o->w = o->h = 1; if (a->c * a->w * a->h != s->cin) return 0; }
  else { if (a->c != s->cin) return 0; o->w = (a->w + s->stride - 1) / s->stride; o->h = (a->h + s->stride - 1) / s->stride; }
  count = o->w * o->h;
  if (count < 1 || !(o->v = malloc((size_t)o->c * count * sizeof(float)))) return 0;
  switch (s->kind) {
    case CONV: {
      Source src = { a->v, s->cin, s->k, s->stride, a->w, a->h, o->w, count };
      ok = mix(n, s, &src, o->v);
      break;
    }
    case DEPTH: {
      const float *k = at(n, s->w), *bias = at(n, s->bias);
      float *zero = calloc((size_t)a->w, sizeof(float));
      ok = zero != NULL;
      for (int c = 0; ok && c < s->cout; c++) depth(s, slopeOf(n, s, c), a->v + (size_t)c * a->w * a->h, a->w, a->h, k + c * 9, bias[c], o->v + (size_t)c * count, o->w, o->h, zero);
      free(zero);
      break;
    }
    case POOL:
      for (int c = 0; c < o->c; c++) for (int y = 0; y < o->h; y++) for (int x = 0; x < o->w; x++) {
        const float *p = a->v + ((size_t)c * a->h + y * 2) * a->w + x * 2, *q = p + a->w;
        float m = p[0] > p[1] ? p[0] : p[1], l = q[0] > q[1] ? q[0] : q[1];
        o->v[(size_t)c * count + y * o->w + x] = m > l ? m : l;
      }
      break;
    case TWICE:
      for (int c = 0; c < o->c; c++) for (int y = 0; y < o->h; y++) for (int x = 0; x < o->w; x++)
        o->v[(size_t)c * count + y * o->w + x] = a->v[((size_t)c * a->h + y / 2) * a->w + x / 2];
      break;
    case ADD: for (int i = 0; i < o->c * count; i++) o->v[i] = a->v[i] + b->v[i]; break;
    case SCALE: {
      const float *k = at(n, s->w), *bias = at(n, s->bias);
      for (int c = 0; c < o->c; c++) for (int i = 0; i < count; i++) o->v[(size_t)c * count + i] = a->v[(size_t)c * count + i] * k[c] + bias[c];
      break;
    }
    case FULL: {
      const int8_t *w = at(n, s->w);
      const float *scale = at(n, s->scale), *bias = at(n, s->bias);
      for (int c = 0; c < s->cout; c++) {
        o->v[c] = dot(a->v, w + (size_t)c * s->cin, s->cin) * scale[c] + bias[c];
        activate(s, slopeOf(n, s, c), o->v + c, 1);
      }
      break;
    }
  }
  if (!ok) { free(o->v); o->v = NULL; }
  return ok;
}

int face_net_run(const FaceNet *n, const float *in, int c, int w, int h, FacePlanes *out, int max) {
  FacePlanes thing[MAX_THINGS];
  int last[MAX_THINGS], ok = 1, given = 0;
  if (!n || n->nOuts > max || c < 1 || w < 1 || h < 1) return 0;
  memset(thing, 0, sizeof thing); memset(last, -1, sizeof last);
  for (int i = 0; i < n->nSteps; i++) { last[n->step[i].a] = i; if (n->step[i].b >= 0) last[n->step[i].b] = i; }
  for (int i = 0; i < n->nOuts; i++) last[n->outs[i]] = n->nSteps;
  thing[0] = (FacePlanes){ .c = c, .w = w, .h = h, .v = (float *)in };   // only read
  for (int i = 0; ok && i < n->nSteps; i++) {
    const Step *s = &n->step[i];
    static const FacePlanes nothing;
    ok = thing[s->a].v && !thing[s->out].v && one(n, s, &thing[s->a], s->b >= 0 ? &thing[s->b] : &nothing, &thing[s->out]);
    if (s->a && last[s->a] == i) { free(thing[s->a].v); thing[s->a].v = NULL; }
    if (s->b > 0 && s->b != s->a && last[s->b] == i) { free(thing[s->b].v); thing[s->b].v = NULL; }
  }
  for (int i = 0; ok && i < n->nOuts; i++) if (!thing[n->outs[i]].v || !n->outs[i]) ok = 0;
  if (ok) for (; given < n->nOuts; given++) { out[given] = thing[n->outs[given]]; thing[n->outs[given]].v = NULL; }
  for (int i = 1; i < MAX_THINGS; i++) free(thing[i].v);
  return ok ? n->nOuts : 0;
}
