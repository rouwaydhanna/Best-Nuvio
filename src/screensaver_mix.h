// WHAT THE SCREENSAVER SHOWS NEXT, pure: no catalog, no clock, no files. Lives
// apart from screensaver.c so tests/screensaver_mix.c can play weeks of it.
//
// Roro, 2026-12-25: "it's showing the same titles and repeat". The Mix put
// Continue Watching and the list first, every single time it started, so the
// Home rows were hardly ever reached; and it forgot what it had shown as soon
// as a key was pressed.
//
// Now it remembers (screensaver.c keeps the memory on disk, so also after the
// TV was off), and three rules decide the order:
//   1. a title never shown goes before one that was;
//   2. among the ones that were, the longest unseen go first, loosely: enough
//      chance that the second time around is not a rerun of the first, never so
//      much that a title comes back before about two thirds of the others;
//   3. neighbors differ: not two in a row from the same row, nor of the same
//      genre, while there is something else to put between them.
#ifndef NV_SCREENSAVER_MIX_H
#define NV_SCREENSAVER_MIX_H
#include <stdint.h>

typedef struct {
  uint64_t key;     // the title, for the memory (mix_key)
  uint64_t id;      // its id without season and episode (mix_id)
  uint32_t genre;   // 0 = unknown
  int group;        // where it comes from: Continue Watching, the list, a Home row
  int imdb;         // the id is IMDb's
  int ref;          // the caller's own index
} MixItem;

// The same film can come as "tt1" from one place and "tmdb:2" from another, so
// the memory goes by name and kind; the id is used when there is no name.
uint64_t mix_key(const char *title, const char *kind, const char *id);
// "tt1:2:5" and "tt1" are one show; so are "tmdb:7:1:1" and "tmdb:7".
uint64_t mix_id(const char *id);
uint32_t mix_genre(const char *genre);

// Adds `m` unless the title is already in. Returns the new count.
int  mix_add(MixItem *v, int n, int max, MixItem m);
// Puts v in the order to be shown. `seen` is the memory, oldest first.
void mix_order(MixItem *v, int n, const uint64_t *seen, int nSeen);
// Writes in the memory that `key` was shown just now. When full, the oldest
// is forgotten. Returns the new count.
int  mix_seen(uint64_t *seen, int n, int max, uint64_t key);

#endif
