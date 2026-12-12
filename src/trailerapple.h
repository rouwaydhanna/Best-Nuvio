// TRAILER THROUGH THE APPLE TV API (UTS), as HLS.
//
// The owner's request (20/09/2026): "use the Apple TV API for movies and leave
// only YouTube as a fallback" — and it is the source that his tvOS app already
// uses (NuvioTVOS, AppleTrailerService.swift). tv.apple.com/api/uts/v3 is the
// backend of Apple's own Apple TV app, with no public documentation: search by
// title (pfm=appletv, otherwise only Apple originals show up), matches the
// EXACT normalized title and year +-1, and the movie page brings
// data.content.backgroundVideo.assets.hlsUrl — a clean HLS master (video +
// audio, no key, no login) with HEVC up to 3840 wide, MATTED to the movie's
// aspect (3836x1606, 1920x804): no embedded bar, unlike the IMDb MP4. The
// query's `utsk` is required but not validated today.
//
// A note the owner has already seen and accepted on tvOS: Apple's robots.txt
// does not allow it, and there is no promotional-content license covering this.
// If this file bothers anyone, deleting it leaves the rest of the ladder (IMDb,
// YouTube) standing.
//
// Cache in memory by IMDb and on disk (dados_dir()/trailer/<imdb>-apple):
// a hit is valid for 1 h, a miss for 12 h ("this movie has no trailer on Apple"
// is a property of the catalog, not a passing failure).
#ifndef NV_TRAILERAPPLE_H
#define NV_TRAILERAPPLE_H

// Requests on its own thread. `meta` is the catalog's "2022 · 3 temporadas"
// line, which the year comes from; without a year there is no search (Apple has
// five "Weapons").
void        trailerapple_pedir(const char *imdb, const char *titulo, const char *meta, int serie);
const char *trailerapple_url(const char *imdb);
int         trailerapple_respondeu(const char *imdb);

// Apple TV KEY ART ("Apple TV" source of the hero): the mzstatic url template
// ("...{w}x{h}.{f}") of the item the search matched. Reuses the trailer's search
// when it has already run; otherwise makes ONE search, SYNCHRONOUS — call only
// from a network thread (arte_fonte_resolver). 1 found, 0 Apple does not have
// it, -1 no response.
#include <stddef.h>
int trailerapple_arte(const char *imdb, const char *titulo, int ano, int serie,
                      char *modelo, size_t n);

// Empties the trailer cache folder once per install (old refused lookups were
// kept as "no trailer"). Called by both lookups before they read the disk.
void trailer_cache_limpar_uma_vez(void);

#endif
// Why there is no Apple trailer, short and in English, for the on-screen notice.
const char *trailerapple_motivo(const char *imdb);
// LG: the trailer at `url` (a reduced Apple playlist) died before its first
// frame. If it was a 4K/HEVC/HDR variant, the playlist is rewritten in place
// with the best H.264 SDR one and 1 comes back: reload the same url.
int  trailerapple_premium_falhou(const char *url);
// LG: the trailer at `url` played; a premium variant proves this TV takes them.
void trailerapple_premium_tocou(const char *url);
// LG: the H.264 stand-in died too; the premium failure is taken back.
void trailerapple_h264_falhou(const char *url);
