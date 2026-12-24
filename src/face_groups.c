#include "face_groups.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PER_ONE 400.0f           // a number of 0.3175 fills the byte; the largest seen is 0.26

void face_code(const float v[FACE_NUMBERS], FaceCode out) {
  for (int i = 0; i < FACE_NUMBERS; i++) {
    float x = v[i] * PER_ONE;
    out[i] = (signed char)(x > 127 ? 127 : x < -127 ? -127 : lrintf(x));
  }
}
float face_codes_alike(const FaceCode a, const FaceCode b) {
  int sum = 0;
  for (int i = 0; i < FACE_NUMBERS; i++) sum += a[i] * b[i];
  return sum / (PER_ONE * PER_ONE);
}

// HOW SURE IS SURE. Tried on 150 made-up episodes: faces of 100 people turned, lit and shrunk
// to what Seekr's previews have, set so that the rule of 2.1.7 found as few of them as it did
// on Roro's TV (a third). `like` is how much the group is like the person, `clear` how much
// more than like anybody else.
static const struct { int faces; float like, clear; } SURE[] = {
  { 1, .56f, .18f }, { 2, .48f, .14f }, { 3, .46f, .12f }, { 5, .42f, .11f }, { 9, .38f, .08f } };
#define TOGETHER    .40f         // two groups this much alike on average are one person
#define LOOK_LESS   .10f         // faces of previews are all a little alike: a look counts for less
#define ONE_PHOTO   .03f         // so does a person with a single photo
#define ALONE       3            // a group this small may still join a named one...
#define JOINS       .46f         // ...when it is like it this much
#define JOINS_CLEAR .12f
#define JOINS_PHOTO .10f

typedef struct { float all[FACE_NUMBERS], small[FACE_NUMBERS]; int faces, nSmall; } Middle;

static float with(const float *sum, const FaceCode v) {
  float s = 0;
  for (int i = 0; i < FACE_NUMBERS; i++) s += sum[i] * v[i];
  return s / (PER_ONE * PER_ONE);
}
static void addFace(Middle *m, const SeenFace *f) {
  for (int i = 0; i < FACE_NUMBERS; i++) m->all[i] += f->v[i];
  if (f->tall < FACE_SMALL) for (int i = 0; i < FACE_NUMBERS; i++) m->small[i] += f->v[i];
  m->faces++; m->nSmall += f->tall < FACE_SMALL;
}
// How much a group is like each person: like the two photos that fit it best, or like what
// that person looked like in an earlier episode.
static void likeness(const Middle *m, const FaceKnown *known, int nKnown, int people, int looks, float *out) {
  float len = 0, first[FACE_GROUPS_PEOPLE], second[FACE_GROUPS_PEOPLE], look[FACE_GROUPS_PEOPLE];
  for (int i = 0; i < FACE_NUMBERS; i++) len += m->all[i] * m->all[i];
  len = sqrtf(len) / PER_ONE;
  for (int p = 0; p < people; p++) first[p] = second[p] = look[p] = -1;
  if (len > 1e-4f) for (int k = 0; k < nKnown; k++) {
    const FaceKnown *r = &known[k];
    int p = r->person;
    float s;
    if (p >= people || r->kind == FACE_PHOTO_SMALL) continue;
    s = with(m->all, r->v) / len;
    if (r->kind == FACE_LOOK) { if (looks && s > look[p]) look[p] = s; continue; }
    if (m->nSmall && k + 1 < nKnown && r[1].kind == FACE_PHOTO_SMALL && r[1].person == p) {
      float large = with(m->small, r->v), small = with(m->small, r[1].v);
      if (small > large) s += (small - large) / len;
    }
    if (s > first[p]) { second[p] = first[p]; first[p] = s; } else if (s > second[p]) second[p] = s;
  }
  for (int p = 0; p < people; p++) {
    out[p] = first[p] <= -1 ? -1 : second[p] <= -1 ? first[p] - ONE_PHOTO : (first[p] + second[p]) / 2;
    if (look[p] - LOOK_LESS > out[p]) out[p] = look[p] - LOOK_LESS;
  }
}
static int best(const float *v, int n, float *clear) {
  int b = 0;
  float second = -1;
  for (int i = 1; i < n; i++) if (v[i] > v[b]) { second = v[b]; b = i; } else if (v[i] > second) second = v[i];
  *clear = v[b] - second;
  return b;
}

