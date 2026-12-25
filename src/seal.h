// A small sealed envelope: what goes in can only be read, or changed without it showing,
// by whoever has the secret. For files kept where other apps on the TV can see them
// (backup.c). No library for this is linked into the app, so the three parts are here,
// as their documents describe them: SHA-256 (FIPS 180-4), HMAC (RFC 2104) and ChaCha20
// (RFC 8439). tests/seal.c checks each against its published examples.
//
// The envelope: "RFS1", 16 random bytes, the text through ChaCha20, and an HMAC over all of
// it. The two keys come from the secret and the random bytes, so no two envelopes share them.
#ifndef NV_SEAL_H
#define NV_SEAL_H
#include <stddef.h>
#include <stdint.h>

// New buffers, freed by the caller; NULL when it can't be done. unseal() adds a NUL after
// the text, and gives NULL for another secret, a cut file or a changed byte.
unsigned char *seal(const char *secret, const void *text, size_t n, size_t *nOut);
unsigned char *unseal(const char *secret, const void *sealed, size_t n, size_t *nOut);

// A name for the secret's envelope that says nothing about it: 16 letters and digits.
void seal_name(const char *secret, char dst[17]);

void seal_sha256(const void *data, size_t n, uint8_t out[32]);
void seal_hmac(const void *key, size_t nKey, const void *data, size_t n, uint8_t out[32]);
void seal_chacha20(const uint8_t key[32], uint32_t counter, const uint8_t nonce[12], uint8_t *data, size_t n);

#endif
