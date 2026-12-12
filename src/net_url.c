#include "net.h"
#include <stdio.h>
#include <string.h>

// ONLY THIS FUNCTION, and in a file of its own on purpose.
//
// It is the credential redaction for the logs (see net.h) and touches no
// network at all: there is no socket, no curl, no dlopen, no state. The rest of
// net.c has all of that.
//
// WHAT THIS FIXES: tests/debrid.sh fakes the transport (it defines its own
// net_post_st and net_download_st) and therefore CANNOT link net.c — the
// symbols would collide. While this function lived there, the test simply did
// not link, and the obvious alternative — a stub in the test — would be the
// worst way out: the only place where debrid.c hides the /d/<key>/ segment of
// the Real-Debrid link would become code that the test does NOT exercise, and a
// regression that leaked the key into the log would come out green.
//
// Whoever links src/*.c (Mac, ARM, Tizen — all three glob) notices no
// difference: it is the same function, in the same header.
const char *net_url_public(const char *url, char *dst, unsigned size) {
  const char *e, *h, *at = NULL, *p;
  unsigned n;
  if (!dst || size == 0) return "";
  dst[0] = 0;
  if (!url || !*url) return dst;
  e = strstr(url, "://");
  if (!e) { snprintf(dst, size, "%.*s", (int)size - 1, url); return dst; }
  h = e + 3;
  while (*h && *h != '/' && *h != '?' && *h != '#') h++;
  // The authority may also carry userinfo (common in IPTV addons). The path was
  // already cut, but leaving `user:password@` before the host would still leak a
  // credential into the log. We keep scheme, host and port.
  for (p = e + 3; p < h; p++) if (*p == '@') at = p;
  { const char *start = at ? at + 1 : e + 3;
    n = (unsigned)(start - url);
    if (n >= size) n = size - 1;
    memcpy(dst, url, n);
    if (n < size - 1) {
      unsigned remaining = size - 1 - n;
      unsigned authority = (unsigned)(h - start);
      if (authority > remaining) authority = remaining;
      memcpy(dst + n, start, authority);
      n += authority;
    }
    dst[n] = 0;
  }
  // The "/..." signals that there was a path: without it, a log with a bare host
  // looks like a request to the server root, which is a wrong reading.
  if (*h && n + 4 < size) { memcpy(dst + n, "/...", 4); dst[n + 4] = 0; }
  return dst;
}
