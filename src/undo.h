// UNDO (1.8.0): taking a title out of Continue Watching or out of the saved
// list, or giving up on a show, happens at once on screen, and for a few seconds a pill offers it back.
//
// WHAT WAITS IS THE NETWORK. The local change is made by the caller right away;
// the removal on Trakt/Simkl/the account only leaves when the pill goes away. So
// an undo has nothing to repair out there: the title never left Trakt, and keeps
// its date and place there.
//
// CH+ (or BLUE) is the key, the same pair the notices toast answers to. OK and
// the arrows stay with the screen: the person goes on browsing while it is up.
//
// Main thread only, except for the requests, which leave on their own thread.
#ifndef NV_UNDO_H
#define NV_UNDO_H
#include <SDL2/SDL.h>

enum { UNDO_TRAKT = 1, UNDO_SIMKL = 2 };   // where an unsave still has to go

// Call AFTER the local removal. `key` is the prog_key of the record.
void undo_offer_resume(const char *imdb, const char *key);
void undo_offer_drop(const char *imdb);       // a show given up on (dropped.h)
void undo_offer_unsave(const char *imdb, const char *kind, int dests);
// The person saved the title again by hand: the waiting removal is dropped.
void undo_forget(const char *imdb);

int  undo_event(const SDL_Event *e);   // 1 = consumed
void undo_update(float dt, Uint32 now);
void undo_draw(Uint32 now);
void undo_flush(void);                 // leaving: sends what was waiting
#endif
