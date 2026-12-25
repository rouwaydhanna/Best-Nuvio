#include "screensaver_mix.h"
#include <stdlib.h>
#include <string.h>

// FNV-1a. A key is never 0.
static uint64_t hash(uint64_t h, unsigned char c) { return (h ^ c) * 1099511628211ull; }
#define HASH_START 14695981039346656037ull

// Letters and digits only, in lower case: "Spider-Man" and "Spider Man" are one.
// Accented letters (above 127) count as they are.
static uint64_t hashWords(uint64_t h, const char *s, int *some) {
  for (; s && *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c > 127)) continue;
    h = hash(h, c);
    *some = 1;
  }
  return h;
}

uint64_t mix_id(const char *id) {
  uint64_t h = HASH_START;
  int colons = id && !strncmp(id, "tt", 2) ? 1 : 2;   // where the id ends
  for (; id && *id; id++) {
    if (*id == ':' && --colons == 0) break;
    h = hash(h, (unsigned char)*id);
  }
  return h ? h : 1;
}

uint64_t mix_key(const char *title, const char *kind, const char *id) {
  int some = 0;
  uint64_t h = hashWords(HASH_START, title, &some);
  if (!some) return mix_id(id);
  h = hashWords(hash(h, '|'), kind, &some);
  return h ? h : 1;
}

uint32_t mix_genre(const char *genre) {
  int some = 0;
  uint64_t h = hashWords(HASH_START, genre, &some);
  return some ? (uint32_t)(h ^ (h >> 32)) | 1u : 0;
}

int mix_add(MixItem *v, int n, int max, MixItem m) {
  int i;
  if (n >= max) return n;
  // Two different IMDb ids with one name are two titles: a film and its remake.
  for (i = 0; i < n; i++)
    if (v[i].id == m.id || (v[i].key == m.key && !(v[i].imdb && m.imdb))) return n;
  v[n] = m;
  return n + 1;
}

typedef struct { float place; MixItem m; } Placed;

static int byPlace(const void *a, const void *b) {
  float x = ((const Placed *)a)->place, y = ((const Placed *)b)->place;
  return (x > y) - (x < y);
}

static float chance(void) { return (float)rand() / ((float)RAND_MAX + 1.0f); }

static int clash(const MixItem *a, const MixItem *b) {
  return (a->group == b->group ? 3 : 0) + (a->genre && a->genre == b->genre ? 2 : 0);
}

// How many places a title may be called forward to keep two alike apart, and
// how many times the one in front may be passed over for it.
#define MIX_REACH 12
#define MIX_PASSED 6

// v[from..to) keeps its order except where neighbors are alike.
static void spread(Placed *v, int from, int to) {
  int i, k, passed = 0, reach = (to - from) / 4 + 1;
  if (reach > MIX_REACH) reach = MIX_REACH;
  for (i = from; i < to; i++) {
    int best = i, least = 1 << 30;
    for (k = i; k < to && k < i + reach && least > 0; k++) {
      int c = i > 0 ? 2 * clash(&v[i - 1].m, &v[k].m) : 0;
      if (i > 1) c += clash(&v[i - 2].m, &v[k].m);
      if (c < least) { least = c; best = k; }
      if (k == i && passed >= MIX_PASSED) break;   // it waited enough
    }
    if (best == i) { passed = 0; continue; }
    { Placed t = v[best];
      memmove(&v[i + 1], &v[i], (size_t)(best - i) * sizeof *v);
      v[i] = t; }
    passed++;
  }
}

void mix_order(MixItem *v, int n, const uint64_t *seen, int nSeen) {
  Placed *p;
  int i, k, fresh = 0, old;
  if (n < 2 || !(p = malloc((size_t)n * sizeof *p))) return;
  // The never shown ones, in any order, all before the others (place < 0).
  for (i = 0; i < n; i++) {
    for (k = nSeen - 1; k >= 0 && seen[k] != v[i].key; k--) ;
    p[i].m = v[i];
    p[i].place = k < 0 ? chance() - 1.0f : (float)k;
    if (k < 0) fresh++;
  }
  qsort(p, (size_t)n, sizeof *p, byPlace);
  // The others by how long ago, give or take a third of them.
  old = n - fresh;
  for (i = fresh; i < n; i++) p[i].place = (float)(i - fresh) + chance() * (float)old / 3.0f;
  qsort(p + fresh, (size_t)old, sizeof *p, byPlace);
  spread(p, 0, fresh);
  spread(p, fresh, n);
  for (i = 0; i < n; i++) v[i] = p[i].m;
  free(p);
}

int mix_seen(uint64_t *seen, int n, int max, uint64_t key) {
  int i;
  for (i = n - 1; i >= 0 && seen[i] != key; i--) ;
  if (i < 0 && n >= max) i = 0;
  if (i >= 0) { memmove(&seen[i], &seen[i + 1], (size_t)(n - 1 - i) * sizeof *seen); n--; }
  seen[n] = key;
  return n + 1;
}
