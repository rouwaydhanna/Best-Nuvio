// SORTING OF "CONTINUE WATCHING" (issue #127).
//
// Settings -> Continue watching -> Sorting has always existed (AJ_CW_ORDER,
// the account's `continueWatchingSortMode` key), but NOBODY read
// settings_cw_order(): the three choices gave the same row. "Split
// upcoming" promised a row of upcoming episodes that never showed up.
//
// THE RULE IS THE WEB'S (NuvioWeb 0.3.38, js/ui/screens/home/homeScreen.js):
//   sortContinueWatchingItemsForDisplay (line 1771) and
//   partitionContinueWatchingRows (line 1817).
// There an item is "future" when it is NEXT UP (isNextUp) and the episode has not yet
// aired (hasAired === false, which resolveNextUpReleaseState takes from the
// premiere date: `released <= Date.now()`; with no date, it counts as aired).
//
//   default          -> most recent first, and that is all.
//   streaming_style  -> the aired ones (in progress and "up next" that have already
//                       aired) by most recent; THEN the future ones, by premiere
//                       date, nearest first.
//   split_upcoming   -> the same list, but the future ones leave the row and become
//                       a row of their own right below ("Proximos", the web's
//                       `upcoming_section`, title upcoming_section_title).
//
// Note that streaming_style and split_upcoming give the SAME order: the web assembles
// [...main, ...upcoming] in both. The difference is only where the future ones appear.
//
// WHAT THE NATIVE APP CALLS "UP NEXT" is the progress-0 item that Trakt (through
// history) or Simkl (next_to_watch) sent as the next episode —
// trakt_e_a_follow/simkl_e_a_follow. THE PREMIERE DATE comes from the episode's `released` in
// Cinemeta's meta, read in trakt.c in the same GET that already confirmed
// the episode exists; it lives in a side table here, and not in the CatItem,
// because sizeof(CatItem) is the disk cache's header.
//
// A module with no dependency on network, SDL or catalog: the rule runs in a
// host test (tests/cw_order.sh) the same way it runs on the TV.
#ifndef NV_CW_ORDER_H
#define NV_CW_ORDER_H
#include <limits.h>
#include <stddef.h>

// The values of AJ_CW_ORDER, in the order of V_CW_ORDER/W_CW_ORDER in settings.c.
enum { CWO_DEFAULT = 0, CWO_STREAMING = 1, CWO_SPLIT = 2 };

// "The date is not known". LLONG_MIN for the same reason as NEXT_NO_DATA: 0 is
// a legitimate date (1/1/1970).
#define CWO_NO_DATA LLONG_MIN

// A candidate of the row, already in the order by instant (most recent first)
// that montarContinuar gave. Only what the rule needs.
typedef struct {
  int aFollow;          // 1 = "a seguir" (progresso 0, proximo episodio)
  long long premiereMs;  // the episode's premiere, CWO_NO_DATA if unknown
} CwoItem;

// 1 when the item is future: "up next" with a known premiere that is AFTER now.
// With no date it counts as aired, like the web's `hasAired !== false`.
int cwo_future(const CwoItem *it, long long nowMs);

// 1 when the next episode came out together with one that has been watched: both dated within
// three hours. A date is often only announced, or some hours off: Harry Potter's first two
// episodes came out together, and with the first one watched the second still had hours to go,
// so it stayed out of Tonight (Roro, 2026-12-25). What could be watched is out.
int cwo_same_release(long long watchedMs, long long nextMs);

// Reorders `perm` (indices into `v`, which arrive in the order by instant) according to the
// mode. Stable: within each group the entry order is kept, and the
// future ones go by premiere (tie: entry order). Returns how many items
// stayed in the main part — the rest, from perm[principal] onward, are the
// future ones. In default mode nothing moves and the return is `n`.
int cwo_sort(const CwoItem *v, int n, int mode, long long nowMs, int *perm);

// THE ROW'S CUT with future ones. `principal` aired and `nFut` future, in the
// order of cwo_sort, fit in `max` places: returns in *nMain how many
// aired stay (the first ones) and in *nFuture how many future (the ones with the
// nearest premiere).
//
// WHY THERE IS A RESERVE (Brothers, C9, 24/09): the cut was a simple slice of the
// list [aired..., future...], and the owner's row has 22 candidates for
// 12 places — the future ones, always at the end, were ALWAYS the ones cut. "Split
// upcoming" and "Streaming style" changed nothing: the episode that had not yet aired
// vanished from the screen instead of going to the end or to "Proximos episodios". The
// web does not have this problem because its slice is 300 (CW_MAX_VISIBLE_ITEMS);
// here the row is 12, so the future ones get up to a third of it (minimum 1).
// A place the future ones do not use goes to the aired ones, and vice versa.
void cwo_cut(int main_, int nFut, int max, int *nMain, int *nFuture);

// --- Premiere dates (written by trakt.c, read by discovery.c) --------------
// `id` is the composite "tt123:2:5". Called from several decoration threads at the
// same time; protected by a lock.
void      cwo_mark_premiere(const char *id, long long ms);
long long cwo_premiere(const char *id);   // CWO_NO_DATA if not recorded

// --- Who is in the future row (written by discovery.c, read by the home) ----
// montarContinuar decides ONCE who is future and publishes the ids here before
// publishing the row; the home only asks. Two decisions (one in the assembly, another
// in the draw) could disagree at the turn of the premiere.
void cwo_publish_future(const char *const *ids, int n);
int  cwo_e_future(const char *id);
// Goes up when the SET changes. The home puts it in the rows' hash: the published
// list may be identical (same ids, same order) and only the split change —
// a premiere that passed, for example —, and without this term the guard in
// syncRows thought nothing had changed.
unsigned cwo_revision(void);

// --- The future card's label ------------------------------------------------
// The "Proximos episodios" card said "A seguir", just like the episode that has already
// aired and can play now — and the hero, "A SEGUIR" (owner's C9, Brothers
// S1E6, 24/09). The future one says WHEN: "Estreia 21 out" / "Airs Oct 21".
// This is only the date: "21 out" (PT) / "Oct 21" (EN), with the year when it is not
// `nowMs`'s ("21 out 2027" / "Oct 21, 2027"); `maiusc` for the hero
// ("21 OUT"). Day by UTC calendar. Returns 0, with dst empty, without a date.
int cwo_data_short(long long premiereMs, long long nowMs, int english, int upper,
                   char *dst, size_t cap);

#endif
