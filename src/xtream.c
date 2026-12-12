#include "xtream.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "profiles.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>

#define XT_FILE_FMT   "xtream-p%d.txt"
#define XT_MAX_CAT   256
#define XT_DEADLINE_S   20

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
// Xtream proxy only on Tizen (see chamar). NV_XTREAM_PROXY_TEST turns the branch
// on in a native build so tests/xtream.sh can check the built url without emcc.
#if defined(__EMSCRIPTEN__) || defined(NV_XTREAM_PROXY_TEST)
#define XT_PROXY 1
#else
#define XT_PROXY 0
#endif

// --- registration ---------------------------------------------------------
// The same design as stalker.c: a lock for the registration, read by the guide thread
// and the drawing one (Settings shows the server), reloaded when the active
// profile changes.
static char server[256];      // with scheme, no trailing slash
static char user[96];
static char password[96];
static int  profileRead = -1;
static int  was_read;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static const char *file(void) {
  static char name_str[40];
  snprintf(name_str, sizeof name_str, XT_FILE_FMT, profiles_active());
  return name_str;
}

// "meu.servidor.tv:8080", "http://meu.servidor.tv:8080/", "https://x/y" —
// everything becomes "<scheme>://<host[:port]>". Without a scheme, http: is what
// Xtream providers deliver in the overwhelming majority, and port 8080 has no
// TLS behind it.
static void normalizeServer(const char *entry, char *dst, unsigned size) {
  const char *p = entry ? entry : "";
  const char *schema = "http://";
  const char *bar;
  char host[256];
  unsigned n;
  while (*p == ' ') p++;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) { p += 8; schema = "https://"; }
  bar = strchr(p, '/');
  n = bar ? (unsigned)(bar - p) : (unsigned)strlen(p);
  if (n >= sizeof host) n = sizeof host - 1;
  memcpy(host, p, n); host[n] = 0;
  while (n > 0 && (host[n - 1] == '/' || host[n - 1] == ' ')) host[--n] = 0;
  if (!n) { dst[0] = 0; return; }
  snprintf(dst, size, "%s%s", schema, host);
}

static void loadLocked(void) {
  int p = profiles_active();
  char *b, *line, *end_pos;
  if (was_read && p == profileRead) return;
  profileRead = p; was_read = 1;
  server[0] = user[0] = password[0] = 0;
  b = data_read(file());
  if (!b) return;
  for (line = b; *line; line = end_pos) {
    char *sep;
    end_pos = strchr(line, '\n');
    if (end_pos) *end_pos++ = 0; else end_pos = line + strlen(line);
    if (line[0] == '#' || !line[0]) continue;
    sep = strchr(line, '\t');
    if (!sep) continue;
    *sep++ = 0;
    if (!strcmp(line, "servidor")) snprintf(server, sizeof server, "%s", sep);
    else if (!strcmp(line, "usuario")) snprintf(user, sizeof user, "%s", sep);
    else if (!strcmp(line, "senha")) snprintf(password, sizeof password, "%s", sep);
  }
  free(b);
}

void xtream_load(void) {
  pthread_mutex_lock(&lock);
  loadLocked();
  pthread_mutex_unlock(&lock);
}

static void write_out(void) {
  char txt[640];
  snprintf(txt, sizeof txt,
           "# CREDENCIAL. Usuario e senha do Xtream vao dentro de toda URL de\n"
           "# canal: valem como a assinatura. Nao versionar, nao empacotar, nao\n"
           "# colar em issue nem em log.\n"
           "servidor\t%s\nusuario\t%s\nsenha\t%s\n", server, user, password);
  data_write(file(), txt);
}

// Three setters and not one: the screen edits one field at a time, and a single setter would
// force it to read the password in clear just to rewrite it when changing the server.
void xtream_set_server(const char *s) {
  pthread_mutex_lock(&lock);
  loadLocked();
  normalizeServer(s, server, sizeof server);
  write_out();
  pthread_mutex_unlock(&lock);
}
void xtream_set_user(const char *u) {
  pthread_mutex_lock(&lock);
  loadLocked();
  snprintf(user, sizeof user, "%s", u ? u : "");
  write_out();
  pthread_mutex_unlock(&lock);
}
void xtream_set_password(const char *s) {
  pthread_mutex_lock(&lock);
  loadLocked();
  snprintf(password, sizeof password, "%s", s ? s : "");
  write_out();
  pthread_mutex_unlock(&lock);
}

