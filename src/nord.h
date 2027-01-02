// CHANNELS THAT ONLY OPEN IN THEIR OWN COUNTRY, through Roro's NordVPN.
//
// WHY LIKE THIS: LG lets no app run a VPN for the TV. But Nord's servers are also HTTPS
// proxies (port 89), which is how its browser extension works, and libcurl can send one
// request through one while every other request keeps the normal connection. So only what
// asks for it goes abroad, and each channel can have its own country.
//
// The login is the "service credentials" of a Nord account (Nord Account > NordVPN > Advanced
// settings > Set up NordVPN manually), not the email and password one signs in with. It is
// kept like the other logins (nord.txt), goes to Nord's servers only, after checking that
// they are Nord's, and never to the log or the screen.
#ifndef NV_NORD_H
#define NV_NORD_H

void nord_dir(const char *dirArt);      // where the certificates to check with are; reads nothing yet

// Main thread.
int  nord_ready(void);                  // there is a login
int  nord_login(const char *text);      // as it was pasted, with "Username" and the like around it. 1 = kept; "" forgets it
int  nord_read(const char *text, char *user, char *word, unsigned size);   // the same, without keeping it (64 is enough)

// Any other thread. From nord_through() to nord_direct() what this thread asks for goes through
// a server in `country` ("UK", "SE"). 0 = no login, or Nord has none there. The first one in a
// country takes a request to Nord. nord_next() after a server that does not do: the next one
// is another.
int  nord_through(const char *country);
void nord_next(const char *country);
void nord_direct(void);
int  nord_has(const char *country);     // Nord has servers there; asks nobody

// ALL OF ROROFLIX (Settings > This TV > NordVPN). On: every request goes through a Swedish
// server (net_all in net.h), and what the TV's own player would fetch by itself comes through
// the app (live_relay_way). There is no way back to the normal connection but nord_all_pause:
// when Nord is not to be had, nothing is sent, and the card in nord_down.c says so.
enum { NORD_OFF, NORD_LOOKS, NORD_UP, NORD_DOWN };
enum { NORD_NO_ANSWER = 1, NORD_NO_LOGIN, NORD_REFUSED, NORD_NO_INTERNET, NORD_CANT };
void nord_all(int on);                  // the setting; at the start before the first request
void nord_all_pause(void);              // "Continue without Nord", until the next start
int  nord_all_paused(void);
void nord_all_again(void);              // "Try again", and after a new login
int  nord_all_state(int *why);          // why it is down, one of the above
unsigned nord_all_ups(void);            // how often it came (back) up: what failed meanwhile can be asked for again
int  nord_all_seen(char *country, unsigned size);   // where the world sees us, "SE"; 0 = not known yet
int  nord_all_on(void);                 // any thread: everything goes that way now (or nowhere)

// THE TEST (nord_card.c): the login, the country, and whether the BBC lets us in, one after
// the other. Of each: -1 = not known yet, 0 = no, 1 = yes.
typedef struct {
  int running, done;
  int able;                             // this TV can do it at all
  int reached, login, country, bbc;     // Nord answers; takes the login; the world sees the UK; the BBC opens
  int mbit;                             // what a piece of BBC video came with
  int fast;                             // ... is enough for its best picture
} NordTest;
void nord_test_start(void);
void nord_test_stop(void);
void nord_test(NordTest *t);
#endif
