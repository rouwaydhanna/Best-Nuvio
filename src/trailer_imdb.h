// TRAILER THROUGH IMDb, as a direct MP4 file.
//
// Why it exists (20/09/2026): on the LG the app is native and has nowhere to
// embed the YouTube player, and resolving YouTube externally is not viable for
// free — yt-dlp on a datacenter IP (Oracle) answers "Sign in to confirm you're
// not a bot", ALL the public Piped and Invidious instances tested were dead or
// under the same block, and the public cobalt requires a key. IMDb, on the
// contrary, serves each title's main trailer as MP4 (720p/1080p) and HLS at a
// signed CloudFront URL, valid for ~7 days and which plays from any IP —
// verified from the Mac and from a VPS. The question goes to their public
// GraphQL API (api.graphql.imdb.com), which answers a GET with the query in the
// URL as long as it goes with Accept: application/json and an imdb.com Referer;
// without the Referer it is 403. It works from a datacenter too.
//
// SAMSUNG (#136): the browser does not let the Referer through and the API does
// not send CORS to a wgt, so there the query goes to the recommendations service
// (NV_REC_URL/v1/trailer/imdb, server/recommendations/src/trailer.js), which
// asks with the Referer and returns the raw response. The MP4 needs no Referer
// (206 without it, measured on 24/09/2026) and plays in the app's <video>.
//
// The URL stays in memory per title and on disk (data_dir()/trailer/<imdb>),
// with the signature's own Expires as the validity.
#ifndef NV_TRAILER_IMDB_H
#define NV_TRAILER_IMDB_H

// Requests (on its own thread) the trailer for `imdb`. Idempotent: does not
// repeat the request for a title that already has a valid response or that is in
// flight.
void        trailer_imdb_request(const char *imdb);
// Same, with the card's type (0 movie, 1 series, -1 unknown). `imdb` may also be
// a TMDB card key "tmdb:<n>": the lookup then asks TMDB for the tt id first.
void        trailer_imdb_request_kind(const char *imdb, int series2);
// URL of the MP4 (the best up to 1080p) or NULL while there is none. `nome`
// receives the video's title ("Trailer", "Official Trailer 2") when it is not
// NULL.
const char *trailer_imdb_url(const char *imdb, const char **name_str);
// 1 when the response has already come (with or without a trailer): whoever is
// waiting stops waiting.
int         trailer_imdb_answered(const char *imdb);
// Why there is no IMDb trailer, short and in English, for the on-screen notice.
const char *trailer_imdb_reason(const char *imdb);

#endif
