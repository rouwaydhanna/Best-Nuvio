#include "art_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x, msg) do { if (!(x)) { fprintf(stderr, "FAIL: %s\n", msg); return 1; } } while (0)

static void cache_name(const char *url, char *dst, size_t cap) {
  unsigned long h = 2166136261UL;
  const unsigned char *p = (const unsigned char *)url;
  for (; *p; p++) { h ^= *p; h *= 16777619UL; }
  snprintf(dst, cap, "%08lx.jpg", h);
}

int main(void) {
  char dir[] = "/tmp/nuvio-cachearte-XXXXXX", path[512], profilePath[512], name[64], ignored[512];
  const char *home = "https://images.example/home.jpg?sig=private";
  const char *profile = "https://images.example/profile.jpg?sig=private";
  NvCacheArtStats stats;
  FILE *f;

  CHECK(mkdtemp(dir) != NULL, "temporary cache directory");
  art_cache_native_configure_dir(dir);
  art_cache_mark_group(NV_CACHE_ART_GROUP_HOME, home,
                         NV_CACHE_ART_SMALL, 1, 0);
  art_cache_mark_group(NV_CACHE_ART_GROUP_PROFILE, profile,
                         NV_CACHE_ART_MEDIUM, 1, 0);
  art_cache_mark_group(NV_CACHE_ART_GROUP_HOME, "https://images.example/visible.jpg",
                         NV_CACHE_ART_SMALL, 0, 1);
  art_cache_stats(&stats);
  CHECK(stats.essentials_expected == 2, "expected count deduplicates by URL across groups");

  cache_name(home, name, sizeof name);
  snprintf(path, sizeof path, "%s/%s", dir, name);
  f = fopen(path, "wb"); CHECK(f != NULL, "create cached image");
  CHECK(fwrite("jpeg-image", 1, 10, f) == 10, "write cached image"); fclose(f);
  cache_name(profile, name, sizeof name);
  snprintf(profilePath, sizeof profilePath, "%s/%s", dir, name);
  f = fopen(profilePath, "wb"); CHECK(f != NULL, "create profile cached image");
  CHECK(fwrite("jpeg-image", 1, 10, f) == 10, "write profile cached image"); fclose(f);
  cache_name(home, name, sizeof name);
  snprintf(ignored, sizeof ignored, "%s/%s.parcial", dir, name);
  f = fopen(ignored, "wb"); CHECK(f != NULL, "create partial file");
  fputs("partial", f); fclose(f);
  CHECK(art_cache_native_protected(path), "HOME essential pin protects its image");
  CHECK(art_cache_native_essential(path), "essential-present helper resolves native filename");

  art_cache_clear_refs_group(NV_CACHE_ART_GROUP_HOME);
  CHECK(!art_cache_native_protected(path), "clearing HOME keeps no stale pin");
  art_cache_stats(&stats);
  CHECK(stats.essentials_expected == 1, "PERFIL reference survives HOME refresh");
  art_cache_mark_group(NV_CACHE_ART_GROUP_HOME, home,
                         NV_CACHE_ART_SMALL, 0, 1);
  CHECK(art_cache_native_protected(path), "transient use pin protects the file");
  art_cache_clear_use();
  CHECK(!art_cache_native_protected(path), "clearing use removes only transient protection");
  art_cache_stats(&stats);
  CHECK(stats.essentials_expected == 1, "transient clear preserves PROFILE essential");

  art_cache_stats_request();
  for (int i = 0; i < 100; i++) {
    art_cache_stats(&stats);
    if (stats.items == 2 && stats.bytes == 20) break;
    usleep(10000);
  }
  CHECK(stats.items == 2 && stats.bytes == 20,
        "async inventory counts only hash image files and excludes partials");
  CHECK(stats.essentials == 1, "inventory reports stored essential coverage separately");
  art_cache_clear_refs();
  CHECK(!art_cache_native_protected(path), "global account switch clears every group");
  unlink(ignored); unlink(path); unlink(profilePath); rmdir(dir);
  puts("PASS cachearte native scoped retention and image-only inventory");
  return 0;
}
