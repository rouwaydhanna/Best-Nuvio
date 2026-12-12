#include "disk_cache.h"
#ifndef __EMSCRIPTEN__
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <unistd.h>

typedef struct { char name_str[256]; long bytes; time_t use; } Entry;
static int image(const char *name_str) {
  const char *p = name_str;
  while (isxdigit((unsigned char)*p)) p++;
  if (p - name_str < 8 || p - name_str > 16) return 0;
  return !strcmp(p, ".jpg") || !strcmp(p, ".jpeg") || !strcmp(p, ".png") ||
         !strcmp(p, ".webp") || !strcmp(p, ".gif");
}
static int order(const void *a, const void *b) {
  const Entry *x = a, *y = b;
  if (x->use != y->use) return x->use < y->use ? -1 : 1;
  return strcmp(x->name_str, y->name_str);
}
long nv_cache_prune(const char *dir, long *total, long entry, long ceiling,
                   uint64_t fallback, int force, NvCacheProtected protected, void *ctx) {
  struct statvfs fs;
  uint64_t free_ = 0, missing = 0;
  int knows = statvfs(dir, &fs) == 0;
  long target = ceiling, erased = 0, freed = 0, counted = 0;
  Entry *list = NULL;
  size_t n = 0, cap = 0, i;
  DIR *d;
  struct dirent *e;
  if (knows) {
    free_ = (uint64_t)fs.f_bavail * fs.f_frsize;
    if (free_ < fallback + (uint64_t)entry) missing = fallback + entry - free_;
  }
  if (!force && *total <= ceiling - entry && !missing) return 0;
  if (*total > ceiling - entry) target = ceiling - ceiling / 4 - entry;
  if (target < 0) target = 0;
  if (force && missing < 32UL * 1024 * 1024) missing = 32UL * 1024 * 1024;
  d = opendir(dir);
  if (!d) return 0;
  while ((e = readdir(d))) {
    char path_str[1024]; struct stat st;
    if (!image(e->d_name)) continue;
    snprintf(path_str, sizeof path_str, "%s/%s", dir, e->d_name);
    if (lstat(path_str, &st) || !S_ISREG(st.st_mode)) continue;
    counted += (long)st.st_size;
    if (n == cap) {
      size_t new2 = cap ? cap * 2 : 256;
      Entry *p = realloc(list, new2 * sizeof *p);
      if (!p) { free(list); closedir(d); return 0; }
      list = p; cap = new2;
    }
    snprintf(list[n].name_str, sizeof list[n].name_str, "%s", e->d_name);
    list[n].bytes = (long)st.st_size; list[n].use = st.st_mtime; n++;
  }
  closedir(d);
  *total = counted;
  if (n > 1) qsort(list, n, sizeof *list, order);
  for (i = 0; i < n && (*total > target || (uint64_t)freed < missing); i++) {
    char path_str[1024];
    snprintf(path_str, sizeof path_str, "%s/%s", dir, list[i].name_str);
    if (protected && protected(path_str, ctx)) continue;
    if (unlink(path_str)) continue;
    *total -= list[i].bytes; freed += list[i].bytes; erased++;
  }
  free(list);
  if (erased) {
    printf("[tex] disk cache pruned: %ld file(s), %.1f MB freed, now %.1f MB\n",
           erased, freed / 1048576.0, *total / 1048576.0);
    fflush(stdout);
  }
  return erased;
}
#endif
