// "WHERE WERE WE?" (Roro, 2026-12-24): back at a show after a couple of weeks, a card
// comes before the episode and says what happened in the last one: its picture, its
// description and a few of its scenes. It stands over the player's opening screen, so the
// source is already loading behind it, and it leaves by itself once there was time to
// read it. OK starts at once, Back goes back to where the person came from.
//
//   recap_rules.c    when it comes and which episode it is about (no screen, tests/recap.c)
//   recap_scenes.c   the row of scenes, from Seekr or TMDB
//   recap.c          the card
//
// The film stands still on its first frame until the card goes (video_hold): recap_holds
// is what the player asks. Settings > Playback > Where were we?
#ifndef NV_RECAP_H
#define NV_RECAP_H
#include <SDL.h>

// What the player knows, once per frame while it is open.
typedef struct {
  int idx, season, episode;     // what is about to play
  double resume, dur;           // where it goes on (-1 = asked from the beginning) and its length, in seconds, 0 = not known
  int ready;                    // the source could play right now
  int gone;                     // leaving the player, or there is an error on the screen
} RecapNow;

// A title opens: is it a show that was left alone for long enough? From here on
// recap_holds() may be 1.
void recap_open(int idx);
void recap_close(void);
void recap_update(float dt, Uint32 now, const RecapNow *n);
// 1 while the film has to wait: the card is up, or not decided yet.
int  recap_holds(void);
int  recap_is_open(void);       // the card is up and the keys are its
enum { RECAP_NOT_MINE, RECAP_EATEN, RECAP_LEAVE };
int  recap_event(SDL_Keycode k);
// The film is on the screen: what was left of the card went with the cover.
void recap_seen(void);

float recap_shown(void);        // 0..1, how much of the opening screen it covers
float recap_cover_text(void);   // 1..0, how much is left of the texts on that screen
// The picture that goes under the title's logo, and everything that goes around it.
void recap_draw_back(float a, Uint32 now);
// `status` is what the source is doing ("Finding a source"), NULL once it is there.
void recap_draw(float a, const char *status, Uint32 now);
#endif
