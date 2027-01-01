// The way through NordVPN (src/nord.c) against a pretend Nord (nord.py), with the real libcurl.
#include "nord.h"
#include "net.h"
<<<<<<< HEAD
#include "live_relay.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
=======
>>>>>>> origin/main
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int bad;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }
static char kept[200]; static int has;
int data_write(const char *n, const char *t) { (void)n; snprintf(kept, sizeof kept, "%s", t); has = 1; return 1; }
char *data_read(const char *n) { (void)n; return has ? strdup(kept) : NULL; }
int data_erase(const char *n) { (void)n; has = 0; return 1; }
#define U "abcdefghijklmnopqrstuvwx"
#define W "zyxwvutsrqponmlkjihgfedc"
<<<<<<< HEAD
// What the TV hears: the headers into `head`, the size of the body back.
static char body[4000000], head[2000];
static int get(const char *relay, const char *name, const char *more) {
  struct sockaddr_in a = { .sin_family = AF_INET }; int p = atoi(strrchr(relay, ':') + 1), fd = socket(AF_INET, SOCK_STREAM, 0), n = 0; ssize_t k; char *b;
  const char *path = strchr(relay + 7, '/');
  a.sin_port = htons((unsigned short)p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  body[0] = head[0] = 0;
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
  dprintf(fd, "GET %.*s/%s HTTP/1.1\r\nHost: x\r\n%s\r\n", (int)(strrchr(path, '/') - path), path, name, more);
  while ((k = recv(fd, body + n, sizeof body - 1 - (size_t)n, 0)) > 0) n += (int)k;
  close(fd); body[n] = 0;
  if (!(b = strstr(body, "\r\n\r\n"))) return -1;
  snprintf(head, sizeof head, "%.*s", (int)(b - body), body);
  n -= (int)(b + 4 - body); memmove(body, b + 4, (size_t)n + 1);
  return n;
}
#define BBC1 "https://vs-cmaf-pushb-uk-live.akamaized.net/x=4/i=urn:bbc:pips:service:bbc_one_hd/iptv_hd_abr_v1.mpd"
static void channel(void) {
  LiveLook l;
  int n;
  char was[2000];
  check("a country Nord is not in is no way", !live_relay_abroad(BBC1, "", "XX", &l) && l.shut && !l.relay[0]);
  check("a shut channel opens through its country", live_relay_abroad(BBC1, "User-Agent: x\n", "UK", &l) && l.abroad && !l.shut && l.relay[0] && !l.final[0]);
  n = get(l.relay, "0.m3u8", "");
  check("its main list has our addresses", n > 0 && strstr(body, "\n1.m3u8\n") && strstr(body, "\n2.m3u8\n") && !strstr(body, "http"));
  n = get(l.relay, "2.m3u8", "");
  check("so have its pieces and the key", n > 0 && strstr(body, "URI=\"p0.bin\"") && strstr(body, "\np1.ts\n") && strstr(body, "\np2.ts\n") && !strstr(body, "http"));
  snprintf(was, sizeof was, "%.1999s", body); get(l.relay, "2.m3u8", "");
  check("they keep their numbers", !strcmp(was, body));
  n = get(l.relay, "p0.bin", "");
  check("the key comes", n == 16 && !memcmp(body, "0123456789abcdef", 16) && strstr(head, "200 OK"));
  n = get(l.relay, "p2.ts", "");
  check("a piece comes whole, with its size", n == 3000000 && body[2999999] == 'G' && strstr(head, "Content-Length: 3000000\r\n") && strstr(head, "video/mp2t"));
  n = get(l.relay, "p2.ts", "Range: bytes=100-299\r\n");
  check("or a part of it", n == 200 && strstr(head, "206 ") && strstr(head, "Content-Range: bytes 100-299/3000000") && strstr(head, "Content-Length: 200\r\n"));
  check("a piece that is gone says so", get(l.relay, "p1.ts", "") == 0 && strstr(head, "404"));
  check("and one nobody named", get(l.relay, "p9.ts", "") == 0 && strstr(head, "404"));
}
=======
>>>>>>> origin/main
static NordTest run(void) {
  NordTest t;
  nord_test_start();
  for (int i = 0; i < 400; i++) { nord_test(&t); if (t.done) break; usleep(50000); }
  return t;
}
int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  char u[64], w[64], *t;
  NordTest n;
  int st = 0;
  setvbuf(stdout, NULL, _IONBF, 0);
  if (!mode[0]) {
    check("two lines are a login", nord_read(U "\n" W, u, w, 64) && !strcmp(u, U) && !strcmp(w, W));
    check("with their names around them too", nord_read("Username\n" U "\n\nPassword: " W "\n", u, w, 64) && !strcmp(w, W));
    check("one alone is not", !nord_read(U, u, w, 64));
    check("nor is the email and password of the account", !nord_read("anna@example.com " W " " U, u, w, 64));
    check("nor three of them", !nord_read(U " " W " " U, u, w, 64));
    check("nor a whole page of letters", !nord_read(U U U " " W, u, w, 64));
    check("without a login nothing goes through", !nord_ready() && !nord_through("UK"));
    check("a wrong text is not kept", !nord_login("hello") && !has);
  }
  check("a login is kept", nord_login("Username " U " Password " W) && nord_ready() && has);
  if (!mode[0]) {
    check("Nord has servers in the UK and in Sweden", nord_has("UK") && nord_has("gb") && nord_has("SE"));
    check("but not in a country that is none", !nord_has("XX") && !nord_has("") && !nord_has(NULL) && !nord_has("22"));
    check("a country without servers is no way", !nord_through("FR"));
    check("the UK is one", nord_through("UK"));
    t = net_download_st("https://api.nordvpn.com/v1/helpers/ips/insights", 10, NULL, &st);
    check("through it we are in the UK", t && strstr(t, "\"GB\"") && st == 200 && net_via_status() == 200);
    free(t);
    t = net_download_st("http://plain.akamaized.net/a_v1.m3u8", 10, NULL, &st);
    check("plain http goes through as well", t && !strncmp(t, "#EXTM3U", 7));
    free(t);
    nord_direct();
    t = net_download_st("https://vs-hls.akamaized.invalid/a_v1.m3u8", 4, NULL, &st);
    check("and after it nothing does any more", !t || st != 200);
    free(t);
  }
<<<<<<< HEAD
  if (!mode[0]) channel();
  if (!strcmp(mode, "blocked")) { LiveLook l; check("a channel that knows Nord stays shut", !live_relay_abroad(BBC1, "", "UK", &l) && l.shut && !l.relay[0]); }
  if (!strcmp(mode, "refuses")) { LiveLook l; check("no login, no channel", !live_relay_abroad(BBC1, "", "UK", &l) && !l.relay[0]); }
=======
>>>>>>> origin/main
  n = run();
  if (!mode[0]) check("the test: all of it works", n.able == 1 && n.reached == 1 && n.login == 1 && n.country == 1 && n.bbc == 1 && n.mbit > 0 && n.fast);
  if (!strcmp(mode, "refuses")) check("the test: the login is refused", n.reached == 1 && n.login == 0 && n.country < 0 && n.bbc < 0);
  if (!strcmp(mode, "blocked")) check("the test: the BBC stays shut", n.login == 1 && n.country == 1 && n.bbc == 0);
  if (!strcmp(mode, "stranger")) check("somebody else's server never gets the login", n.reached == 0 && n.login < 0);
  if (!mode[0]) { check("it can be forgotten", nord_login("") && !nord_ready() && !has); check("and then there is no way", !nord_through("UK")); }
  return bad;
}
