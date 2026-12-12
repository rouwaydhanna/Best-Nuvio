#include "cat_order_cache.h"
#include "cat_order.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_NAME_FMT "home-catalog-settings-p%d.json"
#define CACHE_PROFILES 8

static int profileSafe(int profile) {
  return profile >= 1 && profile <= CACHE_PROFILES;
}

static int nameCache(char *dst, size_t size, int profile) {
  if (!dst || !size || !profileSafe(profile)) return 0;
  snprintf(dst, size, CACHE_NAME_FMT, profile);
  return 1;
}

// Reads a short line of the envelope. The JSON body starts after the third
// line, and stays intact for cat_order_read to interpret — we do not duplicate here
// the RPC's contract.
static const char *line(const char *p, char *dst, size_t size) {
  const char *end_pos;
  size_t n;
  if (!p || !dst || size < 1) return NULL;
  end_pos = strchr(p, '\n');
  if (!end_pos) return NULL;
  n = (size_t)(end_pos - p);
  if (n >= size) n = size - 1;
  memcpy(dst, p, n);
  dst[n] = 0;
  return end_pos + 1;
}

int cat_order_cache_load(int profile, const char *user) {
  char name_str[64], owner[256], profileLine[32], expected[32];
  char *file;
  const char *p;
  int changed;

  cat_order_forget();
  if (!nameCache(name_str, sizeof name_str, profile) || !user || !user[0]) return 0;
  file = data_read(name_str);
  if (!file) return 0;

  p = file;
  p = line(p, owner, sizeof owner);
  if (!p || strcmp(owner, "NVCATORDER 1")) { free(file); return 0; }
  p = line(p, owner, sizeof owner);
  if (!p || strncmp(owner, "owner ", 6) || strcmp(owner + 6, user)) {
    free(file);
    return 0;
  }
  p = line(p, profileLine, sizeof profileLine);
  snprintf(expected, sizeof expected, "profile %d", profile);
  if (!p || strcmp(profileLine, expected)) { free(file); return 0; }

  changed = cat_order_read(p);
  free(file);
  if (changed)
    printf("[cat_order] order restored from the local cache (profile %d)\n", profile);
  return changed;
}

int cat_order_cache_write(int profile, const char *user, const char *reply) {
  char name_str[64];
  char *content;
  size_t size;
  int ok;

  if (!nameCache(name_str, sizeof name_str, profile) || !user || !user[0] ||
      !reply || !reply[0] || strchr(user, '\n') || strchr(user, '\r'))
    return 0;
  size = strlen("NVCATORDER 1\nowner \nprofile \n") + strlen(user) +
        20 + strlen(reply) + 1;
  content = (char *)malloc(size);
  if (!content) return 0;
  snprintf(content, size, "NVCATORDER 1\nowner %s\nprofile %d\n%s",
           user, profile, reply);
  ok = data_write(name_str, content);
  free(content);
  if (ok) printf("[cat_order] order saved in the local cache (profile %d)\n", profile);
  return ok;
}

void cat_order_cache_forget(void) {
  char name_str[64];
  int profile;
  for (profile = 1; profile <= CACHE_PROFILES; profile++)
    if (nameCache(name_str, sizeof name_str, profile)) data_erase(name_str);
}
