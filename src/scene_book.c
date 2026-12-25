#include "scene_book.h"
#include "faces.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FACE_LEAST        17     // pixels: below this they look like anybody

struct SceneBook {
  int n, faces, nColors, limitAt;
  int sceneOf, inScene;            // the place the scene in `in` is of, plus one; its pictures
  float limit;
  SceneColors *colors;
  unsigned char *known, *looked, *in;
  SeenFace seen[FACE_GROUPS_SEEN];
  SceneDress dress[FACE_GROUPS_SEEN];
  signed char who[FACE_GROUPS_SEEN];
  short group[FACE_GROUPS_SEEN];
};

SceneBook *scene_book_open(int pictures) {
  SceneBook *b = pictures > 0 && pictures <= SCENE_BOOK_PICTURES ? calloc(1, sizeof *b) : NULL;
  if (!b) return NULL;
  b->n = pictures;
  b->colors = calloc((size_t)pictures, sizeof *b->colors); b->known = calloc((size_t)pictures, 1);
  b->looked = calloc((size_t)pictures, 1); b->in = calloc((size_t)pictures, 1);
  if (!b->colors || !b->known || !b->looked || !b->in) { scene_book_close(b); return NULL; }
  return b;
}
void scene_book_close(SceneBook *b) {
  if (!b) return;
  free(b->colors); free(b->known); free(b->looked); free(b->in); free(b);
}
int scene_book_has_colors(const SceneBook *b, int i) { return i >= 0 && i < b->n && b->known[i]; }
int scene_book_looked(const SceneBook *b, int i) { return i < 0 || i >= b->n || b->looked[i]; }
int scene_book_faces(const SceneBook *b) { return b->faces; }

void scene_book_colors(SceneBook *b, int i, const unsigned char *px, int w, int h, int pitch) {
  if (i < 0 || i >= b->n || b->known[i]) return;
  if (scene_colors(px, w, h, pitch, 0, 0, w, h, &b->colors[i])) { b->known[i] = 1; b->nColors++; }
}

// No room: the faces furthest from picture i go. Only a film with a crowd in it gets here.
static void makeRoom(SceneBook *b, int i) {
  int far = 0, m = 0;
  for (int f = 1; f < b->faces; f++) if (abs(b->seen[f].picture - i) > abs(b->seen[far].picture - i)) far = f;
  far = b->seen[far].picture;
  for (int f = 0; f < b->faces; f++) {
    if (b->seen[f].picture == far) continue;
    b->seen[m] = b->seen[f]; b->dress[m] = b->dress[f]; b->who[m] = b->who[f]; m++;
  }
  b->faces = m;
}

void scene_book_see(int i, const unsigned char *px, int w, int h, int pitch, SceneSeen *out) {
  Face f[SCENE_FACES];
  int n = faces_find(px, w, h, pitch, w < 480 ? 2 : 1, f, SCENE_FACES);
  memset(out, 0, sizeof *out);
  for (int k = 0; k < n; k++) {
    float v[FACE_NUMBERS];
    SeenFace *s = &out->face[out->n];
    SceneDress *d = &out->dress[out->n];
    if (f[k].h < FACE_LEAST || faces_turned_away(&f[k]) || !faces_describe(px, w, h, pitch, &f[k], v)) continue;
    face_code(v, s->v);
    s->picture = (short)i; s->tall = (unsigned char)(f[k].h > 255 ? 255 : f[k].h);
    d->picture = (short)i; d->group = -1; d->dressed = 0;
    { // What is under the chin and as wide as the shoulders, if enough of it is in the picture.
      int x0 = (int)(f[k].x - .45f * f[k].w), x1 = (int)(f[k].x + 1.45f * f[k].w), y0 = (int)(f[k].y + 1.3f * f[k].h), y1 = (int)(f[k].y + 2.5f * f[k].h);
      int wide = (x1 > w ? w : x1) - (x0 < 0 ? 0 : x0), tall = (y1 > h ? h : y1) - y0;
      if (tall >= .5f * f[k].h && wide >= .8f * f[k].w) d->dressed = (unsigned char)scene_colors(px, w, h, pitch, x0, y0, x1, y1, &d->clothes); }
    out->n++;
  }
}
int scene_book_add(SceneBook *b, int i, const SceneSeen *seen) {
  if (i < 0 || i >= b->n || b->looked[i]) return 0;
  b->looked[i] = 1;
  for (int k = 0; k < seen->n; k++) {
    if (b->faces == FACE_GROUPS_SEEN) makeRoom(b, i);
    b->seen[b->faces] = seen->face[k]; b->dress[b->faces] = seen->dress[k];
    b->who[b->faces++] = -1;
  }
  return seen->n;
}
int scene_book_look(SceneBook *b, int i, const unsigned char *px, int w, int h, int pitch) {
  SceneSeen seen;
  if (scene_book_looked(b, i)) return 0;
  scene_book_see(i, px, w, h, pitch, &seen);
  return scene_book_add(b, i, &seen);
}

void scene_book_name(SceneBook *b, const FaceKnown *known, int nKnown, int people) {
  if (!face_groups_name(b->seen, b->faces, known, nKnown, people, b->who, b->group)) return;
  for (int f = 0; f < b->faces; f++) b->dress[f].group = b->group[f];
}

