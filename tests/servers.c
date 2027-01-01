// Who is at the other end (net.c): the real libcurl against servers.py.
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad, port[6];
enum { GOOD, EXPIRED, EARLY, NAME, SELF, LOST };
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }
static const char *url(int which, const char *path) { static char u[4][120]; static int k; k = (k + 1) % 4; snprintf(u[k], sizeof u[0], "https://localhost:%d%s", port[which], path); return u[k]; }
static const char *host(int which) { return url(which, "") + 8; }
static int opens(const char *u) {
  const char *h[] = { "Authorization: Bearer secret", NULL };
  char *t = net_download_with(u, 5, h);
  int ok = t && strstr(t, "hello");
  free(t);
  return ok;
}
static int asked(const char *file, const char *who) {
  char l[200]; int n = 0; FILE *f = fopen(file, "r");
  while (f && fgets(l, sizeof l, f)) n += !strncmp(l, who, strlen(who));
  if (f) fclose(f);
  return n;
}
int main(int argc, char **argv) {
  const char *mode = argv[1], *roots = argv[2], *log = argv[3];
  NetServer s[40]; int n; unsigned v;
  (void)argc;
  for (int i = 0; i < 6; i++) port[i] = atoi(argv[4 + i]);
  setvbuf(stdout, NULL, _IONBF, 0);
  if (!strcmp(mode, "nolist")) {
    net_check_start("/nowhere/roots.pem", 1);
    check("without a list nothing is checked, and it says so", net_check_state() == NET_CHECK_NO_LIST && opens(url(SELF, "/")) && !net_servers(s, 40));
    return bad;
  }
  if (!strcmp(mode, "clock")) {
    net_check_start(roots, 1);
    check("with the clock in the past neither", net_check_state() == NET_CHECK_CLOCK && opens(url(EARLY, "/")) && !net_servers(s, 40));
    return bad;
  }
  if (!strcmp(mode, "broken")) {
    net_check_start(roots, 1);
    check("a list that is rubbish counts as none", opens(url(GOOD, "/")) && net_check_state() == NET_CHECK_NO_LIST && opens(url(SELF, "/")));
    return bad;
  }
  if (!strcmp(mode, "cant")) {
    net_check_start(roots, 0);
    check("three that fail on a new TV are three that fail", !opens(url(LOST, "/")) && !opens(url(SELF, "/")) && !opens(url(EXPIRED, "/")) && net_check_state() == NET_CHECK_ON);
    check("the fourth says it is the TV", opens(url(EARLY, "/")) && net_check_state() == NET_CHECK_CANT && !net_check_proven());
    check("and then they open", opens(url(LOST, "/")) && !net_servers(s, 40));
    return bad;
  }
  check("before the start nothing is checked", opens(url(SELF, "/")));
  net_check_start(roots, 0);
  v = net_servers_version();
  check("a good one opens", opens(url(GOOD, "/")) && net_check_proven() && net_servers_version() != v && !net_servers(s, 40));
  n = asked(log, "");
  check("an expired one doesn't", !opens(url(EXPIRED, "/")) && net_refused(url(EXPIRED, "/x?y")) == NET_WHY_EXPIRED);
  check("nor one of tomorrow", !opens(url(EARLY, "/")) && net_refused(url(EARLY, "/")) == NET_WHY_EARLY);
  check("nor one for another name", !opens(url(NAME, "/")) && net_refused(url(NAME, "/")) == NET_WHY_NAME);
  check("nor one that vouches for itself", !opens(url(SELF, "/")) && net_refused(url(SELF, "/")) == NET_WHY_SELF);
  check("nor one of an unknown issuer", !opens(url(LOST, "/")) && net_refused(url(LOST, "/")) == NET_WHY_ISSUER);
  { int st = -1; char *t = net_post_st(url(SELF, "/"), 5, NULL, "secret", &st); check("nothing is sent to one either", !t && !st); free(t); }
  check("none of them heard a word, nor the login", asked(log, "") == n);
  check("several that fail don't turn it off once one has passed", net_check_state() == NET_CHECK_ON && net_servers(s, 40) == 5);
  check("a good one that leads to a bad one stops there", !opens(url(GOOD, "/to/self")) && net_refused(url(GOOD, "/")) == NET_WHY_SELF);
  check("and is still good itself", opens(url(GOOD, "/")));
  v = net_servers_version();
  net_server_allow(host(SELF), 1);
  check("an allowed one opens", net_servers_version() != v && opens(url(SELF, "/")) && !net_refused(url(SELF, "/")));
  check("also when another one leads there", opens(url(GOOD, "/to/self")));
  check("the others stay shut", !opens(url(LOST, "/")) && !opens(url(EXPIRED, "/")));
  net_server_allow(host(SELF), 0);
  check("taken back, it is shut again", !opens(url(SELF, "/")) && net_refused(url(SELF, "/")));
  net_check(0);
  check("turned off, all of them open", net_check_state() == NET_CHECK_OFF && opens(url(SELF, "/")) && opens(url(EXPIRED, "/")) && !net_servers(s, 40));
  net_check(1);
  check("and on again", !opens(url(SELF, "/")) && net_check_state() == NET_CHECK_ON);
  return bad;
}