// Average linkage: again and again the two groups that are most alike become one, until none
// are alike enough. Two groups with faces in the same picture are two people for good.
static int together(const SeenFace *seen, int n, const float *alike, int *group) {
  float *sum = malloc((size_t)n * n * sizeof *sum), *top = malloc((size_t)n * sizeof *top);
  int *size = malloc((size_t)n * sizeof *size), *near2 = malloc((size_t)n * sizeof *near2);
  int ok = sum && top && size && near2;
  if (ok) {
    memcpy(sum, alike, (size_t)n * n * sizeof *sum);
    for (int i = 0; i < n; i++) {
      group[i] = i; size[i] = 1; near2[i] = -1; top[i] = -1;
      for (int j = 0; j < n; j++) if (seen[i].picture == seen[j].picture) sum[i * n + j] = -1e9f;
    }
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) if (j != i && sum[i * n + j] > top[i]) { top[i] = sum[i * n + j]; near2[i] = j; }
    for (;;) {
      int a = -1, b;
      for (int i = 0; i < n; i++) if (size[i] && near2[i] >= 0 && top[i] >= TOGETHER && (a < 0 || top[i] > top[a])) a = i;
      if (a < 0) break;
      b = near2[a];
      for (int j = 0; j < n; j++) { sum[a * n + j] += sum[b * n + j]; sum[j * n + a] = sum[a * n + j]; }
      size[a] += size[b]; size[b] = 0;
      for (int j = 0; j < n; j++) if (group[j] == b) group[j] = a;
      for (int i = 0; i < n; i++) {
        if (!size[i]) continue;
        if (i != a && near2[i] != a && near2[i] != b) {        // only the new group can have come closer
          float s = sum[i * n + a] / (size[i] * size[a]);
          if (s > top[i]) { top[i] = s; near2[i] = a; }
          continue;
        }
        near2[i] = -1; top[i] = -1;
        for (int j = 0; j < n; j++) {
          float s;
          if (j == i || !size[j]) continue;
          s = sum[i * n + j] / (size[i] * size[j]);
          if (s > top[i]) { top[i] = s; near2[i] = j; }
        }
      }
    }
  }
  free(sum); free(top); free(size); free(near2);
  return ok;
}

typedef struct { int group, person, faces; float weight; } Named;
static int byWeight(const void *a, const void *b) { float d = ((const Named *)b)->weight - ((const Named *)a)->weight; return d > 0 ? 1 : d < 0 ? -1 : 0; }

