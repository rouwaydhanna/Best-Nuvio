// The way through NordVPN (src/nord.c) against a pretend Nord (nord.py), with the real libcurl.
#include "nord.h"
#include "net.h"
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
  n = run();
  if (!mode[0]) check("the test: all of it works", n.able == 1 && n.reached == 1 && n.login == 1 && n.country == 1 && n.bbc == 1 && n.mbit > 0 && n.fast);
  if (!strcmp(mode, "refuses")) check("the test: the login is refused", n.reached == 1 && n.login == 0 && n.country < 0 && n.bbc < 0);
  if (!strcmp(mode, "blocked")) check("the test: the BBC stays shut", n.login == 1 && n.country == 1 && n.bbc == 0);
  if (!strcmp(mode, "stranger")) check("somebody else's server never gets the login", n.reached == 0 && n.login < 0);
  if (!mode[0]) { check("it can be forgotten", nord_login("") && !nord_ready() && !has); check("and then there is no way", !nord_through("UK")); }
  return bad;
}
