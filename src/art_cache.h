#ifndef NV_CACHE_ART_H
#define NV_CACHE_ART_H

#include <stddef.h>

/* Variants are deliberately part of the key. A small backdrop is not a valid
 * answer for a hero request, even when both requests came from the same URL. */
enum NvCacheArtVariant {
  NV_CACHE_ART_SMALL = 1,
  NV_CACHE_ART_MEDIUM = 2
};

enum NvCacheArtGroup {
  NV_CACHE_ART_GROUP_GLOBAL = 0,
  NV_CACHE_ART_GROUP_HOME = 1,
  NV_CACHE_ART_GROUP_PROFILE = 2
};

typedef struct NvCacheArtStats {
  long items;
  long bytes;
  /* Number of essential images currently stored in the backend. */
  long essentials;
  /* Number of unique essential images requested by active groups. */
  long essentials_expected;
  long hits;
  long misses;
  long recordings;
  long failures;
} NvCacheArtStats;

/* Opens the independent browser store. This is non-blocking. */
void art_cache_start(void);

/* Worker-only synchronous facade over an asynchronous IndexedDB read.
 * On hit, *bytes is malloc'ed and belongs to the caller. */
int art_cache_fetch(const char *url, int variant_one,
                     unsigned char **bytes, long *n);

/* Copies the compressed response and queues an asynchronous write. The caller
 * may free `bytes` as soon as this function returns. */
void art_cache_save(const char *url, int variant_one,
                      const unsigned char *bytes, long n, int essential_one);
/* Drops a cached body after the real image decoder rejects it. */
void art_cache_invalidate(const char *url, int variant_one);

/* Essential/in-use flags are metadata only; bodies are never hydrated. */
void art_cache_mark(const char *url, int variant_one, int essential_one, int emUse);
/* Scoped pins let independently published Home and profile mural snapshots
 * coexist. A profile/account switch should clear every group first. */
void art_cache_mark_group(int group2, const char *url, int variant_one,
                            int essential_one, int emUse);
void art_cache_clear_refs_group(int group2);
/* Clears only transient in-use pins before publishing a new catalogue view.
 * Essential/configured pins remain protected. */
void art_cache_clear_use(void);
/* Starts a fresh essential set. Call before republishing a profile/config
 * snapshot, then mark the resources that remain essential. */
void art_cache_clear_refs(void);

/* Refreshes the published inventory asynchronously. The next read of `out`
 * returns the most recently published values. */
void art_cache_stats_request(void);
void art_cache_stats(NvCacheArtStats *out);

/* Runtime quota for this independent store. Default is 48 MiB on Tizen. */
void art_cache_limit_bytes(long bytes);

/* Native cache keeps its existing tex_cache/cachedisco store. These hooks
 * report that store's events and let its existing pruning callback protect
 * URLs marked essential or in use. */
#ifndef __EMSCRIPTEN__
void art_cache_native_hit(void);
void art_cache_native_miss(void);
void art_cache_native_recording(int success);
void art_cache_native_inventory(long items, long bytes, long essentials_present);
void art_cache_native_configure_dir(const char *dir);
long art_cache_native_essentials_expected(void);
int art_cache_native_essential(const char *path);
int art_cache_native_protected(const char *url);
/* In-memory index of the folder (name -> bytes, last use). Read from disk once
 * per session (construir, on a background thread); afterwards it only changes through these
 * records. None of these functions does I/O with a lock held. */
#include <stdint.h>
#include "disk_cache.h"
void art_cache_native_index_build(void);
int art_cache_native_index_ready(void);
void art_cache_native_index_register(const char *path, long bytes);
void art_cache_native_index_remove(const char *path);
void art_cache_native_index_play(const char *path);
long art_cache_native_index_bytes(void);
/* Same policy as nv_cache_prune, without sweeping the folder. 0 if the index is not
 * ready yet or another prune is running. */
long art_cache_native_prune(long entry, long ceiling, uint64_t fallback, int force,
                            NvCacheProtected protected, void *ctx);
#endif

#endif
