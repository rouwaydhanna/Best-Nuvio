// ART FALLBACK WHEN THE METAHUB DOES NOT ANSWER.
//
// WHY IT EXISTS: the art from Cinemeta, from Trakt's watchlist and from the
// account library all comes from images.metahub.space, deterministic by IMDb id.
// When that service goes down or answers 404 (measured on 17-19/09/2026: 20 s
// timeouts and "Artwork unavailable" on whole rows, reports #67 and #55), the
// row goes gray with TMDB standing right there — and TMDB has the SAME image,
// by the SAME id, at /find?external_source=imdb_id.
//
// WHAT IT DOES: given the metahub URL that failed, returns the equivalent URL on
// TMDB (poster w342, background w1280). Logo has no fallback: /find does not
// bring a logo, and the /images endpoint is one more trip per item that is not
// worth it here.
//
// WHO CALLS IT: tex_cache, on the decode thread, only AFTER the original
// download fails — the fallback never replaces the metahub when it answers, so
// the disk cache keeps storing the art under the original URL and nothing else
// in the app needs to know the image came from somewhere else.
#ifndef NV_ARTERESERVA_H
#define NV_ARTERESERVA_H
#include <stddef.h>

// 1 and `saida` filled when `url` is the metahub's, there is a TMDB key and
// /find found the title with the requested image. 0 in any other case (URL from
// another host, TMDB off, unknown title, logo).
int arte_reserva_url(const char *url, char *saida, size_t tam);

// CINEMETA'S EPISODES FOR THE FALLBACK STILL (One Piece, 23/09/2026): the body
// of /meta/series/<tt>.json. Stores (season, episode, `released`) of each video
// of season > 0, so the fallback can match the episode with TMDB's by air date
// and by absolute number when the split into seasons is not the same — see
// reservaStill in artereserva.c. Returns how many it stored. Copies; `corpo`
// may be freed afterwards.
int arte_reserva_episodios(const char *imdb, const char *corpo);

// ART FROM ANOTHER HOST (#67, 20/09/2026): the Owlphibia library came with
// posters from bingecat.com, which answers 404 — and the URL does not carry the
// IMDb id, so the fallback above had nowhere to look. The catalog registers
// here, when publishing, (poster/background url -> imdb) for every host that is
// neither the metahub nor TMDB; the fallback consults this table when the URL is
// not the metahub's. `poster` 1 = poster, 0 = background. Returns 1 when it
// registered or updated the entry; returns 0 for an invalid entry or when the
// bounded limit of the table/arena has been exhausted. The limit applies for
// the process session: there is no table reset, so accumulated distinct URLs may
// exhaust it.
int arte_reserva_registrar(const char *url, const char *imdb, int poster);

// BACKGROUND FROM A SOURCE THE ITEM DID NOT BRING (setting "Background do
// hero").
//
// WHY IT EXISTS: the Cinemeta catalog sends `background` =
// images.metahub.space/background/medium/<tt>/img (checked with curl on 22/09 on
// the top movies) and nothing from TMDB or Trakt. Without those two sources'
// url on the item, choosing "TMDB" or "Trakt" in Settings fell back to the
// automatic art — the SAME image — and the setting seemed broken.
//
// HOW: artehero.c returns a deterministic VIRTUAL url by IMDb id,
//   https://nuvio.invalid/arte/<tmdb|trakt>/<size>/<ttNNN>
// and tex_cache, on the network thread, asks here for the real url (TMDB /find
// or Trakt /search/imdb) before downloading. The file stays in the disk cache
// under the virtual url: the query happens once per title and source, not per
// frame. `.invalid` (RFC 2606) guarantees that a path that does not go through
// here dies at DNS instead of asking a real host for anything.
//
// `size`: TMDB w780|w1280|original, Trakt medium|full. On Tizen the resolver
// downgrades `original` to w1280 and `full` to medium whatever is requested — see
// fundoOriginal() in artehero.c (OOM of record 1450).
//
// THE SOURCES AND WHAT COMES AFTER THE ID (23/09/2026):
//   tmdb/<tam>/<tt>[/m278|/t1399]    default backdrop; with the TMDB id (the
//                                    `moviedb_id` of Cinemeta) skips /find
//   tmdbalt/<tam>/<tt>[/m278]        OTHER backdrop, textless, which is not the
//                                    default (af_tmdb_fundos) — "highlight with
//                                    other art" with TMDB
//   trakt/<medium|full>/<tt>
//   apple/<1920|1280>/<tt>/<m|s>/<ano>/<titulo>   Apple TV key art
//   anime/large/<tt|kitsu:N|mal:N|anilist:N>/<m|s>/<ano>/<titulo>
// The title goes encoded by af_codificar (artefontes.h).
#define ARTE_VIRTUAL_PREFIXO "https://nuvio.invalid/arte/"

// 0 = `url` is not virtual (download as is); 1 = `saida` has the real url;
// -1 = virtual with no answer (no key, unknown title, no background): treat it
// as a failed download, so whoever draws falls to the next source.
//
// With in-RAM MEMORY (fixed table, LRU, thread-safe): the same source and title
// do not go back to the network in the session; "the API answered with no
// background" lasts 5 min.
int arte_fonte_resolver(const char *url, char *saida, size_t tam);

// The real url of a virtual one ALREADY RESOLVED in this session, without
// network. 1 = `saida` filled; 0 = not virtual or not yet known.
int arte_fonte_resolvida(const char *url, char *saida, size_t tam);

// Apple TV searches by title+year (trailerapple.c) and returns the mzstatic url
// TEMPLATE ("...{w}x{h}.{f}"). 1 found, 0 Apple does not have it, -1 no
// response. Registered by main; without registration, the Apple source does not
// exist.
void arte_fonte_definir_apple(int (*buscar)(const char *imdb, const char *titulo,
                                            int ano, int serie, char *modelo, size_t n));

// SAME IMAGE? `tex_cache` registers the signature (FNV-1a 64 + size) of every
// image body it downloads; arte_mesma_imagem answers 1 when the two urls
// (virtual ones resolved to the real one) are the same url or have the same
// bytes. 0 = different OR not yet known. It does not see the same photo
// re-encoded.
#include <stdint.h>
uint64_t arte_bytes_hash(const void *b, long n);
void arte_bytes_registrar(const char *url, const void *b, long n);
int  arte_mesma_imagem(const char *a, const char *b);

// For tests only: empties the resolver's memory / swaps the clock (monotonic
// ms; NULL goes back to the system's).
void arte_fonte_cache_limpar(void);
void arte_fonte_cache_relogio(unsigned long long (*ms)(void));

#endif