void xtream_forget(void) {
  pthread_mutex_lock(&lock);
  data_erase(file());
  server[0] = user[0] = password[0] = 0;
  was_read = 1; profileRead = profiles_active();
  pthread_mutex_unlock(&lock);
}

int xtream_configured(void) {
  int ok;
  pthread_mutex_lock(&lock);
  loadLocked();
  ok = server[0] && user[0] && password[0];
  pthread_mutex_unlock(&lock);
  return ok;
}

const char *xtream_server_short(void) {
  static char short_[128];
  const char *p;
  pthread_mutex_lock(&lock);
  loadLocked();
  p = server;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) p += 8;
  snprintf(short_, sizeof short_, "%s", p[0] ? p : "-");
  pthread_mutex_unlock(&lock);
  return short_;
}

const char *xtream_user(void) {
  static char u[96];
  pthread_mutex_lock(&lock);
  loadLocked();
  snprintf(u, sizeof u, "%s", user[0] ? user : "-");
  pthread_mutex_unlock(&lock);
  return u;
}

const char *xtream_password_masked(void) {
  static char m[64];
  size_t n, k = 0;
  pthread_mutex_lock(&lock);
  loadLocked();
  n = strlen(password);
  if (!n) snprintf(m, sizeof m, "-");
  else {
    // "•" is 3 bytes in UTF-8; up to 12 dots, which is what fits on the line and already
    // says "there is a password" without saying how long.
    if (n > 12) n = 12;
    for (; n; n--) { m[k++] = (char)0xe2; m[k++] = (char)0x80; m[k++] = (char)0xa2; }
    m[k] = 0;
  }
  pthread_mutex_unlock(&lock);
  return m;
}

// --- rede ---------------------------------------------------------------
static void urlenc(const char *s, char *dst, unsigned size) {
  static const char *HEX = "0123456789ABCDEF";
  unsigned k = 0;
  if (!size) return;
  for (; s && *s && k + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
      dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15]; }
  }
  dst[k] = 0;
}

// Copy of the registration under the lock and the call outside it: a 2 MB response
// (server with 20 thousand channels) must not hold up the Settings screen.
static char *call(const char *action) {
  char srv[256], u[300], s[300], url[1100];
  pthread_mutex_lock(&lock);
  loadLocked();
  snprintf(srv, sizeof srv, "%s", server);
  urlenc(user, u, sizeof u);
  urlenc(password, s, sizeof s);
  pthread_mutex_unlock(&lock);
  if (!srv[0] || !u[0] || !s[0]) return NULL;
  snprintf(url, sizeof url, "%s/player_api.php?username=%s&password=%s&action=%s",
           srv, u, s, action);
#if XT_PROXY
  // SAMSUNG (#112): Tizen's Chromium blocks EVERY `http://` leaving the app
  // (log D1 1647, 1.4.1: the list died here with the panel answering CORS),
  // and almost every Xtream panel is http. The recommendations service (https)
  // relays only player_api.php — see servidor/recomendacoes/src/xtream.js,
  // which also says what it sees (the credential in transit, never stored nor
  // logged). https:// stays direct: it has no block and does not need a
  // third party in the middle. The video does NOT go through there: xtream_url goes straight
  // to AVPlay. Without NV_REC_URL in the build it stays as before (direct, and fails).
  //
  // POST WITH THE URL IN THE BODY, and not GET ?u=: with GET `wrangler tail`
  // printed the incoming url with user and password (measured on deploy
  // 748f61f7). text/plain is a CORS "simple" type: no preflight.
  if (NV_REC_URL[0] && !strncmp(srv, "http://", 7)) {
    static const char *const cab[] = { "Content-Type: text/plain", NULL };
    char via[300];
    int st = 0;
    char *r;
    snprintf(via, sizeof via, "%s/v1/xtream", NV_REC_URL);
    r = net_post_st(via, XT_DEADLINE_S, cab, url, &st);
    // The same contract as the direct GET: 4xx/5xx (from the panel, relayed, or from the
    // worker itself) is "did not respond", NULL.
    if (r && st >= 400) { free(r); r = NULL; }
    return r;
  }
#endif
  return net_download(url, XT_DEADLINE_S);
}

// --- canais -------------------------------------------------------------
typedef struct { char id[24]; char name_str[64]; } XtCat;

