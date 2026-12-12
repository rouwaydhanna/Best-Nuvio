// READING THE RESPONSES OF THE HIGHLIGHT'S ART SOURCES (23/09/2026).
//
// No network, no SDL and no state: it receives the body the API returned and
// picks the url. It lives here, and not in art_fallback.c, so the tests read
// fixtures (tests/art_sources.sh) without faking any network. Whoever asks the
// network is art_fallback.c (art_source_resolve).
//
// WHAT EACH SOURCE DELIVERS (measured with curl on 23/09):
//   TMDB /images   dozens of backdrops per title (The Shawshank Redemption:
//                  68), with iso_639_1 null = no text. The default
//                  `backdrop_path` is just one of them.
//   Apple TV       the UTS search (the same as the trailer's, trailer_apple.c)
//                  brings images.shelfImageBackground: 3840x2160 key art WITH NO
//                  written title, served by mzstatic at any size
//                  ({w}x{h}.{f}). 1920x1080.jpg = ~300 KB.
//   Kitsu          coverImage is a wide STRIP (large = 3360x800), not 16:9.
//   AniList        bannerImage is also a strip (1900x400).
#ifndef NV_ART_SOURCES_H
#define NV_ART_SOURCES_H
#include <stddef.h>

// Text for a virtual url segment: [A-Za-z0-9-_.~] pass, the rest becomes %XX
// (the slash included). `dst` always ends in 0; cuts at the limit.
void af_encode(const char *s, char *dst, size_t n);
// The inverse, reading `s` up to the next '/' or the end. Returns the pointer
// to where it stopped (the '/' or the 0).
const char *af_decode(const char *s, char *dst, size_t n);

// TMDB. `corpo` is the response of /{movie|tv}/{id}?append_to_response=images
// (has `backdrop_path` at the root and images.backdrops) or of
// /{movie|tv}/{id}/images (only the backdrops). `padrao` receives the root's
// backdrop_path (empty if it did not come). `outro` receives the BEST backdrop
// that is neither the default nor `evitar` (path "/x.jpg", may be NULL):
// textless first, then highest rating, then most votes. Returns 1 if `outro`
// came out, 0 if only the default (or nothing).
int af_tmdb_bgs(const char *body_text, const char *avoid,
                   char *default_, size_t np, char *other, size_t no);

// Kitsu (/anime?filter[text]=... as a list, or /anime/{id} as an object): the
// `large` coverImage of the first anime of the right type (movie = subtype
// movie; series = any other) with a year +-1 of `ano` (0 = not checked). 1 if
// found.
int af_kitsu_cover(const char *body_text, int year, int series2, char *url, size_t n);

// AniList GraphQL: data.Media.bannerImage, checking startDate.year +-1 when
// `ano` > 0. 1 if found.
int af_anilist_banner(const char *body_text, int year, char *url, size_t n);

// Apple (mzstatic): replaces the template's "{w}x{h}.{f}" with
// "<larg>x<alt>.jpg", 16:9. 1 if the template had the marker.
int af_apple_size(const char *model, int larg, char *url, size_t n);

#endif
