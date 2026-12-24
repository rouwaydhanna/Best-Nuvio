// WHERE DO I KNOW THEM FROM (Roro, 2026-12-24). A familiar face in the cast, and under the
// name "Seen in Modern Family": the title of theirs that has been watched here, out of the
// watched history (Trakt's, see trakt_watched.h) and what TMDB says the person has acted in.
//
// A line is only there when it is true. A film was watched or not; of a show that was
// watched to its latest episode every actor was seen; of one watched in part TMDB is asked
// for the person's own episodes, and one of those has to be among the watched ones.
//
// Of several the most memorable one is told: a leading part or many episodes before a small
// part, then what more people know. Never the title on screen, and a film where they play
// the same character (the one before in its series) only when there is nothing else.
//
// People are asked about when they are drawn, three at a time, and kept until 64 others
// took their place. Everything here may be called every frame.
#ifndef NV_KNOWN_FROM_H
#define NV_KNOWN_FROM_H
#include "catalog.h"

typedef struct { char title[120]; int voice; } KnownFrom;   // `voice`: only heard in it
// `person` is a TMDB number, `now` the title on screen, `role` who they play in it. 1 when
// `out` says something, 0 while nothing is known. Any thread.
int known_from(long person, const CatItem *now, const char *role, KnownFrom *out);
// The same in words, "" = nothing to say. Of the draw thread: the text lasts until the next call.
const char *known_from_text(long person, const CatItem *now, const char *role);

// HAS THIS TITLE BEEN WATCHED? For the marks in somebody's list of titles. `kind` is TMDB's
// ("movie", "tv"). 2 = yes, 1 = only some episodes of the show (how many in `episodes`,
// which may be NULL), 0 = no.
int known_seen(const char *kind, long tmdb, int *episodes);
// "Watched", "12 episodes watched" or "". Of the draw thread, like the other one.
const char *known_seen_text(const char *kind, long tmdb);
// In which episodes a TMDB credit (/credit/{id}) says somebody is: a guest's one by one,
// whoever belongs to the show by season (episode 0). Returns how many. Pure, for tests.
typedef struct { short season, episode2; } KnownPlace;
int known_places_read(const char *json, KnownPlace *out, int max);
void known_refresh(void);     // counts the watched shows now, if they changed. Not for the draw thread
#endif
