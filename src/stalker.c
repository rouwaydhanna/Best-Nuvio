#include "stalker.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "profiles.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>

#define ST_FILE_FMT     "stalker-p%d.txt"
#define ST_MAX_CHANNEL   1200
#define ST_PAGE_MAX  64      // page cap; large portals stop earlier
#define ST_DEADLINE_S     15
// Token renewal floor. The 401 is the real signal and it is what rules; this
// only covers the case where the portal accepts the old token for the LIST and
// refuses it for create_link — seen on portals that separate the two validations.
// Renewing before touching costs one request and keeps the zap from dying on the spot.
#define ST_TOKEN_VALID_S (55 * 60)

typedef struct { char id[80], cmd[192]; } StCmd;

static char portal[256];      // already-normalized base, no trailing slash
static char mac[32];
static char deviceId[80];
static char serial[64];
static char token[128];
static char path_str[64];      // endpoint that answered ("/server/load.php"...)
static time_t tokenEm;
static int   profileRead = -1;
static int   was_read;

static StCmd table[ST_MAX_CHANNEL];
static int   nTable;

// ONE lock for the session (token/path) and another for the cmd table. There are
// two because the owners are different: the guide thread writes the table while
// the playback thread may be renewing the token. A single lock would make
// create_link wait for the end of a 1200-channel listing.
static pthread_mutex_t lockSession = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lockTable = PTHREAD_MUTEX_INITIALIZER;

// ---------------------------------------------------------------- utilidades

// Percent-encode what goes in a query. The portal's `cmd` has spaces and ":" and
// "/" — without this create_link receives a command cut at the first space and
// returns another channel's link, or none.
static void urlenc(const char *s, char *dst, unsigned size) {
  static const char *HEX = "0123456789ABCDEF";
  unsigned k = 0;
  if (!size) return;
  for (; s && *s && k + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[k++] = (char)c;
    } else {
      dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15];
    }
  }
  dst[k] = 0;
}

// Strips scheme, trailing slash and any path the person pasted along
// ("http://portal.tv:8080/c/" and "portal.tv:8080" must become the same thing).
static void normalizePortal(const char *entry, char *dst, unsigned size) {
  const char *p = entry ? entry : "";
  const char *bar;
  char host[256];
  unsigned n;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) p += 8;
  bar = strchr(p, '/');
  n = bar ? (unsigned)(bar - p) : (unsigned)strlen(p);
  if (n >= sizeof host) n = sizeof host - 1;
  memcpy(host, p, n); host[n] = 0;
  while (n > 0 && (host[n - 1] == '/' || host[n - 1] == ' ')) host[--n] = 0;
  // The scheme comes back as http: a Stalker portal with TLS is rare, and when one exists
  // the host usually comes with an explicit port 443 — in which case whoever configured it
  // typed https and the normalization above removed it. Preferring http here is what
  // works on real portals; a broken https would show up as "no
  // response", which is the same diagnosis as a wrong portal.
  snprintf(dst, size, "http://%s", host);
}

// ----------------------------------------------------------------- cadastro

static const char *file(void) {
  static char name_str[64];
  snprintf(name_str, sizeof name_str, ST_FILE_FMT, profiles_active());
  return name_str;
}

static void clearSession(void) {
  token[0] = 0; path_str[0] = 0; tokenEm = 0;
}

// Body of the read, WITHOUT locking: the caller already holds lockSession. It exists
// separately because the setters need to read-and-write in a single critical section.
static void loadLocked(void) {
  int p = profiles_active();
  char *b, *line, *end_pos;
  if (was_read && p == profileRead) return;
  profileRead = p; was_read = 1;
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  clearSession();
  pthread_mutex_lock(&lockTable); nTable = 0; pthread_mutex_unlock(&lockTable);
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
    if (!strcmp(line, "portal")) snprintf(portal, sizeof portal, "%s", sep);
    else if (!strcmp(line, "mac")) snprintf(mac, sizeof mac, "%s", sep);
    else if (!strcmp(line, "device")) snprintf(deviceId, sizeof deviceId, "%s", sep);
    else if (!strcmp(line, "serial")) snprintf(serial, sizeof serial, "%s", sep);
  }
  free(b);
}

// THE RECORD IS READ BY TWO THREADS: the guide's (which lists channels) and the
// draw thread's (which shows the masked portal in Settings). Without the lock, a
// profile switch would zero `portal` in the middle of a `chamar` that just copied it.
void stalker_load(void) {
  pthread_mutex_lock(&lockSession);
  loadLocked();
  pthread_mutex_unlock(&lockSession);
}

