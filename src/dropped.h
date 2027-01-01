// SHOWS ONE HAS GIVEN UP ON (Roro, 2027-01-01): hold OK on a show, "Drop show", and it stays
// away from everything that suggests something to watch: Continue Watching, Tonight, what is
// coming, the "New episode" tag and the reminders. What was watched, its ratings and the saved
// list are not touched. It is back as soon as it is played again (player.c; not by
// playing on in the corner), saved again or picked in the same menu.
//
// "Remove from Continue Watching" (progress.h) is the small one: it ends with the next episode.
//
// Trakt calls it the same (users/hidden/dropped), so a show dropped on the phone is dropped
// here too, and Trakt takes one back by itself when an episode of it is watched anywhere.
// What is known is kept in dropped-p<N>.txt, so it works without Trakt and with Trakt down;
// what Trakt has not heard of yet goes out when it can.
//
// Ids are the show's, with or without the episode: "tt123", "tt123:1:2", "tmdb:45:1:2". They
// are shows only: ask with a film's "tmdb:45" and the answer is about the show number 45.
// Everything here can be called from any thread.
#ifndef NV_DROPPED_H
#define NV_DROPPED_H

int  dropped_has(const char *id);
// Trakt is told ten seconds later: until then it can be undone without a trace there.
void dropped_add(const char *id);
void dropped_back(const char *id);      // nothing happens when it was not dropped
unsigned dropped_revision(void);        // goes up when a show was dropped or is back

// Once per frame: tells Trakt what waits, when it is time.
void dropped_pump(long nowSec);
// Reads Trakt's list again. Blocks on the network. 0 when it failed; what was known stays.
int  dropped_read(const char *const *cab);
void dropped_reload(void);              // the files were put back from a copy (backup.h)
void dropped_forget(void);              // logout: of every profile

#endif
