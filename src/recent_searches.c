// Recent searches: per-profile list on disk. Rules and whys in recent_searches.h.
//
// FORMAT: text, one term per line, the most recent first, with a "#" comment line
// at the top so whoever opens the file over ssh on the TV knows what it is.
// Text and not binary for the same reason as bibliotecaui-p<N>.txt: ~500 bytes in the
// worst case (10 x 47), and reading with `cat` is worth more than any saving.
//
// WRITING THROUGH data_write (the atomic one, 700 ms flush on Tizen), and not
// data_write_light: it is user data, not re-obtainable cache — losing the list
// because the TV turned off 10 s after the search is precisely the defect to avoid. The
// cost is one write per CONFIRMED search (not per letter; see search.c).
#include "recent_searches.h"
#include "data.h"
#include "profiles.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// How far recent_searches_forget sweeps. ACCOUNT_PROFILE_MAX is 8 today; 16 covers
// double for the same reason as SOURCE_PREF_PROFILES in source_pref.c — they are
// data_erase on a file that almost always does not exist, zero cost.
#define BR_PROFILES 16

static char terms[RECENT_SEARCHES_MAX][RECENT_SEARCHES_TERM];
static int  nTerms = 0;
static int  profileLoaded = -1;   // -1 = nothing read yet

static const char *file(int p) {
  static char name_str[48];
  if (p <= 0) snprintf(name_str, sizeof name_str, "buscas.txt");
  else        snprintf(name_str, sizeof name_str, "buscas-p%d.txt", p);
  return name_str;
}

// Copies `s` trimmed at the ends (space, tab, line break) to `dst`, and
// swaps control characters in the MIDDLE for a space — a line break inside the term
// would split the record in two on the next read.
static void trim(const char *s, char *dst, size_t size) {
  const char *ini = s, *end_pos;
  size_t n, i;
  if (!s) { dst[0] = 0; return; }
  while (*ini == ' ' || *ini == '\t' || *ini == '\n' || *ini == '\r') ini++;
  end_pos = ini + strlen(ini);
  while (end_pos > ini && (end_pos[-1] == ' ' || end_pos[-1] == '\t' ||
                       end_pos[-1] == '\n' || end_pos[-1] == '\r')) end_pos--;
  n = (size_t)(end_pos - ini);
  if (n >= size) n = size - 1;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)ini[i];
    dst[i] = c < 0x20 ? ' ' : (char)c;
  }
  dst[n] = 0;
}

// CASE-INSENSITIVE equality only on ASCII: the on-screen keyboard only produces a-z0-9 and
// space, and the physical one goes through the same filter in search_event. A byte above
// 0x7F compares exactly, which is right for UTF-8 without a case table.
static int equal(const char *a, const char *b) {
  for (;; a++, b++) {
    unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
    if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
    if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
    if (x != y) return 0;
    if (!x) return 1;
  }
}

static void write_out(void) {
  char txt[64 + RECENT_SEARCHES_MAX * (RECENT_SEARCHES_TERM + 1)];
  size_t k;
  int i;
  if (nTerms == 0) { data_erase(file(profileLoaded)); return; }
  k = (size_t)snprintf(txt, sizeof txt,
                       "# Buscas recentes deste perfil, mais recente primeiro.\n");
  for (i = 0; i < nTerms && k < sizeof txt; i++)
    k += (size_t)snprintf(txt + k, sizeof txt - k, "%s\n", terms[i]);
  data_write(file(profileLoaded), txt);
}

// Reads the active profile if it changed. A hand-edited file with a duplicate, a short
// term or more than 10 lines is SANITIZED on read by the same rules as
// writing — the in-memory list never violates the recent_searches.h contract.
static void ensure(void) {
  int p = profiles_active();
  char *b, *line, *next;
  if (p == profileLoaded) return;
  profileLoaded = p;
  nTerms = 0;
  b = data_read(file(p));
  if (!b) return;
  for (line = b; line && *line && nTerms < RECENT_SEARCHES_MAX; line = next) {
    char t[RECENT_SEARCHES_TERM];
    int i, dup = 0;
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    if (line[0] == '#') continue;
    trim(line, t, sizeof t);
    if (strlen(t) < 2) continue;
    for (i = 0; i < nTerms && !dup; i++) dup = equal(terms[i], t);
    if (dup) continue;
    memcpy(terms[nTerms++], t, sizeof t);
  }
  free(b);
}

int recent_searches_n(void) { ensure(); return nTerms; }

const char *recent_searches_term(int i) {
  ensure();
  return (i >= 0 && i < nTerms) ? terms[i] : "";
}

int recent_searches_register(const char *term) {
  char t[RECENT_SEARCHES_TERM];
  int i, found = -1;
  ensure();
  trim(term, t, sizeof t);
  if (strlen(t) < 2) return 0;
  for (i = 0; i < nTerms; i++)
    if (equal(terms[i], t)) { found = i; break; }
  // Already at the top with the SAME spelling: nothing changes, and not rewriting spares
  // a flush to IndexedDB on every entry into the results of the same search.
  if (found == 0 && !strcmp(terms[0], t)) return 1;
  // Shifts down whoever was above the repeated one (or all, up to the ceiling,
  // if new) and puts the term at the top. The eleventh falls out.
  { int until = found >= 0 ? found : (nTerms < RECENT_SEARCHES_MAX ? nTerms : RECENT_SEARCHES_MAX - 1);
    memmove(terms[1], terms[0], (size_t)until * RECENT_SEARCHES_TERM);
    if (found < 0 && nTerms < RECENT_SEARCHES_MAX) nTerms++; }
  memcpy(terms[0], t, sizeof t);
  write_out();
  return 1;
}

void recent_searches_remove(int i) {
  ensure();
  if (i < 0 || i >= nTerms) return;
  memmove(terms[i], terms[i + 1], (size_t)(nTerms - i - 1) * RECENT_SEARCHES_TERM);
  nTerms--;
  write_out();
}

void recent_searches_clear(void) {
  ensure();
  nTerms = 0;
  write_out();
}

void recent_searches_forget(void) {
  int p;
  // ALL profiles, and not just the active one: when leaving the account the profiles vanish together
  // (profiles_forget), and a buscas-p3.txt that stayed would be read by the next
  // person who landed on profile 3 of their account. Same argument as
  // source_pref_forget.
  for (p = 0; p <= BR_PROFILES; p++) data_erase(file(p));
  nTerms = 0;
  profileLoaded = -1;
}