// A field the server sends sometimes as text ("5") and sometimes as a number (5):
// tries both. It is the case of category_id and stream_id, depending on the panel.
static int fieldTextOrNumber(const char *ini, const char *end_pos, const char *key2,
                              char *dst, unsigned size) {
  double v;
  if (js_text(ini, end_pos, key2, dst, size) && dst[0]) return 1;
  v = js_num(ini, end_pos, key2, -1.0);
  if (v < 0.0) { dst[0] = 0; return 0; }
  snprintf(dst, size, "%.0f", v);
  return 1;
}

static int readCategories(XtCat *cats, int max) {
  char *body_text = call("get_live_categories");
  const char *p;
  int n = 0;
  if (!body_text) return 0;
  p = strchr(body_text, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *end_pos;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    end_pos = js_end(p);
    if (!end_pos) break;
    if (fieldTextOrNumber(p, end_pos, "category_id", cats[n].id, sizeof cats[n].id) &&
        js_text(p, end_pos, "category_name", cats[n].name_str, sizeof cats[n].name_str))
      n++;
    p = js_next(end_pos);
  }
  free(body_text);
  return n;
}

static const char *nameDaCategory(const XtCat *cats, int n, const char *id) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(cats[i].id, id)) return cats[i].name_str;
  return "Other";
}

// Written only by the guide thread (the only one that calls xtream_channels) and read by the
// same thread before publishing: needs no lock.
static int lastCrash = XT_OK;
int xtream_last_crash(void) { return lastCrash; }

int xtream_channels(XtreamChannel *out2, int max) {
  static XtCat cats[XT_MAX_CAT];
  int nCat, n = 0;
  char *body_text;
  const char *p;
  lastCrash = XT_OK;
  if (!xtream_configured() || !out2 || max < 1) return 0;
  nCat = readCategories(cats, XT_MAX_CAT);
  body_text = call("get_live_streams");
  if (!body_text) {
    printf("[xtream] server didn't answer the channel list\n");
    lastCrash = XT_NO_REPLY;
    return 0;
  }
  // A wrong credential is not "[]": the server answers {"user_info":{"auth":0}}
  // or an error page. With no array at the root, that is what it is.
  p = strchr(body_text, '[');
  if (!p || (body_text[0] != '[' && strstr(body_text, "\"auth\":0"))) {
    printf("[xtream] server refused the credential (auth 0)\n");
    lastCrash = XT_REFUSED;
    free(body_text);
    return 0;
  }
  p++;
  while (p && *p && n < max) {
    const char *end_pos;
    char sid[24], cat[24];
    XtreamChannel c;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    end_pos = js_end(p);
    if (!end_pos) break;
    memset(&c, 0, sizeof c);
    if (fieldTextOrNumber(p, end_pos, "stream_id", sid, sizeof sid) &&
        js_text(p, end_pos, "name", c.name_str, sizeof c.name_str) && c.name_str[0]) {
      snprintf(c.id, sizeof c.id, "xtream:%s", sid);
      js_text(p, end_pos, "stream_icon", c.logo, sizeof c.logo);
      js_text(p, end_pos, "epg_channel_id", c.epgId, sizeof c.epgId);
      if (!fieldTextOrNumber(p, end_pos, "category_id", cat, sizeof cat)) cat[0] = 0;
      snprintf(c.category, sizeof c.category, "%s", nameDaCategory(cats, nCat, cat));
      out2[n++] = c;
    }
    p = js_next(end_pos);
  }
  free(body_text);
  // Count, and only that: server, user and password do not go into the log (log.c
  // draws stdout on the screen).
  printf("[xtream] %d channel(s) in %d category(ies)\n", n, nCat);
  return n;
}

// --- reproducao ---------------------------------------------------------
int xtream_e_id(const char *id) {
  return id && !strncmp(id, "xtream:", 7);
}

int xtream_url(const char *id, char *url, unsigned n) {
  char u[300], s[300];
  if (!xtream_e_id(id) || !url || n < 2) return 0;
  pthread_mutex_lock(&lock);
  loadLocked();
  if (!server[0] || !user[0] || !password[0]) { pthread_mutex_unlock(&lock); return 0; }
  urlenc(user, u, sizeof u);
  urlenc(password, s, sizeof s);
  // .m3u8 and not .ts: LG's pipeline plays live HLS well (it is what the channel
  // addons deliver); raw .ts is a stream with no index, which uMS
  // accepts but with unpredictable buffering.
  snprintf(url, n, "%s/live/%s/%s/%s.m3u8", server, u, s, id + 7);
  pthread_mutex_unlock(&lock);
  return 1;
}