static void write_out(void) {
  char txt[720];
  // THE COMMENT GOES IN THE FILE, as in lists.c: whoever finds it first
  // will be someone debugging another person's TV — and needs to know right away that
  // it is not configuration, it is a credential.
  snprintf(txt, sizeof txt,
           "# CREDENCIAL. O MAC autentica a assinatura de quem configurou este\n"
           "# portal, como uma senha. Nao versionar, nao empacotar, nao colar\n"
           "# em issue nem em log.\n"
           "portal\t%s\nmac\t%s\ndevice\t%s\nserial\t%s\n",
           portal, mac, deviceId, serial);
  data_write(file(), txt);
}

// TWO FIELDS, TWO SETTERS, and not one `definir` with everything. The Settings screen
// edits one at a time, and a single setter would force it to read the current MAC to
// rewrite it when changing only the address — that is, to hand the credential back
// in clear text to the draw layer just to be able to write it back.
void stalker_set_portal(const char *p) {
  pthread_mutex_lock(&lockSession);
  loadLocked();
  normalizePortal(p, portal, sizeof portal);
  clearSession();
  write_out();
  pthread_mutex_unlock(&lockSession);
  pthread_mutex_lock(&lockTable); nTable = 0; pthread_mutex_unlock(&lockTable);
}

void stalker_set_mac(const char *m) {
  pthread_mutex_lock(&lockSession);
  loadLocked();
  snprintf(mac, sizeof mac, "%s", m ? m : "");
  clearSession();
  write_out();
  pthread_mutex_unlock(&lockSession);
  pthread_mutex_lock(&lockTable); nTable = 0; pthread_mutex_unlock(&lockTable);
}

void stalker_set_device(const char *d, const char *be) {
  pthread_mutex_lock(&lockSession);
  loadLocked();
  snprintf(deviceId, sizeof deviceId, "%s", d ? d : "");
  snprintf(serial, sizeof serial, "%s", be ? be : "");
  clearSession();
  write_out();
  pthread_mutex_unlock(&lockSession);
}

void stalker_forget(void) {
  pthread_mutex_lock(&lockSession);
  data_erase(file());
  portal[0] = mac[0] = deviceId[0] = serial[0] = 0;
  clearSession();
  was_read = 1; profileRead = profiles_active();
  pthread_mutex_unlock(&lockSession);
  pthread_mutex_lock(&lockTable); nTable = 0; pthread_mutex_unlock(&lockTable);
}

int stalker_configured(void) {
  int ok;
  pthread_mutex_lock(&lockSession);
  loadLocked();
  ok = portal[0] && mac[0];
  pthread_mutex_unlock(&lockSession);
  return ok;
}

const char *stalker_portal_short(void) {
  static char short_[128];
  const char *p;
  pthread_mutex_lock(&lockSession);
  loadLocked();
  p = portal;
  if (!strncmp(p, "http://", 7)) p += 7;
  snprintf(short_, sizeof short_, "%s", p[0] ? p : "-");
  pthread_mutex_unlock(&lockSession);
  return short_;
}

const char *stalker_mac_masked(void) {
  static char m[24];
  size_t n;
  pthread_mutex_lock(&lockSession);
  loadLocked();
  n = strlen(mac);
  // The last two octets are enough for the person to recognize WHICH record is
  // there without the screen (or a photo of it in an issue) giving away the whole value.
  if (n < 5) snprintf(m, sizeof m, "%s", mac[0] ? "··" : "-");
  else       snprintf(m, sizeof m, "··:··:··:··:%s", mac + n - 5);
  pthread_mutex_unlock(&lockSession);
  return m;
}

// ------------------------------------------------------------------ session

// Builds the STB headers. Kept together because they only make sense together:
// a portal that checks one of them usually checks all four.
static void headers(const char *portalLocal, const char *macLocal,
                       const char *cab[7], const char *tok,
                       char *lineCookie, unsigned sizeCookie,
                       char *lineAuth, unsigned sizeAuth, char *lineRef,
                       unsigned sizeRef) {
  int k = 0;
  snprintf(lineCookie, sizeCookie,
           "Cookie: mac=%s; stb_lang=en; timezone=Europe/Kiev", macLocal);
  snprintf(lineRef, sizeRef, "Referer: %s/c/", portalLocal);
  cab[k++] = lineCookie;
  cab[k++] = lineRef;
  cab[k++] = "User-Agent: Mozilla/5.0 (QtEmbedded; U; Linux; C) "
             "AppleWebKit/533.3 (KHTML, like Gecko) MAG200 stbapp ver: 2 "
             "rev: 250 Safari/533.3";
  cab[k++] = "X-User-Agent: Model: MAG250; Link: WiFi";
  cab[k++] = "Accept: */*";
  if (tok && tok[0]) {
    snprintf(lineAuth, sizeAuth, "Authorization: Bearer %s", tok);
    cab[k++] = lineAuth;
  }
  cab[k] = NULL;
}

