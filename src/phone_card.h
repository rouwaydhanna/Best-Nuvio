// The card with the QR code: scan it, paste a long text on the phone, done.
// The page itself is phone_link.c; what the text is for belongs to whoever opens the card.
#ifndef NV_PHONE_CARD_H
#define NV_PHONE_CARD_H
#include <SDL2/SDL.h>
#include "phone_link.h"

typedef struct {
  const char *title;             // "Seekr key"
  const char *step2;             // what to do on the phone, after scanning
  const char *saved, *savedMore; // the card once the text is in
  const char *notice;            // why the card is here, when it was not asked for. May be NULL
  const char *remove;            // a third button, "Remove key". NULL = there is nothing to remove
  PhoneWords  page;              // the page on the phone
  int (*save)(const char *text); // on the main thread; 1 = accepted
} PhoneCard;

enum { PHONE_NOTHING = 0, PHONE_TYPE, PHONE_REMOVE };   // PHONE_TYPE: "Type it here instead"

// Every text is an English literal and must outlive the card. 0 = this TV cannot show
// the page now (no network): ask for the text in another way.
int  phone_card_open(const PhoneCard *c);
int  phone_card_is_open(void);
void phone_card_event(const SDL_Event *e);
void phone_card_update(float dt);
void phone_card_draw(Uint32 now);      // also while it fades away
int  phone_card_result(void);          // consumed on read
void phone_card_dismiss(void);         // the page behind it is going away
#endif
