#include "sub_pref.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LP_MAX 300
typedef struct { char imdb[24]; char lang[16]; } LpItem;
static LpItem items[LP_MAX];
static int n, profileCurrent = 1;

static void name_str(char *dst, size_t size) { snprintf(dst, size, "legpref-p%d.txt", profileCurrent); }
static void base(const char *imdb, char *dst, size_t size) {
  size_t k = imdb ? strcspn(imdb, ":") : 0;
  if (k >= size) k = size - 1;
  if (k) memcpy(dst, imdb, k);
  dst[k] = 0;
}

void sub_pref_load(int profile) {
  char fpath[32], *s, *line, *saves;
  profileCurrent = profile > 0 ? profile : 1;
  n = 0;
  name_str(fpath, sizeof fpath);
  if (!(s = data_read(fpath))) return;
  for (line = strtok_r(s, "\n", &saves); line && n < LP_MAX; line = strtok_r(NULL, "\n", &saves)) {
    char *t = strchr(line, '\t');
    if (!t || line[0] != 't') continue;
    *t = 0;
    snprintf(items[n].imdb, sizeof items[n].imdb, "%s", line);
    snprintf(items[n].lang, sizeof items[n].lang, "%s", t + 1);
    n++;
  }
  free(s);
}

const char *sub_pref_of_title(const char *imdb) {
  char id[24];
  base(imdb, id, sizeof id);
  if (!id[0]) return NULL;
  for (int i = 0; i < n; i++) if (!strcmp(items[i].imdb, id)) return items[i].lang;
  return NULL;
}

void sub_pref_store(const char *imdb, const char *lang) {
  char id[24], fpath[32];
  int i;
  base(imdb, id, sizeof id);
  if (id[0] != 't' || !lang || !lang[0]) return;
  for (i = 0; i < n && strcmp(items[i].imdb, id); i++) {}
  if (i == n) {
    // Full: the oldest choice makes room (the list is kept oldest first).
    if (n == LP_MAX) { memmove(&items[0], &items[1], (LP_MAX - 1) * sizeof *items); n--; }
    i = n++;
  } else {
    // Most recent last, so a full list drops what has not been touched longest.
    LpItem tmp = items[i];
    memmove(&items[i], &items[i + 1], (size_t)(n - i - 1) * sizeof *items);
    i = n - 1; items[i] = tmp;
  }
  snprintf(items[i].imdb, sizeof items[i].imdb, "%s", id);
  snprintf(items[i].lang, sizeof items[i].lang, "%s", lang);
  { size_t cap = (size_t)n * 48 + 1, len = 0;
    char *buf = malloc(cap);
    if (!buf) return;
    buf[0] = 0;
    for (int k = 0; k < n; k++)
      len += (size_t)snprintf(buf + len, cap - len, "%s\t%s\n", items[k].imdb, items[k].lang);
    name_str(fpath, sizeof fpath);
    data_write(fpath, buf);
    free(buf); }
}
