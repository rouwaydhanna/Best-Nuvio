// WHAT TELLS ONE SOURCE FROM ANOTHER, in words, for the source cards of the player
// (deck.c). Roro, 2026-12-23: "Source selection from player should include more info":
// three cards in a row said "4K, HDR" and differed only by their size.
//
// Each line is a list, what matters most first and ", " between: whoever draws it takes
// parts off the end until it fits (source_card_shorten). A line with nothing known is "".
#ifndef NV_SOURCE_CARD_H
#define NV_SOURCE_CARD_H
#include "streams.h"

typedef struct {
  char size[24];       // "18.4 GB"
  char picture[96];    // "Dolby Vision, Blu-ray remux, FLUX": the light, where it is from, who made it
  char sound[128];     // "Dolby Atmos 7.1, English, Italian"
  char soundShort[96]; // "Dolby Atmos 7.1, English +1", for when that does not fit
  char people[64];     // "152 seeders", "Not cached yet, 3 seeders"
  char state[40];      // "Not cached yet" alone, "" when there is nothing to say
  char seeds[24];      // "152 seeders" alone, "" when the add-on gives no number
  unsigned seedsHealth;
  char addon[48];      // "Torrentio TB"
  unsigned health;     // 0xRRGGBB of the dot before `people`
} SourceCard;

void source_card(const Stream *s, SourceCard *c);
// The same for source `i` of the list, worked out once: it reads through the whole text.
const SourceCard *source_card_of(int i);
// Takes off the last part of a list. 0 when only one is left.
int  source_card_shorten(char *list);
// Who made the release: "Film.2024.2160p.WEB-DL.H.265-FLUX.mkv" is by FLUX. "" when the
// name does not say.
void source_card_group(const char *file, char *dst, unsigned size);
#endif
