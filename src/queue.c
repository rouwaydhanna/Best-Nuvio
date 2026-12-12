#include "queue.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static QueueItem items[QUEUE_MAX];
static int n, profileCurrent = 1, binge;

static void name_str(char *dst, size_t size) { snprintf(dst, size, "fila-p%d.txt", profileCurrent); }

// One title per line: imdb \t tipo \t titulo. First line "maratona N".
static void write_out(void) {
  char fpath[32];
  size_t cap = 64 + (size_t)n * sizeof(QueueItem), len = 0;
  char *buf = malloc(cap);
  if (!buf) return;
  len += (size_t)snprintf(buf + len, cap - len, "maratona %d\n", binge);
  for (int i = 0; i < n; i++)
    len += (size_t)snprintf(buf + len, cap - len, "%s\t%s\t%s\n",
                            items[i].imdb, items[i].kind, items[i].title_text);
  name_str(fpath, sizeof fpath);
  data_write(fpath, buf);
  free(buf);
}

static void copy(char *dst, size_t size, const char *s) {
  size_t k = 0;
  if (!s) s = "";
  for (; *s && k + 1 < size; s++) dst[k++] = (*s == '\t' || *s == '\n' || *s == '\r') ? ' ' : *s;
  dst[k] = 0;
}

void queue_load(int profile) {
  char fpath[32], *s, *line, *saves;
  profileCurrent = profile > 0 ? profile : 1;
  n = 0; binge = 0;
  name_str(fpath, sizeof fpath);
  s = data_read(fpath);
  if (!s) return;
  for (line = strtok_r(s, "\n", &saves); line; line = strtok_r(NULL, "\n", &saves)) {
    if (!strncmp(line, "maratona ", 9)) { binge = atoi(line + 9) != 0; continue; }
    char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
    if (!t1 || !t2 || n >= QUEUE_MAX) continue;
    *t1 = 0; *t2 = 0;
    if (line[0] != 't') continue;
    copy(items[n].imdb, sizeof items[n].imdb, line);
    copy(items[n].kind, sizeof items[n].kind, t1 + 1);
    copy(items[n].title_text, sizeof items[n].title_text, t2 + 1);
    n++;
  }
  free(s);
}

int queue_n(void) { return n; }
const QueueItem *queue_item(int i) { return i >= 0 && i < n ? &items[i] : NULL; }

static int idx_(const char *imdb) {
  if (!imdb || !imdb[0]) return -1;
  size_t k = strcspn(imdb, ":");
  for (int i = 0; i < n; i++)
    if (strlen(items[i].imdb) == k && !strncmp(items[i].imdb, imdb, k)) return i;
  return -1;
}
int queue_has(const char *imdb) { return idx_(imdb) >= 0; }

void queue_remove(const char *imdb) {
  int i = idx_(imdb);
  if (i < 0) return;
  memmove(&items[i], &items[i + 1], (size_t)(n - i - 1) * sizeof *items);
  n--;
  write_out();
}

int queue_toggle(const char *imdb, const char *kind, const char *title_text) {
  if (!imdb || imdb[0] != 't') return 0;
  if (queue_has(imdb)) { queue_remove(imdb); return 0; }
  if (n >= QUEUE_MAX) return 0;
  { char id[32]; size_t k = strcspn(imdb, ":");
    if (k >= sizeof id) k = sizeof id - 1;
    memcpy(id, imdb, k); id[k] = 0;
    copy(items[n].imdb, sizeof items[n].imdb, id); }
  copy(items[n].kind, sizeof items[n].kind, kind);
  copy(items[n].title_text, sizeof items[n].title_text, title_text);
  n++;
  write_out();
  return 1;
}

void queue_clear(void) { n = 0; write_out(); }

const QueueItem *queue_next(const char *current) {
  int skip = idx_(current);
  for (int i = 0; i < n; i++) if (i != skip) return &items[i];
  return NULL;
}

int queue_binge(void) { return binge; }
void queue_set_binge(int on) { binge = on != 0; write_out(); }
