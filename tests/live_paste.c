#include "live_paste.h"
#include <stdio.h>
#include <string.h>
static int bad, n;
static void t(const char *in, int kind, const char *url, const char *user, const char *pass, const char *mac) {
  LivePaste p; int k = live_paste_read(in, &p);
  n++;
  if (k != kind || strcmp(p.url, url) || strcmp(p.user, user) || strcmp(p.password, pass) || strcmp(p.mac, mac)) {
    bad++; printf("FAIL <%s>: %d %s / %s / %s / %s\n", in, k, p.url, p.user, p.password, p.mac); }
}
int main(void) {
  t("https://example.com/a/list.m3u", LS_LINK, "https://example.com/a/list.m3u", "", "", "");
  t("  \"https://example.com/list.m3u?token=1\" \n", LS_LINK, "https://example.com/list.m3u?token=1", "", "", "");
  t("http://tv.example.com:8080/get.php?username=anna&password=s%40fe&type=m3u_plus&output=ts", LS_LOGIN, "http://tv.example.com:8080", "anna", "s@fe", "");
  t("Host: http://tv.example.com:8080\nUsername: anna\nPassword: secret1", LS_LOGIN, "http://tv.example.com:8080", "anna", "secret1", "");
  t("Server tv.example.com\nPort 8080\nAnv\xc3\xa4ndarnamn anna\nL\xc3\xb6senord x:y", LS_LOGIN, "http://tv.example.com:8080", "anna", "x:y", "");
  t("tv.example.com:25461 anna secret1", LS_LOGIN, "http://tv.example.com:25461", "anna", "secret1", "");
  t("username:anna password:secret1 url:https://tv.example.com/", LS_LOGIN, "https://tv.example.com", "anna", "secret1", "");
  t("http://portal.example.com/c/ 00:1a:79:aa:bb:cc", LS_PORTAL, "http://portal.example.com", "", "", "00:1A:79:AA:BB:CC");
  t("MAC: 00-1A-79-AA-BB-CC\nPortal: http://portal.example.com:80/stalker_portal/c/", LS_PORTAL, "http://portal.example.com:80", "", "", "00:1A:79:AA:BB:CC");
  t("m3u: https://example.com/list.m3u\nepg: https://example.com/epg.xml", LS_LINK, "https://example.com/list.m3u", "", "", "");
  t("hello there", LS_NONE, "", "", "", "");
  t("", LS_NONE, "", "", "", "");
  t("example.com/list.m3u", LS_LINK, "http://example.com/list.m3u", "", "", "");
  if (bad) printf("%d of %d failed\n", bad, n); else printf("live_paste: all %d fine\n", n);
  return bad != 0;
}
