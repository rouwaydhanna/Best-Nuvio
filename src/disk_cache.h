#ifndef NV_DISK_CACHE_H
#define NV_DISK_CACHE_H
#ifndef __EMSCRIPTEN__
#include <stdint.h>
/* The caller serializes writes/pruning. Only hash.ext files go into pruning. */
typedef int (*NvCacheProtected)(const char *path_str, void *ctx);
long nv_cache_prune(const char *dir, long *total, long entry, long ceiling,
                   uint64_t fallback, int force, NvCacheProtected protected, void *ctx);
#endif
#endif
