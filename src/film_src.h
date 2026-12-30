// The bytes of a film from its address, for a player of our own (film_out.h).
//
// One thread downloads ahead into a ring and waits when it is full; whoever reads never
// waits for the network, it is told "not here yet". A connection that breaks is opened
// again at the byte where it broke, with what is in the ring still playing.
#ifndef NV_FILM_SRC_H
#define NV_FILM_SRC_H

#include <stddef.h>
#include <stdint.h>

typedef struct FilmSrc FilmSrc;

// `headers`: as in net_download_with, may be NULL. `ring`: how many bytes to hold.
FilmSrc *src_open(const char *url, const char *const *headers, size_t ring);
void     src_close(FilmSrc *s);          // returns at once, the thread cleans up after itself

// Read from byte `at` on, up to `to` (0 = to the end of the file). What the ring already
// has of it stays. Everything before `at` is gone.
void src_from(FilmSrc *s, int64_t at, int64_t to);

// `n` bytes from `at` into `dst`. 1 = there; 0 = not yet; -1 = they will not come: the file
// is shorter, or the source has failed (src_failed). `at` below what was let go: -1.
int  src_copy(FilmSrc *s, int64_t at, void *dst, size_t n);
void src_let_go(FilmSrc *s, int64_t at); // everything before `at` has been read; may lie ahead
void src_keep(FilmSrc *s, int on);       // what is let go stays all the same (up to half the ring): it is read twice

int64_t src_ahead(FilmSrc *s, int64_t at);   // bytes that are here from `at` on
int64_t src_total(FilmSrc *s);               // size of the file, -1 = not known (yet)
int     src_failed(FilmSrc *s);              // 0, or the HTTP status, or -1 without an answer
int     src_wait(FilmSrc *s, int ms);        // until something new came, `ms` at most

#endif
