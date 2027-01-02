// Channels the TV's own player trips over, handed to it in a plain form.
//
// Some lists (every Pluto TV channel, for one) lead through a redirect to a playlist whose
// addresses carry two thousand characters of login each, with subtitles in groups of their own.
// The app reads those playlists itself and gives the TV short ones from this same machine:
// http://127.0.0.1:PORT/WORD/0.m3u8. Only playlists pass here. The picture and the sound go
// straight from the channel's server to the TV, as they always did.
//
// A channel that turns us away because of the country is the exception: it is fetched through
// that country (nord.h), and then its picture and sound have to come through here as well.
#ifndef NV_LIVE_RELAY_H
#define NV_LIVE_RELAY_H
#include <stddef.h>

// The other addresses the channel at `url` can be given to the TV by. Empty = not to be had.
typedef struct {
  char relay[96];        // ours: http://127.0.0.1:PORT/WORD/0.m3u8
  char file[600];        // file://... a main list on the disk with whole addresses in it
  char final[4096];      // where the redirects end
  int  shut;             // its server turned us away (403, 451)
  int  abroad;           // it comes through another country: `relay` is the only way
} LiveLook;
// Reads the channel's playlist. `headers` are "Name: value" lines, as in video_set_headers, and
// `file` the path to write that list to (NULL = none).
// BLOCKS for as long as the channel's server takes: call it from a thread.
// 0 = there is no such channel, or its server refuses us.
int live_relay_look(const char *url, const char *headers, const char *file, LiveLook *l);
// 1 = this channel's server turned us away since the app started: going abroad first saves the no.
int live_relay_was_shut(const char *url);
// The same for one that is `shut`, through `country` ("UK"). 0 = not that way either.
int live_relay_abroad(const char *url, const char *headers, const char *country, LiveLook *l);
// ALL OF ROROFLIX THROUGH NORD (nord_all): what the TV's own player is handed instead of `url`,
// a film, a trailer, a channel or a subtitle. It comes to the app for every byte of it then, and
// the app fetches them its one way. The same as `url` while that is off, or when it is from this
// machine. 0 = there is no address to give: then the TV must not get `url` either.
int live_relay_way(const char *url, const char *headers, char *dst, unsigned size);
// An address the plugin service asks the app for its requests at, "" while that is off.
void live_relay_ask(char *dst, unsigned size);
// How many playlists the TV has come for since the last look.
int live_relay_asked(void);

// A playlist as the TV gets it, for the test. `base` is where `text` came from. A main list
// names its own lists by number (added with `add`; NULL = whole addresses there too); any other
// gets whole addresses. free() it.
char *live_relay_plain(const char *text, const char *base, int (*add)(void *, const char *), void *who);
#endif
