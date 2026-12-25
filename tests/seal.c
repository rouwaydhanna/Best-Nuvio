// seal.c against the published examples of its three parts, and the envelope itself.
#include "seal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is(const uint8_t *b, size_t n, const char *hex) {
  char t[3];
  for (size_t i = 0; i < n; i++) { snprintf(t, sizeof t, "%02x", b[i]); if (strncmp(t, hex + i * 2, 2)) return 0; }
  return strlen(hex) == n * 2;
}

int main(void) {
  uint8_t h[32], key[32], key131[131];
  char *million = malloc(1000000), name[17], other[17];
  size_t n, m;

  // FIPS 180-4 / NIST examples.
  seal_sha256("", 0, h);
  assert(is(h, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  seal_sha256("abc", 3, h);
  assert(is(h, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  seal_sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
  assert(is(h, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  memset(million, 'a', 1000000); seal_sha256(million, 1000000, h);
  assert(is(h, 32, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));

  // RFC 4231, cases 2 and 6 (a key longer than a block).
  seal_hmac("Jefe", 4, "what do ya want for nothing?", 28, h);
  assert(is(h, 32, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
  memset(key131, 0xaa, sizeof key131);
  seal_hmac(key131, 131, "Test Using Larger Than Block-Size Key - Hash Key First", 54, h);
  assert(is(h, 32, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));

  // RFC 8439, 2.4.2.
  { static const uint8_t nonce[12] = { 0, 0, 0, 0, 0, 0, 0, 0x4a };
    char t[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)i;
    seal_chacha20(key, 1, nonce, (uint8_t *)t, 114);
    assert(is((uint8_t *)t, 114, "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b357"
                                 "1639d624e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab7793736"
                                 "5af90bbf74a35be6b40b8eedf2785e42874d")); }

  // The envelope: there and back, of every size around a block.
  for (size_t k = 0; k < 200; k++) {
    unsigned char *s = seal("one person", million, k, &n), *b = unseal("one person", s, n, &m);
    assert(s && b && m == k && !memcmp(b, million, k) && !b[k]);
    free(s); free(b);
  }
  { unsigned char *a = seal("one person", "my key 123", 10, &n), *b = seal("one person", "my key 123", 10, &m), *r;
    assert(n == m && memcmp(a, b, n));                      // never the same twice
    for (size_t i = 0; i + 6 <= n; i++) assert(memcmp(a + i, "my key", 6));
    assert(!unseal("somebody else", a, n, &m) && !unseal("", a, n, &m) && !unseal(NULL, a, n, &m));
    assert(!unseal("one person", a, n - 1, &m) && !unseal("one person", a, 10, &m) && !unseal("one person", a, 0, &m));
    for (size_t i = 0; i < n; i++) { a[i] ^= 1; r = unseal("one person", a, n, &m); assert(!r); a[i] ^= 1; }
    assert((r = unseal("one person", a, n, &m)) && !strcmp((char *)r, "my key 123"));
    free(a); free(b); free(r); }
  seal_name("one person", name); seal_name("another", other);
  assert(strlen(name) == 16 && strcmp(name, other));
  assert(!seal("", "x", 1, &n));
  free(million);
  puts("seal: ok");
  return 0;
}
