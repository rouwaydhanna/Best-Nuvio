// THE PLAYER'S CONTROLS, 2.1 (Roro, 2026-12-23: "the design of the player is a bit
// boring, just thin and small white and black text").
//
// Playing, there is only the film. Its controls are a bar in the film's own colors
// (film_light.h) with a Roroflix eye on it, the time left in figures that read from the
// sofa, and six words, each with what it is set to: Episodes, Cast, Subtitles, Audio,
// Source, Picture. DOWN opens the row of cards of a word; Left and Right on the words
// change the row. Left and Right with the row closed seek.
//
// player.c keeps what is playing and what every key does to it. It tells this module
// what is going on (DeckNow) and does what a card asks for (DeckAsk). Live channels and
// "Round buttons" in Settings keep the controls drawn in player.c.
#ifndef NV_DECK_H
#define NV_DECK_H
#include "catalog.h"
#include <SDL2/SDL.h>

typedef struct {
  const CatItem *c;      // the title playing
  int idx;               // and its place in the catalog, for the episodes
  int season, episode2;  // 0 = a film
  const char *line;      // "S1E3 · Name"
  double pos, dur;       // `pos` is the moment being chosen while seeking
  double from;           // where that began
  int playing;
  int seeking;           // the seek view is up
  int up;                // the controls are wanted on screen
  const char *skip;      // what the pill offers, translated ("Skip intro"), or NULL
  float skipFill;        // how much of that has already run, 0..1
  int skipCredits;       // it belongs to the credits: only there with the controls
  char info[4][120];     // technical information, "" = off
} DeckNow;

// What a card or a click asks the player for.
enum { DECK_NOTHING, DECK_DONE, DECK_CLOSE, DECK_EPISODE, DECK_QUEUE, DECK_SOURCE, DECK_SOURCES, DECK_TRACKS,
       DECK_SHAPE, DECK_START_OVER, DECK_INFO, DECK_PLAY, DECK_SEEK, DECK_SKIP, DECK_WAKE };
typedef struct { int what, season, episode2, source; double sec; char imdb[32]; } DeckAsk;

void  deck_reset(void);                          // another title, or the player closed
void  deck_row_open(const DeckNow *n);
void  deck_row_close(void);
int   deck_row_is_open(void);
DeckAsk deck_key(SDL_Keycode k, const DeckNow *n);   // with a row open: every key is the row's
DeckAsk deck_clicked(void);                      // what the pointer asked for, once
void  deck_update(float dt, Uint32 now, const DeckNow *n);
void  deck_veil(float a);                        // under the subtitles
void  deck_draw(Uint32 now, const DeckNow *n, float a, float screen);
void  deck_toast(const char *text, float a);
float deck_subtitle_top(void);                   // the subtitles stay above this line
const char *deck_word(void);                     // the open row's word in English, "" = none
#endif
