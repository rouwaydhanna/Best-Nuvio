// What a person takes out of the groups they keep (LiveFilter in live_store.h), and how it is
// written on the disk.
#include "live_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int byKey(const void *a, const void *b) { LiveKey x = *(const LiveKey *)a, y = *(const LiveKey *)b; return x < y ? -1 : x > y; }
static int among(const LiveKey *k, int n, LiveKey key) { return n && bsearch(&key, k, (size_t)n, sizeof *k, byKey) != NULL; }
void live_filter_sort(LiveFilter *f) {
  if (f->nIn) qsort(f->in, (size_t)f->nIn, sizeof *f->in, byKey);
  if (f->nOut) qsort(f->out, (size_t)f->nOut, sizeof *f->out, byKey);
}
void live_filter_free(LiveFilter *f) { free(f->in); free(f->out); memset(f, 0, sizeof *f); }
int live_filter_takes(const LiveFilter *f, int group, LiveKey k, int topic, int once) {
  if (among(f->in, f->nIn, k)) return 1;
  if (!group || f->topics >> topic & 1 || (f->once && once)) return 0;
  return !among(f->out, f->nOut, k);
}
// One word a line: "kind:faith", "once", "+<key>", "-<key>".
void live_filter_read(const char *but, LiveFilter *f) {
  int lines = 0;
  memset(f, 0, sizeof *f);
  for (const char *p = but; p && *p; p++) lines += *p == '\n';
  if (!lines) return;
  f->in = malloc(sizeof *f->in * (size_t)(lines + 1)); f->out = malloc(sizeof *f->out * (size_t)(lines + 1));
  for (const char *p = but; *p; ) {
    char w[32];
    int n;
    while (*p == '\n') p++;
    n = (int)strcspn(p, "\n");
    snprintf(w, sizeof w, "%.*s", n, p);
    if (!strcmp(w, "once")) f->once = 1;
    else if (!strncmp(w, "kind:", 5)) { int t = live_topic_of_word(w + 5); if (t >= 0) f->topics |= 1u << t; }
    else if (w[0] == '+' && f->in) f->in[f->nIn++] = strtoull(w + 1, NULL, 16);
    else if (w[0] == '-' && f->out) f->out[f->nOut++] = strtoull(w + 1, NULL, 16);
    p += n;
  }
  live_filter_sort(f);
}
char *live_filter_write(const LiveFilter *f) {
  size_t n = 0, room = 400 + (size_t)(f->nIn + f->nOut) * 20;
  char *s;
  if (!f->topics && !f->once && !f->nIn && !f->nOut) return NULL;
  if (!(s = malloc(room))) return NULL;
  n += (size_t)sprintf(s, "\n");
  if (f->once) n += (size_t)sprintf(s + n, "once\n");
  for (int t = 0; t < LT_N; t++) if (f->topics >> t & 1) n += (size_t)sprintf(s + n, "kind:%s\n", live_topic_word(t));
  for (int i = 0; i < f->nIn; i++) n += (size_t)sprintf(s + n, "+%016llx\n", f->in[i]);
  for (int i = 0; i < f->nOut; i++) n += (size_t)sprintf(s + n, "-%016llx\n", f->out[i]);
  return s;
}