int face_groups_name(const SeenFace *seen, int n, const FaceKnown *known, int nKnown, int people, signed char *who, short *groupOut) {
  float *alike, like[FACE_GROUPS_PEOPLE], clear;
  int *group, *size, nNamed = 0, ok = 0;
  Named *named;
  signed char *first;
  if (n > FACE_GROUPS_SEEN) n = FACE_GROUPS_SEEN;
  if (n < 1) return 1;
  memset(who, -1, (size_t)n);
  for (int i = 0; groupOut && i < n; i++) groupOut[i] = (short)i;
  if (people > FACE_GROUPS_PEOPLE) people = FACE_GROUPS_PEOPLE;
  alike = malloc((size_t)n * n * sizeof *alike); group = malloc((size_t)n * sizeof *group);
  size = calloc((size_t)n, sizeof *size); named = malloc((size_t)n * sizeof *named); first = malloc((size_t)n);
  if (alike && group && size && named && first) {
    for (int i = 0; i < n; i++) for (int j = i; j < n; j++) alike[i * n + j] = alike[j * n + i] = face_codes_alike(seen[i].v, seen[j].v);
    ok = together(seen, n, alike, group);
  }
  for (int i = 0; ok && groupOut && i < n; i++) groupOut[i] = (short)group[i];
  if (ok && people > 0 && nKnown > 0) {
    for (int i = 0; i < n; i++) size[group[i]]++;
    for (int g = 0; g < n; g++) {
      Middle m = { .faces = 0 };
      int p;
      if (!size[g]) continue;
      for (int i = 0; i < n; i++) if (group[i] == g) addFace(&m, &seen[i]);
      likeness(&m, known, nKnown, people, 1, like);
      p = best(like, people, &clear);
      for (size_t k = 0; k < sizeof SURE / sizeof *SURE; k++)
        if (size[g] >= SURE[k].faces && like[p] >= SURE[k].like && clear >= SURE[k].clear) {
          named[nNamed++] = (Named){ g, p, size[g], like[p] * sqrtf(size[g] < 8 ? size[g] : 8) };
          break;
        }
    }
    // Two groups with one name side by side in a picture: the surer one keeps it.
    qsort(named, (size_t)nNamed, sizeof *named, byWeight);
    for (int k = 0; k < nNamed; k++) {
      int other = 0;
      for (int i = 0; i < n && !other; i++) for (int j = 0; group[i] == named[k].group && j < n && !other; j++)
        other = who[j] == named[k].person && seen[j].picture == seen[i].picture;
      for (int i = 0; i < n && !other; i++) if (group[i] == named[k].group) who[i] = (signed char)named[k].person;
    }
    // Whoever is left over nearly alone may belong to somebody who has a name by now: like the
    // three faces of theirs that fit best, and at least a little like the photos.
    memcpy(first, who, (size_t)n);
    for (int i = 0; i < n; i++) {
      float near3[FACE_GROUPS_PEOPLE][3], joint[FACE_GROUPS_PEOPLE];
      Middle m = { .faces = 0 };
      int p, taken = 0;
      if (first[i] >= 0 || size[group[i]] > ALONE) continue;
      for (int q = 0; q < people; q++) near3[q][0] = near3[q][1] = near3[q][2] = -1;
      for (int j = 0; j < n; j++) {
        float s = alike[i * n + j], *t;
        if (first[j] < 0 || seen[j].picture == seen[i].picture) continue;
        t = near3[(int)first[j]];
        if (s > t[0]) { t[2] = t[1]; t[1] = t[0]; t[0] = s; } else if (s > t[1]) { t[2] = t[1]; t[1] = s; } else if (s > t[2]) t[2] = s;
      }
      addFace(&m, &seen[i]);
      likeness(&m, known, nKnown, people, 1, like);
      for (int q = 0; q < people; q++)
        joint[q] = near3[q][2] <= -1 ? -1 : .65f * (near3[q][0] + near3[q][1] + near3[q][2]) / 3 + .35f * like[q];
      p = best(joint, people, &clear);
      for (int j = 0; j < n && !taken; j++) taken = who[j] == p && seen[j].picture == seen[i].picture;
      if (!taken && joint[p] >= JOINS && clear >= JOINS_CLEAR && like[p] >= JOINS_PHOTO) who[i] = (signed char)p;
    }
  }
  free(alike); free(group); free(size); free(named); free(first);
  return ok;
}

int face_groups_look(const SeenFace *seen, int n, const signed char *who, const FaceKnown *known, int nKnown, int people, int p, FaceCode out) {
  Middle m = { .faces = 0 };
  float like[FACE_GROUPS_PEOPLE], clear, len = 0, v[FACE_NUMBERS];
  if (people < 1 || people > FACE_GROUPS_PEOPLE) return 0;
  for (int i = 0; i < n; i++) if (who[i] == p) addFace(&m, &seen[i]);
  if (m.faces < 6) return 0;
  likeness(&m, known, nKnown, people, 0, like);
  if (best(like, people, &clear) != p || like[p] < (m.faces < 9 ? .46f : .42f) || clear < .11f) return 0;
  for (int i = 0; i < FACE_NUMBERS; i++) len += m.all[i] * m.all[i];
  len = sqrtf(len);
  if (len < 1e-3f) return 0;
  for (int i = 0; i < FACE_NUMBERS; i++) v[i] = m.all[i] / len;
  face_code(v, out);
  return 1;
}
