// Pure helpers: string work only, no SDL, no network, no globals.
//
// They live here, and not in the module whose header declares them, so a unit
// test can link just src/catalogo.c + src/puros.c without pulling in
// progresso.c or descoberta.c (and everything those depend on). Declarations
// stay in the original headers.
#include "progresso.h"
#include "descoberta.h"
#include <stdlib.h>
#include <string.h>

// Declared in progresso.h. "tt123:1:2" -> "tt123" (+ season 1, episode 2).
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

// Declared in descoberta.h. Undoes the HTML entities addon/TMDB text carries.
void desc_desfazer_entidades(char *s) {
  static const struct { const char *de; char para; } T[] = {
    { "&amp;", '&' }, { "&apos;", '\'' }, { "&quot;", '"' }, { "&lt;", '<' },
    { "&gt;", '>' }, { "&nbsp;", ' ' } };
  char *r = s, *w = s;
  if (!s) return;
  while (*r) {
    size_t i;
    int feito = 0;
    if (*r == '&') {
      for (i = 0; i < sizeof T / sizeof *T; i++) {
        size_t n = strlen(T[i].de);
        if (!strncmp(r, T[i].de, n)) { *w++ = T[i].para; r += n; feito = 1; break; }
      }
      if (!feito && r[1] == '#') {
        char *fim;
        unsigned long cp = (r[2] == 'x' || r[2] == 'X') ? strtoul(r + 3, &fim, 16) : strtoul(r + 2, &fim, 10);
        if (*fim == ';' && cp > 0 && cp < 0x110000 && fim - r <= 10) {
          if (cp < 0x80) *w++ = (char)cp;
          else if (cp < 0x800) { *w++ = (char)(0xC0 | cp >> 6); *w++ = (char)(0x80 | (cp & 0x3F)); }
          else if (cp < 0x10000) { *w++ = (char)(0xE0 | cp >> 12); *w++ = (char)(0x80 | (cp >> 6 & 0x3F));
                                   *w++ = (char)(0x80 | (cp & 0x3F)); }
          else { *w++ = (char)(0xF0 | cp >> 18); *w++ = (char)(0x80 | (cp >> 12 & 0x3F));
                 *w++ = (char)(0x80 | (cp >> 6 & 0x3F)); *w++ = (char)(0x80 | (cp & 0x3F)); }
          r = fim + 1; feito = 1;
        }
      }
    }
    if (!feito) *w++ = *r++;
  }
  *w = 0;
}