// One raw request, no re-handshake. Takes the route and token BY COPY on
// purpose: the HTTP takes seconds and runs OUTSIDE the lock, so reading the global `token` or
// `caminho` here would be reading them while another thread rewrites them.
static char *ask_for(const char *portalLocal, const char *macLocal,
                   const char *route, const char *tok, const char *query) {
  const char *cab[7];
  char url[2048], c1[128], c2[192], c3[320];
  headers(portalLocal, macLocal, cab, tok, c1, sizeof c1, c2, sizeof c2, c3, sizeof c3);
  snprintf(url, sizeof url, "%s%s?%s&JsHttpRequest=1-xml", portalLocal, route, query);
  return net_download_with(url, ST_DEADLINE_S, cab);
}

// A useful response is one that carries the `js` object. A portal that refused the token returns
// an empty body, a login HTML, or a fake `js` — and none of them has the requested
// field. Treating "no js" as "token died" is what makes the renewal fire
// in the real case, where the 401 does not always come with a code.
static int hasJs(const char *body_text) {
  return body_text && strstr(body_text, "\"js\"") != NULL;
}

// Known portal paths. The order is how often they appear.
static const char *ROUTES[] = {
  "/server/load.php", "/portal.php", "/stalker_portal/server/load.php", NULL
};

// Redoes the handshake and stores the token. ALWAYS called with lockSession held.
static int handshakeLocked(void) {
  int i;
  token[0] = 0;
  for (i = 0; ROUTES[i]; i++) {
    char *body_text;
    // A route that already proved to work goes first on later attempts; on the
    // first, `caminho` is empty and the sweep follows the order above.
    const char *route = path_str[0] ? path_str : ROUTES[i];
    body_text = ask_for(portal, mac, route, "", "type=stb&action=handshake&token=&prehash=0");
    if (hasJs(body_text)) {
      char t[128];
      if (js_text_root(body_text, "token", t, sizeof t) && t[0]) {
        snprintf(token, sizeof token, "%s", t);
        snprintf(path_str, sizeof path_str, "%s", route);
        tokenEm = time(NULL);
        free(body_text);
        // get_profile confirms the MAC. A portal that refuses the signature answers
        // here, and not in the handshake — without this call the app would only find out at
        // create_link, with the person already looking at the loading screen.
        body_text = ask_for(portal, mac, path_str, token, "type=stb&action=get_profile&hd=1&num_banks=2"
                                           "&stb_type=MAG250&image_version=218&auth_second_step=0");
        if (body_text) free(body_text);
        return 1;
      }
    }
    if (body_text) free(body_text);
    // The remembered route failed: forget it and sweep again from the start.
    if (path_str[0]) { path_str[0] = 0; i = -1; }
  }
  return 0;
}

// The ONLY exit door to the portal. Everything goes through here, which is why
// token renewal exists in one place only.
//
// The mutex is not excess zeal: the guide thread (list) and the playback thread
// (create_link) call concurrently. Two handshakes in parallel generate two
// tokens and the second invalidates the first — the symptom would be a list that
// loads and a channel that does not open, alternating, with no error at all in the log.
static char *call(const char *query, int renewBefore) {
  char tok[128], route[64];
  char portalLocal[256], macLocal[32];
  char *body_text;

  // THE LOCK COVERS THE TOKEN, NOT THE REQUEST. This was the most
  // important fix in this module: with `pedir` inside the lock, a create_link
  // fired by the zap sat waiting for the ENTIRE guide LISTING to finish —
  // up to 64 pages of 15 s — and the screen froze on "loading". What needs
  // to be serialized is the token renewal, which takes milliseconds, and not the
  // HTTP, which takes seconds.
  pthread_mutex_lock(&lockSession);
  if (!portal[0] || !mac[0]) { pthread_mutex_unlock(&lockSession); return NULL; }
  // The request keeps the record it found under the lock. It does not use global
  // copies: the guide may start another request while this HTTP waits.
  snprintf(portalLocal, sizeof portalLocal, "%s", portal);
  snprintf(macLocal, sizeof macLocal, "%s", mac);
  if (!token[0] ||
      (renewBefore && tokenEm && time(NULL) - tokenEm > ST_TOKEN_VALID_S)) {
    if (!handshakeLocked()) { pthread_mutex_unlock(&lockSession); return NULL; }
  }
  snprintf(tok, sizeof tok, "%s", token);
  snprintf(route, sizeof route, "%s", path_str);
  pthread_mutex_unlock(&lockSession);

  body_text = ask_for(portalLocal, macLocal, route, tok, query);
  if (hasJs(body_text)) return body_text;
  if (body_text) free(body_text);

  // ONE renewal and ONE retry. More than that becomes a loop against a portal that
  // is simply down, and each round costs two HTTP calls.
  //
  // Two threads arriving here together renew in line, not in parallel: the
  // second finds an ALREADY new token and does not redo the handshake — which is why
  // the comparison with `tok`, the token this request used. Without it, two
  // handshakes in a row would generate two tokens and the second would invalidate the
  // first.
  pthread_mutex_lock(&lockSession);
  if (!strcmp(tok, token) && !handshakeLocked()) {
    pthread_mutex_unlock(&lockSession);
    return NULL;
  }
  snprintf(tok, sizeof tok, "%s", token);
  snprintf(route, sizeof route, "%s", path_str);
  pthread_mutex_unlock(&lockSession);

  body_text = ask_for(portalLocal, macLocal, route, tok, query);
  if (hasJs(body_text)) return body_text;
  if (body_text) free(body_text);
  return NULL;
}

