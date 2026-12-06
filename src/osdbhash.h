#ifndef NV_OSDBHASH_H
#define NV_OSDBHASH_H
// OPENSUBTITLES MOVIE HASH. Stremio subtitle addons (OpenSubtitles v3 and
// others) accept videoHash/videoSize and use them to return the subtitles made
// for THIS exact file, which are timed for it. Most debrid/HTTP sources do not
// send a hash, so it is computed here from two small Range requests (the first
// and last 64 KiB): about 128 KiB of traffic, no decoding.
#include <stddef.h>
#define OSDB_BLOCO 65536
// Pure: size + 64-bit little-endian word sum of the head and tail blocks,
// as 16 lowercase hex digits in `out`.
void osdb_hash(const unsigned char *ini, size_t nIni, const unsigned char *fim, size_t nFim,
               unsigned long long tamanho, char out[17]);
// Background: starts hashing `url` (header lines "Name: value\n" in `cab`),
// cancelling a previous run.
void osdb_hash_iniciar(const char *url, const char *cab);
// 1 = done (out, *tamanho filled), -1 = failed, 0 = still running or idle.
int  osdb_hash_pronto(char out[17], unsigned long long *tamanho);
#endif