int scene_book_who(SceneBook *b, int here, int fresh, int *who, int max, int *pictures) {
  int n = 0;
  if (fresh || b->sceneOf != here + 1) {
    if (b->limitAt != b->nColors) { b->limit = same_scene_limit(b->colors, b->known, b->n); b->limitAt = b->nColors; }
    b->inScene = same_scene(b->colors, b->known, b->n, b->limit, b->dress, b->faces, here, b->in);
    b->sceneOf = here + 1;
  }
  if (pictures) *pictures = b->inScene;
  for (int away = 0; away <= SCENE_BACK; away++) for (int side = 0; side < 2 && n < max; side++) {
    int i = side ? here + away : here - away;          // the one before first: it has been seen
    if ((side && !away) || i < 0 || i >= b->n || !b->in[i]) continue;
    for (int f = 0; f < b->faces && n < max; f++) {    // they were put in largest first
      int twice = 0;
      if (b->seen[f].picture != i || b->who[f] < 0) continue;
      for (int k = 0; k < n && !twice; k++) twice = who[k] == b->who[f];
      if (!twice) who[n++] = b->who[f];
    }
  }
  return n;
}
int scene_book_remember(const SceneBook *b, const FaceKnown *known, int nKnown, int people, int p, FaceCode out) {
  return face_groups_look(b->seen, b->faces, b->who, known, nKnown, people, p, out);
}

// --- as text ----------------------------------------------------------------------
// Two digits a byte. Most of a picture's thousand colors are not in it at all: "z" and two
// digits stand for so many zeros.

static const char DIGIT[] = "0123456789abcdef";
static char *putByte(char *p, int v) { *p++ = DIGIT[v >> 4 & 15]; *p++ = DIGIT[v & 15]; return p; }
static char *putBytes(char *p, const unsigned char *v, int n) {
  for (int i = 0; i < n; ) {
    int run = 0;
    while (i + run < n && run < 255 && !v[i + run]) run++;
    if (run > 1) { *p++ = 'z'; p = putByte(p, run); i += run; } else p = putByte(p, v[i++]);
  }
  return p;
}
static int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int getByte(const char **p) {
  int hi = digit(**p), lo = hi < 0 ? -1 : digit((*p)[1]);
  if (lo < 0) return -1;
  *p += 2;
  return hi * 16 + lo;
}
static int getBytes(const char **p, unsigned char *v, int n) {
  for (int i = 0; i < n; ) {
    int zeros = **p == 'z', b;
    if (zeros) ++*p;
    if ((b = getByte(p)) < 0 || (zeros && i + b > n)) return 0;
    if (zeros) { memset(v + i, 0, (size_t)b); i += b; } else v[i++] = (unsigned char)b;
  }
  return 1;
}
static int getLine(const char **p) { if (**p != '\n') return 0; ++*p; return 1; }

char *scene_book_text(const SceneBook *b) {
  size_t most = 64 + (size_t)b->n + (size_t)b->nColors * (SCENE_COLORS * 2 + 1) + (size_t)b->faces * (FACE_NUMBERS * 2 + SCENE_COLORS * 2 + 16);
  char *all = malloc(most), *p = all;
  if (!all) return NULL;
  p += sprintf(p, "%d %d\n", b->n, b->faces);
  for (int i = 0; i < b->n; i++) *p++ = (char)('0' + (b->known[i] != 0) + 2 * (b->looked[i] != 0));
  *p++ = '\n';
  for (int i = 0; i < b->n; i++) if (b->known[i]) { p = putBytes(p, b->colors[i].v, SCENE_COLORS); *p++ = '\n'; }
  for (int f = 0; f < b->faces; f++) {
    p = putByte(putByte(p, b->seen[f].picture >> 8), b->seen[f].picture & 255);
    p = putByte(putByte(p, b->seen[f].tall), b->dress[f].dressed != 0);
    p = putBytes(p, (const unsigned char *)b->seen[f].v, FACE_NUMBERS);
    if (b->dress[f].dressed) p = putBytes(p, b->dress[f].clothes.v, SCENE_COLORS);
    *p++ = '\n';
  }
  *p = 0;
  return all;
}

SceneBook *scene_book_read(const char *text, int pictures) {
  int n, faces, skip = 0, ok;
  SceneBook *b;
  if (!text || sscanf(text, "%d %d%n", &n, &faces, &skip) != 2 || n != pictures || faces < 0 || faces > FACE_GROUPS_SEEN || !(b = scene_book_open(n))) return NULL;
  text += skip;
  ok = getLine(&text);
  for (int i = 0; i < n && ok; i++) {
    int v = *text - '0';
    if ((ok = v >= 0 && v <= 3)) { b->known[i] = v & 1; b->looked[i] = v >> 1 & 1; b->nColors += v & 1; text++; }
  }
  ok = ok && getLine(&text);
  for (int i = 0; i < n && ok; i++) if (b->known[i]) ok = getBytes(&text, b->colors[i].v, SCENE_COLORS) && getLine(&text);
  for (int f = 0; f < faces && ok; f++) {
    int head[4];
    for (int k = 0; k < 4; k++) if ((head[k] = getByte(&text)) < 0) { ok = 0; break; }
    if (!ok || !(ok = head[0] * 256 + head[1] < n && head[3] <= 1)) break;
    b->seen[f].picture = b->dress[f].picture = (short)(head[0] * 256 + head[1]);
    b->seen[f].tall = (unsigned char)head[2]; b->dress[f].dressed = (unsigned char)head[3];
    b->dress[f].group = -1; b->who[f] = -1;
    ok = getBytes(&text, (unsigned char *)b->seen[f].v, FACE_NUMBERS) && (!head[3] || getBytes(&text, b->dress[f].clothes.v, SCENE_COLORS)) && getLine(&text);
  }
  if (!ok) { scene_book_close(b); return NULL; }
  b->faces = faces;
  return b;
}
