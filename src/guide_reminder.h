// THE PROGRAM REMINDER NOTICE, on any screen (home, detail, player, guide).
// The list lives in reminder.h; here are the clock, the card and its keys.
//
// CARD: "<Program> starts now on <Channel>" with Watch and Dismiss, in the top
// corner, above everything. Disappears on its own after GLEM_CARD_MS. While
// it is up, LEFT/RIGHT/OK/Back are its own — the rest pass through.
// ALREADY WATCHING THE CHANNEL (full screen, strip or guide preview): only a
// short notice, with no buttons and not grabbing any key.
//
// CLOCK: glem_step checks the list at most once per second, without
// allocating anything.
#ifndef NV_GUIDE_REMINDER_H
#define NV_GUIDE_REMINDER_H
#include <SDL2/SDL.h>

#define GLEM_CARD_MS 15000u
#define GLEM_SHORT_MS   4500u

void glem_step(float dt, Uint32 now);
int  glem_event(const SDL_Event *e);   // 1 = consumiu
void glem_draw(Uint32 now);
int  glem_card_is_open(void);
// Short one-line notice (setting/cancelling a reminder in the guide uses this).
void glem_notice_short(const char *text);
// "Assistir" (Watch) on the card: the app consumes it and plays the channel
// (id in `id`).
int  glem_asked_watch(char *id, size_t size, char *name_str, size_t sizeName,
                         char *base, size_t sizeBase);
// For the capture (tests/guia_shot): builds the card as if the reminder came due.
void glem_test_card(const char *title_text, const char *channel, int short_);

#endif
