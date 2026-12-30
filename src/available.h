// STREAM AVAILABILITY ON HOME CARDS (Roro, 2026-12-06): "show before even
// clicking on a poster that it's available to watch, and in which resolution,
// through my addons ... most important is to know early if it's out on any
// streaming platform or not."
//
// Every Home card (see PRELOADING below) has its id asked of every source
// addon once, in the background, with the same reentrant query
// the channel prefetch uses (addons_query). The answer is boiled down to a
// few facts (best resolution, Dolby Vision / HDR, the streaming service the
// WEB release came from, "only cinema rips") and cached by id, so the badge
// stays on that card and the addons are asked again only when the entry
// expires. Lookups start only while the focus rests, and a real source search
// (opening a title, Play) always wins: lookups in progress are dropped
// (avail_yield).
#ifndef NV_AVAILABLE_H
#define NV_AVAILABLE_H
#include <SDL2/SDL.h>
#include "catalog.h"

#define AVAIL_WAIT_MS 300u

enum { AVAIL_NOTHING = 0, AVAIL_FETCHING, AVAIL_HAS, AVAIL_NO, AVAIL_SO_CAM };

typedef struct {
  int state;      // DISP_*
  int height_px;      // best resolution among the real (non-cam) sources
  int dv, hdr;     // some real source has Dolby Vision / HDR
  int sources;      // how many real sources
  char service[16];// streaming service of a WEB release ("Netflix"), or ""
} AvailInfo;

// The id asked of the addons for a card: "tt123" for a movie, "tt123:S:E" for
// a series (the card's own episode, e.g. the Continue watching "next episode",
// else S1E1 = "is the show out at all"). "" for cards that are not movie/series.
void avail_id(const CatItem *ci, char *dst, size_t n);

// PRELOADING THE WHOLE HOME (Roro, 2026-12-07: "seeing labels being loaded
// in is a sign of bad design"). Every Home row is checked in the background,
// nearest to the focus first, and a row shows its badges only once all of
// its cards are answered, with one fade-in for the row (home.c).
//
// Each round: avail_wants_candidates says whether to offer cards now (the focus
// `sig` rested AVAIL_WAIT_MS, a lookup slot is free, at most every 250 ms, no
// real source search running); if so the Home calls avail_candidate for its
// cards with a priority (lower = sooner) and then avail_step, which starts the
// best ones without a fresh answer, AVAIL_JOBS at a time. Answers are kept
// on disk (disponivel.txt), so after a restart the rows are ready at once.
int  avail_wants_candidates(Uint32 now, int sig);
// The same with the badges setting off too: Tonight needs its answers either way.
int  avail_wants_lookups(Uint32 now, int sig);
void avail_candidate(const CatItem *ci, int prio);
void avail_step(void);

// 1 when this card has an answer (any, even "no addon answered"), or cannot
// be checked at all (no id, not movie/series, setting off).
int  avail_answered(const CatItem *ci);

// What is known about this card now (no network). Returns info.estado.
int  avail_info(const CatItem *ci, AvailInfo *out);

// CAN IT BE WATCHED TONIGHT AT ALL? 1 = there are sources, 0 = there are none (or the film is
// only in cinemas), -1 = not known yet. Whatever the badges setting says, and also from an
// answer of days ago: a film without sources yesterday is not offered today before somebody
// has looked again. For a row that promises something to watch (tonight.c).
int  avail_watchable(const CatItem *ci);

// Draws the badges at the card's top-left corner, at opacity `alfa` (the
// row's fade-in). Resolution and service on every card; `foco` 0..1 adds
// DV/HDR after them on the focused one.
void avail_draw(const CatItem *ci, float x, float y, float maxW, float focus, float alpha);

// A real source search is going to the network: drop the lookup in progress.
void avail_yield(void);
#endif
