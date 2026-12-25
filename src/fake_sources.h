// SOURCES FOUND OUT BY PLAYING THEM. A file that opened and ran a couple of minutes where
// the film lasts two hours is remembered, so that it is not listed or tried again for
// that title (source_filter.h, SourceRules.known). Kept for three months, on the TV only.
//
// A line is a number made of the title, the torrent and the file name. Never the link: it
// can carry the key of a debrid account.
#ifndef NV_FAKE_SOURCES_H
#define NV_FAKE_SOURCES_H
#include "streams.h"

// `title` = what the add-ons are asked: "tt123" or "tt123:1:2". Any thread.
void fake_sources_add(const char *title, const Stream *s);
int  fake_sources_has(const char *title, const Stream *s);
// For SourceRules.known, with the title as `ctx`.
int  fake_sources_known(const Stream *s, void *title);

// NOT A FAKE, BUT NOT NOW: the debrid service couldn't open it, or was still fetching it.
// `kind` is one of source_notice.h, remembered for as long as it is worth knowing: ten minutes
// when it couldn't be opened, because that can pass at once, six hours when it happens again,
// a month when it is gone. NOTICE_NONE forgets it, because it has just played.
void fake_sources_set_trouble(const char *title, const Stream *s, int kind);
int  fake_sources_trouble(const char *title, const Stream *s);
#endif
