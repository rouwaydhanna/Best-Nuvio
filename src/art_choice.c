// The hand-picked art, per title and per profile. See art_choice.h.
#include "art_choice.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  char id[40];
  char bg[ART_PICK_URL];
  char logo[ART_PICK_URL];
  unsigned order;          // when it entered/changed: the smallest one leaves when the table is full
} ArtEsc;

static ArtEsc tab[ART_PICK_MAX];
static int nTab;
static int loaded;
static int profile;
static unsigned clock_;

// HASH INDEX, rebuilt on every write. Writing is rare (one OK on the choice
// screen); reading happens several times per frame. 512 slots for 160 entries
// keeps linear probing to one or two positions.
#define ART_PICK_SLOTS 512
static short slot[ART_PICK_SLOTS];

// How far art_pick_forget sweeps, like SOURCE_PREF_PROFILES: a file that does not
// exist costs a failing data_erase.
#define ART_PICK_PROFILES 16

static const char *file(int p) {
  static char name_str[48];
  snprintf(name_str, sizeof name_str, "arte-escolhida-p%d.txt", p);
  return name_str;
}

static unsigned hashId(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
  return h;
}

static void reindex(void) {
  int i;
  for (i = 0; i < ART_PICK_SLOTS; i++) slot[i] = -1;
  for (i = 0; i < nTab; i++) {
    unsigned h = hashId(tab[i].id) % ART_PICK_SLOTS;
    while (slot[h] >= 0) h = (h + 1) % ART_PICK_SLOTS;
    slot[h] = (short)i;
  }
}

void art_pick_key(const char *id, char *dst, size_t n) {
  size_t i = 0;
  int twoPoints = 0, cut;
  if (!n) return;
  dst[0] = 0;
  if (!id || !id[0]) return;
  // tt cuts at the first ':'; the rest ("kitsu:7442:3", "tmdb:m123") at the
// second.
  cut = (id[0] == 't' && id[1] == 't') ? 1 : 2;
  while (id[i] && i + 1 < n) {
    if (id[i] == ':' && ++twoPoints >= cut) break;
    dst[i] = id[i];
    i++;
  }
  dst[i] = 0;
}

static int find(const char *key2) {
  unsigned h;
  int laps = 0;
  if (!key2[0] || !nTab) return -1;
  h = hashId(key2) % ART_PICK_SLOTS;
  while (slot[h] >= 0 && laps++ < ART_PICK_SLOTS) {
    if (!strcmp(tab[slot[h]].id, key2)) return slot[h];
    h = (h + 1) % ART_PICK_SLOTS;
  }
  return -1;
}

