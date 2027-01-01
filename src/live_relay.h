// Channels the TV's own player trips over, handed to it in a plain form.
//
// Some lists (every Pluto TV channel, for one) lead through a redirect to a playlist whose
// addresses carry two thousand characters of login each, with subtitles in groups of their own.
// The app reads those playlists itself and gives the TV short ones from this same machine:
// http://127.0.0.1:PORT/WORD/0.m3u8. Only playlists pass here. The picture and the sound go
// straight from the channel's server to the TV, as they always did.
#ifndef NV_LIVE_RELAY_H
#define NV_LIVE_RELAY_H
#include <stddef.h>

// The address to give the TV for the channel at `url`: the same one when there is nothing wrong
// with it, or one of ours. `headers` are "Name: value" lines, as in video_set_headers.
// BLOCKS for as long as the channel's server takes: call it from a thread.
// 0 = the server says there is no such channel.
int live_relay_address(const char *url, const char *headers, char *dst, size_t size);

// A playlist as the TV gets it, for the test. `base` is where `text` came from. A main list
// names its own lists by number (added with `add`); any other gets whole addresses. free() it.
char *live_relay_plain(const char *text, const char *base, int (*add)(void *, const char *), void *who);
#endif
