// THE BUTTONS OF THE 2.0 TITLE PAGE (Roro, 2026-12-24: "The buttons in the title page
// feel like the design of before 2.0"): the words of the player (deck.h), on the page.
// Each one is a word with what it is set to under it ("Library", "Not saved"), so
// nothing has to be guessed from an icon. The first one plays: it has the pause
// screen's ring, filled as far as the title has been watched.
//
// detail.c decides which words there are and where they stand; this file draws one.
// The colors are the page's own light: film_light_lend() around the drawing.
#ifndef NV_TITLE_WORD_H
#define NV_TITLE_WORD_H
#include "gfx.h"

#define TITLE_WORD_H    84.0f
#define TITLE_WORD_GAP   4.0f
enum { WORD_PLAIN, WORD_READY, WORD_WAIT };      // the sign before what it is set to
typedef struct {
  char word[48], value[128];                     // translated; `value` may be ""
  int  sign;
} TitleWord;

float title_word_w(const TitleWord *w, int plays);
// `id` keeps what each word is saying, 0 to 15: another text fades in after the old one.
// `watched` is 0..1, or negative for a word that does not play. `still` = no movement.
void  title_word_draw(int id, const TitleWord *w, GfxRect r, float focus, float watched, float a, int still);
#endif
