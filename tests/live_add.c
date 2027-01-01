// What the page that adds channels writes: numbers, and the name of a source, which must
// never show a login.
#include "live_add.h"
#include "live_paste.h"
#include <stdio.h>
#include <string.h>
static int bad;
static void num(int n, int english, const char *want) {
  char b[20];
  if (strcmp(live_add_number(n, english, b, sizeof b), want)) { printf("FAIL %d: %s, not %s\n", n, b, want); bad++; }
}
static void name(const char *url, int kind, const char *want) {
  char b[128];
  live_add_name(url, kind, b, sizeof b);
  if (strcmp(b, want)) { printf("FAIL %s: \"%s\", not \"%s\"\n", url, b, want); bad++; }
}
int main(void) {
  char tiny[5];
  num(0, 1, "0"); num(96, 1, "96"); num(999, 1, "999"); num(1000, 1, "1,000"); num(5633, 0, "5.633"); num(1234567, 1, "1,234,567"); num(-4, 1, "0");
  live_add_number(1234567, 1, tiny, sizeof tiny); if (strlen(tiny) >= sizeof tiny) bad++;
  name("https://iptv-org.github.io/iptv/countries/se.m3u", LS_LINK, "iptv-org.github.io \xC2\xB7 se");
  name("https://www.example.com/list.M3U8?token=secret", LS_LINK, "example.com \xC2\xB7 list");
  name("http://example.com:8080/playlist/anna/secret1/m3u_plus", LS_LINK, "example.com");
  name("http://example.com/8f3a9c0d1e2b4a5c6d7e.m3u", LS_LINK, "example.com");       // a long one may be a key
  name("http://anna:secret1@example.com/tv.m3u", LS_LINK, "example.com \xC2\xB7 tv");
  name("http://example.com", LS_LINK, "example.com");
  name("http://example.m3u", LS_LINK, "example.m3u");
  name("http://example.com/.m3u", LS_LINK, "example.com");
  name("http://tv.example.com:8080", LS_LOGIN, "tv.example.com");
  name("http://portal.example.com/c/a.m3u", LS_PORTAL, "portal.example.com");
  printf(bad ? "live_add: %d wrong\n" : "live_add: all fine\n", bad);
  return bad != 0;
}
