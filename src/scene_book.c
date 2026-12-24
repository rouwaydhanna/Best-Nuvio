#include "scene_book.h"
#include "faces.h"
#include <stdlib.h>
#include <string.h>

#define FACE_LEAST        17     // pixels: below this they look like anybody
#define FACES_PER_PICTURE  8     // the largest

struct SceneBook {
  int n, faces, nColors, limitAt;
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

int scene_book_look(SceneBook *b, int i, const unsigned char *px, int w, int h, int pitch) {
  Face f[FACES_PER_PICTURE];
  int n, kept = 0;
  if (i < 0 || i >= b->n || b->looked[i]) return 0;
  b->looked[i] = 1;
  n = faces_find(px, w, h, pitch, w < 480 ? 2 : 1, f, FACES_PER_PICTURE);
  for (int k = 0; k < n; k++) {
    float v[FACE_NUMBERS];
    SceneDress *d;
    if (f[k].h < FACE_LEAST || faces_turned_away(&f[k]) || !faces_describe(px, w, h, pitch, &f[k], v)) continue;
    if (b->faces == FACE_GROUPS_SEEN) makeRoom(b, i);
    d = &b->dress[b->faces];
    face_code(v, b->seen[b->faces].v);
    b->seen[b->faces].picture = (short)i; b->seen[b->faces].tall = (unsigned char)(f[k].h > 255 ? 255 : f[k].h);
    b->who[b->faces] = -1;
    d->picture = (short)i; d->group = -1; d->dressed = 0;
    { // What is under the chin and as wide as the shoulders, if enough of it is in the picture.
      int x0 = (int)(f[k].x - .45f * f[k].w), x1 = (int)(f[k].x + 1.45f * f[k].w), y0 = (int)(f[k].y + 1.3f * f[k].h), y1 = (int)(f[k].y + 2.5f * f[k].h);
      int wide = (x1 > w ? w : x1) - (x0 < 0 ? 0 : x0), tall = (y1 > h ? h : y1) - y0;
      if (tall >= .5f * f[k].h && wide >= .8f * f[k].w) d->dressed = (unsigned char)scene_colors(px, w, h, pitch, x0, y0, x1, y1, &d->clothes); }
    b->faces++; kept++;
  }
  return kept;
}

void scene_book_name(SceneBook *b, const FaceKnown *known, int nKnown, int people) {
  if (!face_groups_name(b->seen, b->faces, known, nKnown, people, b->who, b->group)) return;
  for (int f = 0; f < b->faces; f++) b->dress[f].group = b->group[f];
}

int scene_book_who(SceneBook *b, int here, int *who, int max, int *pictures) {
  int n = 0, m;
  if (b->limitAt != b->nColors) { b->limit = same_scene_limit(b->colors, b->known, b->n); b->limitAt = b->nColors; }
  m = same_scene(b->colors, b->known, b->n, b->limit, b->dress, b->faces, here, b->in);
  if (pictures) *pictures = m;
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