// ------------------------------------------------------------------ canais

static void tableBy(const char *id, const char *cmd) {
  int i;
  pthread_mutex_lock(&lockTable);
  for (i = 0; i < nTable; i++)
    if (!strcmp(table[i].id, id)) break;
  if (i == nTable && nTable < ST_MAX_CHANNEL) nTable++;
  if (i < ST_MAX_CHANNEL) {
    snprintf(table[i].id, sizeof table[i].id, "%s", id);
    snprintf(table[i].cmd, sizeof table[i].cmd, "%s", cmd);
  }
  pthread_mutex_unlock(&lockTable);
}

#define ST_MAX_GEN 64
typedef struct { char id[24], title_text[64]; } StGen;

static int readGenres(StGen *gen, int max) {
  char *body_text = call("type=itv&action=get_genres", 0);
  const char *p;
  int n = 0;
  if (!body_text) return 0;
  p = strstr(body_text, "\"js\"");
  p = p ? strchr(p, '[') : NULL;
  p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *end_pos = js_end(p);
    if (!end_pos) break;
    if (js_text(p, end_pos, "id", gen[n].id, sizeof gen[n].id) &&
        js_text(p, end_pos, "title", gen[n].title_text, sizeof gen[n].title_text))
      n++;
    p = js_next(end_pos);
  }
  free(body_text);
  return n;
}

// Category name from the tv_genre_id. Genres are a short list (dozens)
// and linear search costs less than maintaining an index.
static const char *titleOfGenre(const StGen *gen, int nGen, const char *id) {
  int i;
  for (i = 0; i < nGen; i++) if (!strcmp(gen[i].id, id)) return gen[i].title_text;
  return "Other";
}

int stalker_channels(StalkerChannel *out2, int max) {
  StGen gen[ST_MAX_GEN];
  int nGen, page, n = 0;
  if (!stalker_configured() || !out2 || max < 1) return 0;
  nGen = readGenres(gen, ST_MAX_GEN);

  // genre=* brings ALL channels in one paginated sweep, with each one's genre
  // in the item itself. Asking genre by genre would be one request per
  // category — on a portal with 40 genres, 40 round trips just to build the same list.
  for (page = 1; page <= ST_PAGE_MAX && n < max; page++) {
    char query[128];
    char *body_text;
    const char *p;
    int noCycle = 0;
    snprintf(query, sizeof query,
             "type=itv&action=get_ordered_list&genre=*&force_ch_link_check="
             "&fav=0&sortby=number&hd=0&p=%d", page);
    body_text = call(query, 0);
    if (!body_text) break;
    p = strstr(body_text, "\"data\"");
    p = p ? strchr(p, '[') : NULL;
    p = p ? p + 1 : NULL;
    while (p && *p && n < max) {
      const char *end_pos = js_end(p);
      char id[48], cmd[192], genId[24];
      StalkerChannel c;
      if (!end_pos) break;
      memset(&c, 0, sizeof c);
      if (js_text(p, end_pos, "id", id, sizeof id) &&
          js_text(p, end_pos, "name", c.name_str, sizeof c.name_str)) {
        snprintf(c.id, sizeof c.id, "stalker:%s", id);
        js_text(p, end_pos, "logo", c.logo, sizeof c.logo);
        if (!js_text(p, end_pos, "tv_genre_id", genId, sizeof genId)) genId[0] = 0;
        snprintf(c.category, sizeof c.category, "%s",
                 titleOfGenre(gen, nGen, genId));
        if (js_text(p, end_pos, "cmd", cmd, sizeof cmd) && cmd[0])
          tableBy(c.id, cmd);
        out2[n++] = c;
        noCycle++;
      }
      p = js_next(end_pos);
    }
    free(body_text);
    if (!noCycle) break;   // pagina vazia: acabou
  }
  // COUNT, and only the count. Portal, MAC and token do not go in the log: log.c
  // reads the app's stdout and draws it ON SCREEN (see the note at the top of the header).
  printf("[stalker] portal ok, %d channel(s) in %d category(ies)\n", n, nGen);
  return n;
}

