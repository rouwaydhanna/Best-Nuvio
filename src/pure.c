// Pure helpers: string work only, no SDL, no network, no globals.
//
// They live here, and not in the module whose header declares them, so a unit
// test can link just src/catalog.c + src/pure.c without pulling in
// progress.c or discovery.c (and everything those depend on). Declarations
// stay in the original headers.
#include "catalog.h"
#include "progress.h"
#include "discovery.h"
#include "source_badges.h"
#include <ctype.h>
#include <strings.h>
#include <stdlib.h>
#include <string.h>

// Declared in progress.h. "tt123:1:2" -> "tt123" (+ season 1, episode 2).
void prog_content_id(char *dst, unsigned cap, const char *id, int *season, int *episode) {
  const char *end, *previous = NULL;
  size_t length;
  if (!dst || !cap) return;
  dst[0] = 0;
  if (!id || !*id) return;
  length = strlen(id);
  end = strrchr(id, ':');
  if (end) for (const char *p = end; p > id;) if (*--p == ':') { previous = p; break; }
  if (previous) {
    char *a, *b;
    long s = strtol(previous + 1, &a, 10), e = strtol(end + 1, &b, 10);
    if (a == end && a > previous + 1 && b > end + 1 && !*b && s >= 0 && s <= 9999 && e > 0 && e <= 99999) {
      length = (size_t)(previous - id);
      if (season) *season = (int)s;
      if (episode) *episode = (int)e;
    }
  }
  if (length >= cap) length = cap - 1;
  memcpy(dst, id, length); dst[length] = 0;
}

// Declared in catalog.h. "131 min", "1 h 54 min", "2h 5m", "42".
int cat_minutes(const char *txt) {
  int total = 0, n = 0, has = 0;
  if (!txt) return 0;
  for (const char *p = txt; *p; p++) {
    if (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); has = 1; continue; }
    if (has && (*p == 'h' || *p == 'H')) { total += n * 60; n = 0; has = 0; }
    else if (has && *p != ' ') { total += n; n = 0; has = 0; }
  }
  if (has) total += n;
  return total;
}

// Declared in discovery.h. Undoes the HTML entities addon/TMDB text carries.
void desc_undo_entities(char *s) {
  static const struct { const char *of; char to; } T[] = {
    { "&amp;", '&' }, { "&apos;", '\'' }, { "&quot;", '"' }, { "&lt;", '<' },
    { "&gt;", '>' }, { "&nbsp;", ' ' } };
  char *r = s, *w = s;
  if (!s) return;
  while (*r) {
    size_t i;
    int made_it = 0;
    if (*r == '&') {
      for (i = 0; i < sizeof T / sizeof *T; i++) {
        size_t n = strlen(T[i].of);
        if (!strncmp(r, T[i].of, n)) { *w++ = T[i].to; r += n; made_it = 1; break; }
      }
      if (!made_it && r[1] == '#') {
        char *end_pos;
        unsigned long cp = (r[2] == 'x' || r[2] == 'X') ? strtoul(r + 3, &end_pos, 16) : strtoul(r + 2, &end_pos, 10);
        if (*end_pos == ';' && cp > 0 && cp < 0x110000 && end_pos - r <= 10) {
          if (cp < 0x80) *w++ = (char)cp;
          else if (cp < 0x800) { *w++ = (char)(0xC0 | cp >> 6); *w++ = (char)(0x80 | (cp & 0x3F)); }
          else if (cp < 0x10000) { *w++ = (char)(0xE0 | cp >> 12); *w++ = (char)(0x80 | (cp >> 6 & 0x3F));
                                   *w++ = (char)(0x80 | (cp & 0x3F)); }
          else { *w++ = (char)(0xF0 | cp >> 18); *w++ = (char)(0x80 | (cp >> 12 & 0x3F));
                 *w++ = (char)(0x80 | (cp >> 6 & 0x3F)); *w++ = (char)(0x80 | (cp & 0x3F)); }
          r = end_pos + 1; made_it = 1;
        }
      }
    }
    if (!made_it) *w++ = *r++;
  }
  *w = 0;
}

// Declared in source_badges.h. Seeder count from an addon stream title.
static int numberAfter(const char *p) {
  long v = 0;
  int found = 0;
  for (;;) {
    if (*p == ' ' || *p == ':' || *p == '\t') { p++; continue; }
    // U+FE0F VARIATION SELECTOR-16 ("👤️") and U+200D, which formatters glue on.
    if (!strncmp(p, "\xef\xb8\x8f", 3) || !strncmp(p, "\xe2\x80\x8d", 3)) { p += 3; continue; }
    break;
  }
  while (isdigit((unsigned char)*p) || (*p == ',' && found && isdigit((unsigned char)p[1]))) {
    if (*p != ',') { v = v * 10 + (*p - '0'); found = 1; if (v > 9999999) break; }
    p++;
  }
  return found ? (int)v : -1;
}
int source_seeders(const char *text) {
  static const char *emojis[] = {
    "\xf0\x9f\x91\xa4",   // 👤
    "\xf0\x9f\x91\xa5",   // 👥
    "\xf0\x9f\x8c\xb1",   // 🌱
  };
  static const char *words[] = { "seeders", "seeder", "seeds" };
  const char *p;
  size_t i;
  if (!text || !*text) return -1;
  for (i = 0; i < sizeof emojis / sizeof emojis[0]; i++)
    if ((p = strstr(text, emojis[i]))) {
      int v = numberAfter(p + 4);
      if (v >= 0) return v;
    }
  for (i = 0; i < sizeof words / sizeof words[0]; i++) {
    size_t n = strlen(words[i]);
    for (p = text; *p; p++) {
      if (strncasecmp(p, words[i], n) || (p > text && isalpha((unsigned char)p[-1])) ||
          isalpha((unsigned char)p[n])) continue;
      // "Seeders: 12" ...
      { int v = numberAfter(p + n); if (v >= 0) return v; }
      // ... or "12 seeds".
      { const char *q = p;
        while (q > text && q[-1] == ' ') q--;
        if (q > text && isdigit((unsigned char)q[-1])) {
          while (q > text && isdigit((unsigned char)q[-1])) q--;
          return numberAfter(q);
        } }
    }
  }
  return -1;
}
