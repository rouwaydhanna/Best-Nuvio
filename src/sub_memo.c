#include "sub_memo.h"
#include "data.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LM_MAX 400
typedef struct {
  char key2[SUB_MEMO_KEY]; int ms, ppm, origin;
  int np; int pIni[SUB_MEMO_MAX_PIECES], pExtra[SUB_MEMO_MAX_PIECES];   // ms
} LmItem;
static LmItem items[LM_MAX];
static int n, profileCurrent = 1;

static void name_str(char *dst, size_t size) { snprintf(dst, size, "legmemo-p%d.txt", profileCurrent); }

static unsigned long fnv(const char *s) {
  unsigned long h = 2166136261u;
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; h &= 0xffffffffu; }
  return h;
}

// Copies a part without whitespace or the separator; a long part becomes a
// short prefix plus its hash.
static void part(char *dst, size_t size, const char *s) {
  size_t k = 0, len = s ? strlen(s) : 0;
  if (len > 40) { snprintf(dst, size, "#%08lx", fnv(s)); return; }
  for (; s && *s && k + 1 < size; s++)
    if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r' && *s != '|') dst[k++] = *s;
  dst[k] = 0;
}

void sub_memo_key(char *dst, size_t size, const char *title_text, const char *subtitle,
                   const char *source2) {
  char a[48], b[48], c[48];
  part(a, sizeof a, title_text); part(b, sizeof b, subtitle); part(c, sizeof c, source2);
  snprintf(dst, size, "%s|%s|%s", a, b, c);
}

void sub_memo_load(int profile) {
  char fpath[32], *s, *line, *saves;
  profileCurrent = profile > 0 ? profile : 1;
  n = 0;
  name_str(fpath, sizeof fpath);
  if (!(s = data_read(fpath))) return;
  for (line = strtok_r(s, "\n", &saves); line && n < LM_MAX; line = strtok_r(NULL, "\n", &saves)) {
    int ms, ppm, origin, used = 0;
    if (sscanf(line, "%d %d %d %n", &ms, &ppm, &origin, &used) != 3 || !used) continue;
    // Pieces follow the key after a tab: "\tP ini:extra ini:extra" (ms).
    char *tab = strchr(line + used, '\t');
    if (tab) *tab++ = 0;
    if (!line[used] || strlen(line + used) >= SUB_MEMO_KEY) continue;
    snprintf(items[n].key2, sizeof items[n].key2, "%s", line + used);
    items[n].ms = ms; items[n].ppm = ppm; items[n].origin = origin ? 1 : 0;
    items[n].np = 0;
    if (tab && tab[0] == 'P') {
      const char *q = tab + 1;
      int a, b, k;
      while (items[n].np < SUB_MEMO_MAX_PIECES && sscanf(q, " %d:%d%n", &a, &b, &k) == 2) {
        items[n].pIni[items[n].np] = a; items[n].pExtra[items[n].np] = b; items[n].np++;
        q += k;
      }
    }
    n++;
  }
  free(s);
}

int sub_memo_fetch(const char *key2, int *delayMs, double *scale, int *origin) {
  if (!key2 || !*key2) return 0;
  for (int i = n - 1; i >= 0; i--)
    if (!strcmp(items[i].key2, key2)) {
      if (delayMs) *delayMs = items[i].ms;
      if (scale) *scale = 1.0 + items[i].ppm / 1e6;
      if (origin) *origin = items[i].origin;
      return 1;
    }
  return 0;
}

int sub_memo_pieces(const char *key2, double *ini, double *extra) {
  if (!key2 || !*key2) return 0;
  for (int i = n - 1; i >= 0; i--)
    if (!strcmp(items[i].key2, key2)) {
      for (int k = 0; k < items[i].np; k++) {
        if (ini) ini[k] = items[i].pIni[k] / 1000.0;
        if (extra) extra[k] = items[i].pExtra[k] / 1000.0;
      }
      return items[i].np;
    }
  return 0;
}

void sub_memo_store(const char *key2, int delayMs, double scale, int origin) {
  sub_memo_store_pieces(key2, delayMs, scale, origin, 0, NULL, NULL);
}

void sub_memo_store_pieces(const char *key2, int delayMs, double scale, int origin,
                           int np, const double *ini, const double *extra) {
  char fpath[32];
  int i;
  if (!key2 || !*key2 || strlen(key2) >= SUB_MEMO_KEY || strchr(key2, '\n')) return;
  if (!isfinite(scale) || scale <= 0) scale = 1.0;
  for (i = 0; i < n && strcmp(items[i].key2, key2); i++) {}
  if (i == n) {
    if (n == LM_MAX) { memmove(&items[0], &items[1], (LM_MAX - 1) * sizeof *items); n--; }
    i = n++;
  } else {
    LmItem tmp = items[i];
    memmove(&items[i], &items[i + 1], (size_t)(n - i - 1) * sizeof *items);
    i = n - 1; items[i] = tmp;
  }
  snprintf(items[i].key2, sizeof items[i].key2, "%s", key2);
  items[i].ms = delayMs;
  items[i].ppm = (int)lround((scale - 1.0) * 1e6);
  items[i].origin = origin ? 1 : 0;
  items[i].np = 0;
  for (int k = 0; k < np && k < SUB_MEMO_MAX_PIECES && ini && extra; k++) {
    if (!isfinite(ini[k]) || !isfinite(extra[k])) { items[i].np = 0; break; }
    items[i].pIni[k] = (int)lround(ini[k] * 1000.0);
    items[i].pExtra[k] = (int)lround(extra[k] * 1000.0);
    items[i].np = k + 1;
  }
  { size_t cap = (size_t)n * (SUB_MEMO_KEY + 40 + SUB_MEMO_MAX_PIECES * 26) + 1, len = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    buf[0] = 0;
    for (int k = 0; k < n; k++) {
      len += (size_t)snprintf(buf + len, cap - len, "%d %d %d %s", items[k].ms,
                              items[k].ppm, items[k].origin, items[k].key2);
      if (items[k].np) {
        len += (size_t)snprintf(buf + len, cap - len, "\tP");
        for (int j = 0; j < items[k].np; j++)
          len += (size_t)snprintf(buf + len, cap - len, " %d:%d", items[k].pIni[j], items[k].pExtra[j]);
      }
      len += (size_t)snprintf(buf + len, cap - len, "\n");
    }
    name_str(fpath, sizeof fpath);
    data_write(fpath, buf);
    free(buf); }
}
