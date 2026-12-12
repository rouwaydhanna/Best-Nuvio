// Guide program reminders — see reminder.h.
#include "reminder.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Reminder list[REMINDER_MAX];
static int      n, profileLoaded = -1;

static void nameFile(char *dst, size_t size, int profile) {
  snprintf(dst, size, "guia-lembretes-p%d.txt", profile > 0 ? profile : 1);
}

// Tab and line break are the file's separators: they cannot get into
// the fields (an XMLTV title can carry anything).
static void copyField(char *dst, size_t size, const char *src) {
  size_t k = 0;
  if (!src) src = "";
  for (; *src && k + 1 < size; src++)
    dst[k++] = (*src == '\t' || *src == '\n' || *src == '\r') ? ' ' : *src;
  dst[k] = 0;
}

size_t reminder_text(char *dst, size_t size) {
  size_t k = 0;
  int i;
  if (!dst || !size) return 0;
  dst[0] = 0;
  for (i = 0; i < n && k + 1 < size; i++) {
    int w = snprintf(dst + k, size - k, "%lld\t%lld\t%d\t%s\t%s\t%s\t%s\n",
                     (long long)list[i].ini, (long long)list[i].end_pos, list[i].notified,
                     list[i].channel, list[i].name_str, list[i].title_text, list[i].base);
    if (w < 0 || (size_t)w >= size - k) { dst[k] = 0; break; }
    k += (size_t)w;
  }
  return k;
}

int reminder_of_text(const char *t) {
  const char *p = t;
  n = 0;
  while (p && *p && n < REMINDER_MAX) {
    const char *endLine = strchr(p, '\n');
    char line[1200], *field[7];
    size_t len = endLine ? (size_t)(endLine - p) : strlen(p);
    int k = 0;
    char *q;
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, p, len); line[len] = 0;
    p = endLine ? endLine + 1 : p + len;
    q = line;
    while (k < 7) {
      field[k++] = q;
      q = strchr(q, '\t');
      if (!q) break;
      *q++ = 0;
    }
    if (k < 6) continue;   // broken line: skip it, do not bring down the list
    { Reminder *l = &list[n];
      memset(l, 0, sizeof *l);
      l->ini = (time_t)strtoll(field[0], NULL, 10);
      l->end_pos = (time_t)strtoll(field[1], NULL, 10);
      l->notified = atoi(field[2]);
      copyField(l->channel, sizeof l->channel, field[3]);
      copyField(l->name_str, sizeof l->name_str, field[4]);
      copyField(l->title_text, sizeof l->title_text, field[5]);
      copyField(l->base, sizeof l->base, k > 6 ? field[6] : "");
      if (l->channel[0] && l->ini > 0 && l->end_pos > l->ini) n++; }
  }
  return n;
}

static void write_out(void) {
  char name_str[48];
  // 64 reminders x ~1 KB in the worst case (base of 600): fits comfortably.
  static char buf[REMINDER_MAX * 1100];
  if (profileLoaded < 0) return;
  nameFile(name_str, sizeof name_str, profileLoaded);
  reminder_text(buf, sizeof buf);
  data_write(name_str, buf);
}

void reminder_load(int profile) {
  char name_str[48], *t;
  n = 0;
  profileLoaded = profile;
  nameFile(name_str, sizeof name_str, profile);
  t = data_read(name_str);
  if (!t) return;
  reminder_of_text(t);
  free(t);
}

int reminder_profile(void) { return profileLoaded; }
int reminder_n(void) { return n; }
const Reminder *reminder_item(int i) { return (i >= 0 && i < n) ? &list[i] : NULL; }

int reminder_find(const char *channel, time_t ini, const char *title_text) {
  int i;
  if (!n || !channel || !title_text) return -1;
  for (i = 0; i < n; i++) {
    time_t d = list[i].ini > ini ? list[i].ini - ini : ini - list[i].ini;
    if (d <= REMINDER_TOLERANCE_S && !strcmp(list[i].channel, channel) &&
        !strcmp(list[i].title_text, title_text))
      return i;
  }
  return -1;
}

int reminder_toggle(const char *channel, const char *name_str, const char *title_text,
                      const char *base, time_t ini, time_t end_pos) {
  int i = reminder_find(channel, ini, title_text);
  if (i >= 0) {
    memmove(&list[i], &list[i + 1], sizeof(Reminder) * (size_t)(n - i - 1));
    n--;
    write_out();
    return 0;
  }
  if (n >= REMINDER_MAX) return -1;
  { Reminder *l = &list[n];
    memset(l, 0, sizeof *l);
    copyField(l->channel, sizeof l->channel, channel);
    copyField(l->name_str, sizeof l->name_str, name_str);
    copyField(l->title_text, sizeof l->title_text, title_text);
    copyField(l->base, sizeof l->base, base);
    l->ini = ini; l->end_pos = end_pos > ini ? end_pos : ini + 60;
    n++; }
  write_out();
  return 1;
}

void reminder_adjust(int i, time_t ini, time_t end_pos) {
  if (i < 0 || i >= n) return;
  if (list[i].ini == ini && list[i].end_pos == end_pos) return;
  list[i].ini = ini;
  list[i].end_pos = end_pos > ini ? end_pos : ini + 60;
  write_out();
}

int reminder_prune(time_t now) {
  int i, w = 0, took_out;
  for (i = 0; i < n; i++)
    if (list[i].end_pos > now) { if (w != i) list[w] = list[i]; w++; }
  took_out = n - w;
  n = w;
  if (took_out) write_out();
  return took_out;
}

int reminder_expired(time_t now) {
  int i;
  for (i = 0; i < n; i++)
    if (!list[i].notified && now >= list[i].ini - REMINDER_PRECEDES_S &&
        now < list[i].end_pos)
      return i;
  return -1;
}

void reminder_mark_notified(int i) {
  if (i < 0 || i >= n || list[i].notified) return;
  list[i].notified = 1;
  write_out();
}

void reminder_forget_all(void) {
  int p;
  for (p = 1; p <= 8; p++) {
    char name_str[48];
    nameFile(name_str, sizeof name_str, p);
    data_erase(name_str);
  }
  n = 0; profileLoaded = -1;
}