static char *field(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// A url only gets in if it is http(s) or a known package/virtual path: a
// corrupted line on disk must not turn into a texture request for garbage.
static int urlValid(const char *u) {
  // Old choices of this source must not trap the title in a virtual art
  // that the app no longer resolves.
  static const char old[] = "https://nuvio.invalid/arte/fanart/";
  if (u && !strncmp(u, old, sizeof old - 1)) return 0;
  return u && (!strncmp(u, "https://", 8) || !strncmp(u, "http://", 7) ||
               u[0] == '/' || !strncmp(u, "deploy/", 7));
}

void art_pick_start(void) {
  char *b, *line, *next;
  if (loaded) return;
  loaded = 1;
  nTab = 0;
  clock_ = 0;
  b = data_read(file(profile));
  if (b) {
    for (line = b; line && *line && nTab < ART_PICK_MAX; line = next) {
      char *p, *id, *bg, *logo;
      char *end_pos = strchr(line, '\n');
      next = end_pos ? end_pos + 1 : NULL;
      if (end_pos) *end_pos = 0;
      if (line[0] == '#' || !line[0]) continue;
      p = line;
      id = field(&p);
      bg = field(&p);
      logo = p ? p : (char *)"";
      { size_t L = strlen(logo);            // CRLF from someone who edited by hand
        if (L && logo[L - 1] == '\r') logo[L - 1] = 0; }
      if (!urlValid(bg)) bg = (char *)"";
      if (!urlValid(logo)) logo = (char *)"";
      if (!id[0] || (!bg[0] && !logo[0])) continue;
      { ArtEsc *e = &tab[nTab++];
        memset(e, 0, sizeof *e);
        art_pick_key(id, e->id, sizeof e->id);
        snprintf(e->bg, sizeof e->bg, "%s", bg);
        snprintf(e->logo, sizeof e->logo, "%s", logo);
        e->order = ++clock_; }
    }
    free(b);
  }
  reindex();
  if (nTab) { printf("[art] %d art(s) chosen in profile %d\n", nTab, profile); fflush(stdout); }
}

void art_pick_set_profile(int p) {
  if (p < 0) p = 0;
  if (p == profile && loaded) return;
  profile = p;
  nTab = 0;
  loaded = 0;
  reindex();
}

void art_pick_forget(void) {
  int p;
  for (p = 0; p <= ART_PICK_PROFILES; p++) data_erase(file(p));
  nTab = 0;
  loaded = 1;   // the disk now has nothing
  reindex();
}

static void write_out(void) {
  size_t cap = (size_t)nTab * (40 + 2 * ART_PICK_URL + 4) + 64, k = 0;
  char *buf = (char *)malloc(cap);
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio arte v1\n");
  for (i = 0; i < nTab && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%s\t%s\n",
                          tab[i].id, tab[i].bg, tab[i].logo);
  data_write(file(profile), buf);
  free(buf);
}

const char *art_pick_bg(const char *id) {
  char k[40];
  int i;
  if (!loaded) art_pick_start();
  if (!nTab) return NULL;               // the home case: leaves here
  art_pick_key(id, k, sizeof k);
  i = find(k);
  return i >= 0 && tab[i].bg[0] ? tab[i].bg : NULL;
}

const char *art_pick_logo(const char *id) {
  char k[40];
  int i;
  if (!loaded) art_pick_start();
  if (!nTab) return NULL;
  art_pick_key(id, k, sizeof k);
  i = find(k);
  return i >= 0 && tab[i].logo[0] ? tab[i].logo : NULL;
}

// `qual` 0 = fundo, 1 = logo.
static int set(const char *id, int which, const char *url) {
  char k[40];
  int i;
  ArtEsc *e;
  if (!loaded) art_pick_start();
  art_pick_key(id, k, sizeof k);
  if (!k[0]) return 0;
  if (url && !url[0]) url = NULL;
  if (url && (!urlValid(url) || strlen(url) >= ART_PICK_URL)) return 0;
  i = find(k);
  if (i < 0) {
    if (!url) return 0;                  // Automatic that was already Automatic
    if (nTab < ART_PICK_MAX) i = nTab++;
    else {                               // cheia: sai a mais antiga
      int j;
      i = 0;
      for (j = 1; j < nTab; j++) if (tab[j].order < tab[i].order) i = j;
    }
    e = &tab[i];
    memset(e, 0, sizeof *e);
    snprintf(e->id, sizeof e->id, "%s", k);
  } else {
    const char *current = which ? tab[i].logo : tab[i].bg;
    if (!strcmp(current, url ? url : "")) return 0;
    e = &tab[i];
  }
  snprintf(which ? e->logo : e->bg, ART_PICK_URL, "%s", url ? url : "");
  e->order = ++clock_;
  if (!e->bg[0] && !e->logo[0]) {     // both on Automatic: the line goes away
    tab[i] = tab[--nTab];
  }
  reindex();
  write_out();
  return 1;
}

int art_pick_set_bg(const char *id, const char *url) { return set(id, 0, url); }
int art_pick_set_logo(const char *id, const char *url)  { return set(id, 1, url); }

int art_pick_n(void) {
  if (!loaded) art_pick_start();
  return nTab;
}