// ------------------------------------------------------------- reproducao

int stalker_e_id(const char *id) {
  return id && !strncmp(id, "stalker:", 8);
}

static int cmdOf(const char *id, char *dst, unsigned size) {
  int i, found = 0;
  pthread_mutex_lock(&lockTable);
  for (i = 0; i < nTable; i++)
    if (!strcmp(table[i].id, id)) {
      snprintf(dst, size, "%s", table[i].cmd);
      found = 1;
      break;
    }
  pthread_mutex_unlock(&lockTable);
  return found;
}

int stalker_resolve(const char *id, char *url, unsigned n) {
  char cmd[192];
  if (!stalker_e_id(id) || !cmdOf(id, cmd, sizeof cmd)) return 0;
  return stalker_resolve_cmd(cmd, url, n);
}

int stalker_resolve_cmd(const char *cmd, char *url, unsigned n) {
  char enc[640], query[768];
  char *body_text;
  char raw[1024];
  const char *p;
  if (!cmd || !cmd[0] || !url || n < 2) return 0;
  if (!stalker_configured()) return 0;
  urlenc(cmd, enc, sizeof enc);
  snprintf(query, sizeof query,
           "type=itv&action=create_link&cmd=%s&series=0&forced_storage=0"
           "&disable_ad=0&download=0", enc);
  // 1 in the second argument: THIS is the path that cannot fail from a stale
  // token. The list can be rebuilt without anyone noticing; a zap that dies is
  // the person staring at the screen.
  body_text = call(query, 1);
  if (!body_text) return 0;
  if (!js_text_root(body_text, "cmd", raw, sizeof raw)) {
    free(body_text);
    return 0;
  }
  free(body_text);
  // The portal returns "ffmpeg http://..." (or "auto http://...") in most
  // cases: the first token is the player the STB should use, not part of the
  // URL. Passing that to the pipeline would give an invalid URL with no readable error.
  p = strstr(raw, "http://");
  if (!p) p = strstr(raw, "https://");
  if (!p) return 0;
  snprintf(url, n, "%s", p);
  // A space after the URL (some portals append STB parameters) ends
  // the address: the pipeline does not understand them and they are not missed.
  { char *esp = strchr(url, ' '); if (esp) *esp = 0; }
  return url[0] != 0;
}

int stalker_all(void (*take)(void *u, const char *name, const char *logo, const char *genre, const char *cmd,
                             const char *guideId), void *u) {
  StGen gen[ST_MAX_GEN];
  char *b;
  const char *p;
  int nGen, n = 0;
  if (!stalker_configured()) return 0;
  nGen = readGenres(gen, ST_MAX_GEN);
  // All of them in one answer, which portals give to the box when it starts.
  b = call("type=itv&action=get_all_channels", 1);
  p = b ? strstr(b, "\"data\"") : NULL;
  p = p ? strchr(p, '[') : NULL;
  for (p = p ? strchr(p, '{') : NULL; p && *p == '{'; ) {
    const char *e = js_end(p);
    char name[160], cmd[192], genre[24], logo[400], guide[120];
    if (!e) break;
    if (js_text(p, e, "name", name, sizeof name) && js_text(p, e, "cmd", cmd, sizeof cmd)) {
      if (!js_text(p, e, "tv_genre_id", genre, sizeof genre)) genre[0] = 0;
      if (!js_text(p, e, "logo", logo, sizeof logo) || strncmp(logo, "http", 4)) logo[0] = 0;
      if (!js_text(p, e, "xmltv_id", guide, sizeof guide)) guide[0] = 0;
      take(u, name, logo, titleOfGenre(gen, nGen, genre), cmd, guide);
      n++;
    }
    p = js_next(e);
    while (p && *p && (unsigned char)*p <= ' ') p++;
  }
  free(b);
  return n;
}
