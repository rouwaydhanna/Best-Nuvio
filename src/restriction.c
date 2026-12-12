#include "restriction.h"
#include "data.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Labels are the Portuguese keys of the i18n table, translated where drawn.
const char *RESTRICTION_LABELS[RESTRICTION_N] = {
  "No limit", "All ages", "Up to 10", "Up to 12", "Up to 14", "Up to 16"
};
static const int AGE_MAX[RESTRICTION_N] = { 99, 0, 10, 12, 14, 16 };

static int profileCurrent = 1, limit;

static void nameFile(char *dst, size_t size, int profile) {
  snprintf(dst, size, "restricao-p%d.txt", profile > 0 ? profile : 1);
}

void restriction_load(int profile) {
  char name_str[40];
  profileCurrent = profile > 0 ? profile : 1;
  nameFile(name_str, sizeof name_str, profileCurrent);
  char *s = data_read(name_str);
  limit = s ? atoi(s) : 0;
  if (limit < 0 || limit >= RESTRICTION_N) limit = 0;
  free(s);
}

int restriction_limit(void) { return limit; }

void restriction_set(int idx_) {
  char name_str[40], buf[16];
  if (idx_ < 0 || idx_ >= RESTRICTION_N) idx_ = 0;
  limit = idx_;
  nameFile(name_str, sizeof name_str, profileCurrent);
  snprintf(buf, sizeof buf, "%d\n", limit);
  data_write(name_str, buf);
}

int restriction_age(const char *cert) {
  char c[16];
  size_t n = 0;
  if (!cert) return -1;
  while (*cert == ' ') cert++;
  for (; *cert && n + 1 < sizeof c; cert++) c[n++] = (char)toupper((unsigned char)*cert);
  while (n && c[n-1] == ' ') n--;
  c[n] = 0;
  if (!n) return -1;
  // Named ratings: US film and TV, UK, Brazil.
  static const struct { const char *name_str; int age; } T[] = {
    { "G", 0 }, { "PG", 10 }, { "PG-13", 13 }, { "R", 17 }, { "NC-17", 18 },
    { "TV-Y", 0 }, { "TV-Y7", 7 }, { "TV-G", 0 }, { "TV-PG", 10 },
    { "TV-14", 14 }, { "TV-MA", 17 }, { "U", 0 }, { "12A", 12 },
    { "L", 0 }, { "AL", 0 }, { "LIVRE", 0 }, { "ER", 10 }, { "NR", -1 }, { "UNRATED", -1 },
  };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcmp(c, T[i].name_str)) return T[i].age;
  // Numeric ratings ("16", "FSK 12", "A14", "+18", "18+"): the first number.
  for (const char *p = c; *p; p++)
    if (isdigit((unsigned char)*p)) { int v = atoi(p); return v >= 0 && v <= 21 ? v : -1; }
  return -1;
}

int restriction_blocks(const char *cert) {
  int age;
  if (!limit) return 0;
  age = restriction_age(cert);
  return age >= 0 && age > AGE_MAX[limit];
}
