#include "live_paste.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// "username=" out of a link, with its % codes undone.
static int asked(const char *url, const char *name, char *dst, unsigned size) {
  const char *q = strchr(url, '?');
  size_t l = strlen(name);
  unsigned w = 0;
  while (q) {
    q++;
    if (!strncasecmp(q, name, l) && q[l] == '=') {
      for (q += l + 1; *q && *q != '&' && *q != '#' && w < size - 1; q++) {
        if (*q == '%' && hexv(q[1]) >= 0 && hexv(q[2]) >= 0) { dst[w++] = (char)(hexv(q[1]) * 16 + hexv(q[2])); q += 2; }
        else dst[w++] = *q == '+' ? ' ' : *q;
      }
      break;
    }
    q = strchr(q, '&');
  }
  dst[w] = 0;
  return w > 0;
}

static void hostOnly(const char *url, char *dst, unsigned size) {
  const char *p = strstr(url, "://"), *e;
  int https = !strncasecmp(url, "https://", 8);
  p = p ? p + 3 : url;
  e = p + strcspn(p, "/?# ");
  snprintf(dst, size, "%s%.*s", https ? "https://" : "http://", (int)(e - p), p);
}

static int isMac(const char *s, int n) {
  if (n != 17) return 0;
  for (int i = 0; i < 17; i++)
    if (i % 3 == 2 ? s[i] != ':' && s[i] != '-' : hexv(s[i]) < 0) return 0;
  return 1;
}
// "example.tv:8080" or "tv.example.com": an address without http in front of it.
static int isHost(const char *s, int n) {
  int dot = 0, port = 0, alpha = 0, i;
  for (i = 0; i < n && s[i] != '/' && s[i] != ':'; i++) {
    if (s[i] == '.') { if (!i || s[i - 1] == '.') return 0; dot = i; }
    else if (!isalnum((unsigned char)s[i]) && s[i] != '-') return 0;
    else if (isalpha((unsigned char)s[i])) alpha = 1;
  }
  if (!dot || dot >= i - 1) return 0;
  if (i < n && s[i] == ':') { for (i++; i < n && isdigit((unsigned char)s[i]); i++) port = 1; if (!port) return 0; }
  return alpha || port;
}
static int label(const char *s, int n, int *what) {
  static const struct { const char *w; int k; } L[] = {
    { "user", 1 }, { "username", 1 }, { "usuario", 1 }, { "login", 1 }, { "anvandarnamn", 1 }, { "anv\xc3\xa4ndarnamn", 1 }, { "anv\xc3\xa4ndare", 1 },
    { "pass", 2 }, { "password", 2 }, { "senha", 2 }, { "pw", 2 }, { "pwd", 2 }, { "l\xc3\xb6senord", 2 }, { "losenord", 2 }, { "contrase\xc3\xb1" "a", 2 },
    { "host", 3 }, { "server", 3 }, { "url", 3 }, { "link", 3 }, { "portal", 3 }, { "address", 3 }, { "dns", 3 }, { "port", 4 },
    { "mac", 3 }, { "m3u", 3 }, { "m3u8", 3 }, { "epg", 5 }, { "xtream", 3 }, { "codes", 3 }, { "iptv", 3 }, { "name", 3 }, { "id", 3 }, { "the", 3 }, { "and", 3 },
  };
  while (n && strchr(":=-.,", s[n - 1])) n--;
  for (unsigned i = 0; i < sizeof L / sizeof L[0]; i++)
    if ((int)strlen(L[i].w) == n && !strncasecmp(L[i].w, s, (size_t)n)) { *what = L[i].k; return 1; }
  return n == 0;
}

int live_paste_read(const char *text, LivePaste *o) {
  char links[3][768] = { "", "", "" }, rest[2][128] = { "", "" }, port[8] = "", word[768];
  int nLinks = 0, nRest = 0, want = 0;
  memset(o, 0, sizeof *o);
  if (!text) return LS_NONE;
  for (const char *p = text; *p; ) {
    int n, what = 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    n = (int)strcspn(p, " \t\r\n");
    if (!n) break;
    snprintf(word, sizeof word, "%.*s", n, p);
    p += n;
    // "username:anna", "password=x" in one piece.
    { char *cut = strpbrk(word, ":=");
      if (cut && cut > word && strncasecmp(word, "http", 4) && !isMac(word, (int)strlen(word)) &&
          label(word, (int)(cut - word), &what) && cut[1]) { want = what; memmove(word, cut + 1, strlen(cut + 1) + 1); } }
    n = (int)strlen(word);
    while (n && strchr("\"',;<>", word[n - 1])) word[--n] = 0;
    { int a = (int)strspn(word, "\"'<"); if (a) { memmove(word, word + a, (size_t)(n - a + 1)); n -= a; } }
    if (!n) continue;
    if (isMac(word, n)) {
      for (int i = 0; i < 17; i++) o->mac[i] = i % 3 == 2 ? ':' : (char)toupper((unsigned char)word[i]);
      want = 0; continue;
    }
    if (!strncasecmp(word, "http://", 7) || !strncasecmp(word, "https://", 8)) {
      if (want != 5 && nLinks < 3 && word[8]) snprintf(links[nLinks++], sizeof links[0], "%s", word);
      want = 0; continue;
    }
    if (want == 1) { snprintf(o->user, sizeof o->user, "%s", word); want = 0; continue; }
    if (want == 2) { snprintf(o->password, sizeof o->password, "%s", word); want = 0; continue; }
    if (want == 4) { snprintf(port, sizeof port, "%s", word); want = 0; continue; }
    if (label(word, n, &what)) { if (what) want = what; continue; }
    if (isHost(word, n) && nLinks < 3) { snprintf(links[nLinks++], sizeof links[0], "http://%.700s", word); want = 0; continue; }
    want = 0;
    if (nRest < 2) snprintf(rest[nRest++], sizeof rest[0], "%s", word);
  }
  if (!nLinks) return LS_NONE;
  if (!o->user[0] && nRest) { snprintf(o->user, sizeof o->user, "%s", rest[0]); if (!o->password[0] && nRest > 1) snprintf(o->password, sizeof o->password, "%s", rest[1]); }
  else if (o->user[0] && !o->password[0] && nRest) snprintf(o->password, sizeof o->password, "%s", rest[0]);
  // A link to a list that carries the login says the same as the login, and the login can
  // tell more: its groups without the films, and its own guide.
  for (int i = 0; i < nLinks; i++) {
    char u[128], s[128];
    if ((strstr(links[i], "get.php") || strstr(links[i], "player_api.php") || strstr(links[i], "xmltv.php")) &&
        asked(links[i], "username", u, sizeof u) && asked(links[i], "password", s, sizeof s)) {
      memcpy(o->user, u, sizeof u); memcpy(o->password, s, sizeof s);
      hostOnly(links[i], o->url, sizeof o->url);
      return o->kind = LS_LOGIN;
    }
  }
  if (o->mac[0]) { hostOnly(links[0], o->url, sizeof o->url); return o->kind = LS_PORTAL; }
  if (o->user[0] && o->password[0]) {
    hostOnly(links[0], o->url, sizeof o->url);
    if (port[0] && !strchr(strstr(o->url, "://") + 3, ':')) { size_t l = strlen(o->url); snprintf(o->url + l, sizeof o->url - l, ":%s", port); }
    return o->kind = LS_LOGIN;
  }
  o->user[0] = o->password[0] = 0;
  snprintf(o->url, sizeof o->url, "%s", links[0]);
  return o->kind = LS_LINK;
}
