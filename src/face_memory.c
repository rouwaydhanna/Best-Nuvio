#include "face_memory.h"
#include "data.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARDS 160
#define LOOKS 260
#define CARDS_FILE "face-photos.txt"
#define LOOKS_FILE "face-looks.txt"
#define HEX (FACE_NUMBERS * 2)

typedef struct { unsigned show, film, key; FaceCode v; } Look;
static FaceCard card[CARDS];
static Look look[LOOKS];                           // the oldest first
static int nLooks, loaded, newLooks;
static unsigned uses;

unsigned face_memory_key(long tmdb, const char *name) {
  unsigned h = 2166136261u;
  char s[96];
  if (tmdb > 0) snprintf(s, sizeof s, "tmdb:%ld", tmdb); else snprintf(s, sizeof s, "name:%s", name);
  for (const char *p = s; *p; p++) { h ^= (unsigned)tolower((unsigned char)*p); h *= 16777619u; }
  return h ? h : 1u;
}

static char *toHex(char *p, const FaceCode v) {
  static const char DIGIT[] = "0123456789abcdef";
  for (int i = 0; i < FACE_NUMBERS; i++) { unsigned char c = (unsigned char)v[i]; *p++ = DIGIT[c >> 4]; *p++ = DIGIT[c & 15]; }
  return p;
}
static int fromHex(const char *p, FaceCode v) {
  for (int i = 0; i < FACE_NUMBERS; i++) {
    int byte = 0;
    for (int k = 0; k < 2; k++, p++) {
      int d = *p >= '0' && *p <= '9' ? *p - '0' : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 : -1;
      if (d < 0) return 0;
      byte = byte * 16 + d;
    }
    v[i] = (signed char)(byte > 127 ? byte - 256 : byte);
  }
  return 1;
}

static void load(void) {
  char *all, *line, *next;
  if (loaded) return;
  loaded = 1;
  if ((all = data_read(CARDS_FILE))) {
    int i = 0;
    for (line = all; line && *line && i < CARDS; line = next) {
      FaceCard c = { .main = 1, .more = 1, .stored = 1 };
      int skip = 0, ok;
      if ((next = strchr(line, '\n'))) *next++ = 0;
      ok = sscanf(line, "%u %d %n", &c.key, &c.n, &skip) == 2 && c.key && c.n > 0 && c.n <= FACE_PHOTOS && strlen(line + skip) == (size_t)c.n * 2 * HEX;
      for (int k = 0; ok && k < c.n; k++) ok = fromHex(line + skip + k * 2 * HEX, c.photo[k]) && fromHex(line + skip + (k * 2 + 1) * HEX, c.small[k]);
      if (ok) { c.use = ++uses; card[i++] = c; }
    }
    free(all);
  }
  if ((all = data_read(LOOKS_FILE))) {
    for (line = all; line && *line && nLooks < LOOKS; line = next) {
      Look *l = &look[nLooks];
      int skip = 0;
      if ((next = strchr(line, '\n'))) *next++ = 0;
      if (sscanf(line, "%u %u %u %n", &l->show, &l->film, &l->key, &skip) == 3 && strlen(line + skip) == HEX && fromHex(line + skip, l->v)) nLooks++;
    }
    free(all);
  }
}

FaceCard *face_memory_card(unsigned key) {
  FaceCard *old = &card[0];
  load();
  for (int i = 0; i < CARDS; i++) {
    if (card[i].key == key) { card[i].use = ++uses; return &card[i]; }
    if (card[i].use < old->use) old = &card[i];
  }
  memset(old, 0, sizeof *old);
  old->key = key; old->use = ++uses;
  return old;
}

int face_memory_looks(unsigned show, unsigned key, FaceCode out[FACE_LOOKS]) {
  int n = 0;
  load();
  for (int i = nLooks - 1; show && i >= 0 && n < FACE_LOOKS; i--)
    if (look[i].show == show && look[i].key == key) memcpy(out[n++], look[i].v, sizeof(FaceCode));
  return n;
}
void face_memory_put_look(unsigned show, unsigned film, unsigned key, const FaceCode v) {
  int gone = -1, n = 0;
  if (!show) return;
  load();
  for (int i = 0; i < nLooks; i++) if (look[i].show == show && look[i].key == key) { n++; if (look[i].film == film) gone = i; }
  for (int i = 0; gone < 0 && i < nLooks; i++) if (n >= FACE_LOOKS ? look[i].show == show && look[i].key == key : nLooks == LOOKS) gone = i;
  if (gone >= 0) { memmove(&look[gone], &look[gone + 1], (size_t)(nLooks - gone - 1) * sizeof *look); nLooks--; }
  look[nLooks].show = show; look[nLooks].film = film; look[nLooks].key = key;
  memcpy(look[nLooks++].v, v, sizeof(FaceCode));
  newLooks = 1;
}

static int byUse(const void *a, const void *b) { unsigned x = (*(FaceCard *const *)a)->use, y = (*(FaceCard *const *)b)->use; return x > y ? 1 : x < y ? -1 : 0; }
void face_memory_save(void) {
  int newCards = 0;
  load();
  for (int i = 0; i < CARDS; i++) newCards |= card[i].key && card[i].main && card[i].more && card[i].n > 0 && !card[i].stored;
  if (newCards) {
    // Only people who are done: the others start again next time. The one used last goes last.
    FaceCard *in[CARDS];
    int n = 0;
    char *all, *p;
    for (int i = 0; i < CARDS; i++) if (card[i].key && card[i].main && card[i].more && card[i].n > 0) in[n++] = &card[i];
    qsort(in, (size_t)n, sizeof *in, byUse);
    if (n && (p = all = malloc((size_t)n * (32 + FACE_PHOTOS * 2 * HEX) + 1))) {
      for (int i = 0; i < n; i++) {
        p += sprintf(p, "%u %d ", in[i]->key, in[i]->n);
        for (int k = 0; k < in[i]->n; k++) p = toHex(toHex(p, in[i]->photo[k]), in[i]->small[k]);
        *p++ = '\n';
        in[i]->stored = 1;
      }
      *p = 0;
      data_write_light(CARDS_FILE, all); free(all);
    }
  }
  if (newLooks) {
    char *all = malloc((size_t)nLooks * (40 + HEX) + 1), *p = all;
    for (int i = 0; all && i < nLooks; i++) {
      p += sprintf(p, "%u %u %u ", look[i].show, look[i].film, look[i].key);
      p = toHex(p, look[i].v); *p++ = '\n';
    }
    if (all) { *p = 0; data_write_light(LOOKS_FILE, all); free(all); }
    newLooks = 0;
  }
}
void face_memory_forget(void) { memset(card, 0, sizeof card); nLooks = loaded = newLooks = 0; uses = 0; }
