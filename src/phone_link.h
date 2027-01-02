// A SMALL PAGE ON THE HOME NETWORK, for a text too long for a remote (an API key).
//
// WHY IT EXISTS: LG's keyboard hands a paste over through SDL_TEXTINPUT, whose
// text is 32 bytes, and the SDL of these TVs throws the rest away (SDL only
// began to split long texts in 2.0.22). A 72-character key pasted from the
// ThinQ app arrived as its first 31 characters. So the app serves one page itself
// and the phone opens it from a QR code (phone_card.c): paste, send, done.
//
// The text goes from the phone to the TV and nowhere else. The page exists only
// while the card is open, under a random address, and it never shows a text back.
//
// One thread of its own, no SDL and no GL: tests/phone_link.c talks to it with
// plain sockets. All the calls below belong to the app's main thread.
#ifndef NV_PHONE_LINK_H
#define NV_PHONE_LINK_H
#include <stddef.h>

#define PHONE_TEXT_MAX 4096    // a whole message with a link and a login somewhere in it

// What the page says, already in the language of the app.
typedef struct {
  const char *title, *how, *place, *send;   // the form
  const char *wrong;                        // the form again, after a text that was refused
  const char *saved, *savedMore;            // the end
  const char *gone;                         // an address that is not this page's
  const char *again;                        // under "saved": back to the form. NULL = it ends there
  const char *next;                         // instead of "saved": this part. NULL = none
} PhoneWords;

int  phone_link_start(const PhoneWords *w);   // 1 = the page is up; 0 = no network, or no permission
const char *phone_link_address(void);         // "http://192.168.1.20:8410/k7f3qatz"; "" when it is not up
int  phone_link_visited(void);                // a phone has opened the page
// A text the phone sent, once. The phone waits for what the app made of it.
int  phone_link_take(char *dst, size_t size);
void phone_link_answer(int accepted);

// MORE THAN A FORM. A part is served under the page's address ("http://.../k7f3qatz/pick"), as
// the app left it there last; `body` is malloc'ed and belongs to the page from then on. What
// the phone posts to a part comes back from phone_link_sent: the newest only, so a phone
// always sends the whole of what it means. PhoneWords.next: the part that opens by itself
// after a text that was accepted.
#define PHONE_PARTS 6
void phone_link_part(const char *name, const char *type, char *body, size_t n);
int  phone_link_sent(char **body);            // to be freed
int  phone_link_near(void);                   // a phone asked for a part in the last seconds
void phone_link_stop(void);
#endif
