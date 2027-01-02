#define _GNU_SOURCE   // strcasestr
#include "live_store.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "profiles.h"
#include "stalker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/resource.h>
#endif

#define MAX_STREAMS   60000
#define MAX_COPIES    12
#define LINE_MAX_     16384
#define DAY_S         (24 * 3600)
#define BYTES_MAX     (220LL << 20)      // of a list that is being read: films and all
#define WAIT_S        45

// ------------------------------------------------------------- what came, on the disk

static char *listFile(int id, char *dst, unsigned size) {
  char name[48];
  if (id) snprintf(name, sizeof name, "live-list-%d.txt", id);
  else snprintf(name, sizeof name, "live-list-new.txt");
  return data_path(dst, size, name);
}

// One line a stream: address, name, group, guide id, picture, agent, referer. The name of a
// channel never leaves for the log, and its address even less: a login is inside many of them.
typedef struct { char *url, *name, *group, *gid, *logo, *agent, *referer; } Line;

static void putField(FILE *f, const char *s, int last) {
  for (; s && *s; s++) fputc((unsigned char)*s < ' ' ? ' ' : *s, f);
  fputc(last ? '\n' : '\t', f);
}
static void putLine(FILE *f, const char *url, const char *name, const char *group, const char *gid,
                    const char *logo, const char *agent, const char *referer) {
  putField(f, url, 0); putField(f, name, 0); putField(f, group, 0); putField(f, gid, 0);
  putField(f, logo, 0); putField(f, agent, 0); putField(f, referer, 1);
}
static int cutLine(char *s, Line *l) {
  char **f = &l->url;
  for (int i = 0; i < 7; i++) {
    f[i] = s;
    s = strpbrk(s, i < 6 ? "\t" : "\n");
    if (!s) { if (i < 6) return 0; break; }
    *s++ = 0;
  }
  return l->url[0] && l->name[0];
}

// ------------------------------------------------------------- M3U, as it arrives

typedef struct {
  FILE *f;
  char *line;
  int  len, tooLong, n, entry, drm, single;
  atomic_int *soFar;
  volatile int *cancel;
  long long bytes;
  char name[256], group[160], gid[160], logo[600], agent[300], referer[400], extGroup[160], guide[512];
} M3u;

static int attr(const char *s, const char *end, const char *name, char *dst, unsigned size) {
  size_t l = strlen(name);
  dst[0] = 0;
  for (const char *p = s; (p = strcasestr(p, name)) && p < end; p += l) {
    const char *v = p + l, *e;
    if ((p > s && !isspace((unsigned char)p[-1])) || *v != '=') continue;
    v++;
    if (*v == '"') { v++; e = strchr(v, '"'); } else e = v + strcspn(v, " ,\t");
    if (!e || e > end) e = end;
    snprintf(dst, size, "%.*s", (int)(e - v), v);
    return dst[0] != 0;
  }
  return 0;
}
// What a link for Kodi carries behind a bar: "...m3u8|User-Agent=x&Referer=y".
static void behindBar(M3u *m, char *bar) {
  *bar++ = 0;
  for (char *p = bar; p && *p; ) {
    char *e = strchr(p, '&'), *v = strchr(p, '=');
    if (e) *e++ = 0;
    if (v) {
      *v++ = 0;
      if (!strcasecmp(p, "user-agent")) snprintf(m->agent, sizeof m->agent, "%s", v);
      else if (!strcasecmp(p, "referer") || !strcasecmp(p, "referrer")) snprintf(m->referer, sizeof m->referer, "%s", v);
    }
    p = e;
  }
}
static int isFilmFile(const char *url) {
  size_t n = strcspn(url, "?#");
  if (strstr(url, "/movie/") || strstr(url, "/series/")) return 1;
  return n > 4 && (!strncasecmp(url + n - 4, ".mp4", 4) || !strncasecmp(url + n - 4, ".mkv", 4) || !strncasecmp(url + n - 4, ".avi", 4));
}
static void m3uLine(M3u *m) {
  char *s = m->line;
  int n = m->len;
  while (n && (unsigned char)s[n - 1] <= ' ') n--;
  s[n] = 0;
  if (!strncmp(s, "\xef\xbb\xbf", 3)) s += 3;
  while ((unsigned char)*s == ' ' || *s == '\t') s++;
  if (!*s) return;
  if (*s == '#') {
    if (!strncasecmp(s, "#EXTM3U", 7)) {
      const char *end = s + strlen(s);
      char *c;
      if (!m->guide[0] && !attr(s, end, "x-tvg-url", m->guide, sizeof m->guide)) attr(s, end, "url-tvg", m->guide, sizeof m->guide);
      if ((c = strchr(m->guide, ','))) *c = 0;      // several: the first one
    } else if (!strncasecmp(s, "#EXTINF", 7)) {
      // The name is behind the first comma that is not inside quotes.
      const char *c = s;
      int q = 0;
      for (; *c && !(*c == ',' && !q); c++) if (*c == '"') q = !q;
      if (!*c) c = strrchr(s, ',');
      if (!c) c = s + strlen(s);
      m->entry = 1; m->drm = 0;
      m->agent[0] = m->referer[0] = m->name[0] = 0;
      if (*c) snprintf(m->name, sizeof m->name, "%s", c + 1);
      attr(s, c, "group-title", m->group, sizeof m->group);
      if (!attr(s, c, "tvg-id", m->gid, sizeof m->gid)) m->gid[0] = 0;
      attr(s, c, "tvg-logo", m->logo, sizeof m->logo);
      attr(s, c, "http-user-agent", m->agent, sizeof m->agent);
      attr(s, c, "http-referrer", m->referer, sizeof m->referer);
      if (!m->name[0]) attr(s, c, "tvg-name", m->name, sizeof m->name);
    } else if (!strncasecmp(s, "#EXTGRP:", 8)) snprintf(m->extGroup, sizeof m->extGroup, "%s", s + 8);
    else if (!strncasecmp(s, "#EXTVLCOPT:http-user-agent=", 27)) snprintf(m->agent, sizeof m->agent, "%s", s + 27);
    else if (!strncasecmp(s, "#EXTVLCOPT:http-referrer=", 25)) snprintf(m->referer, sizeof m->referer, "%s", s + 25);
    else if (strcasestr(s, "license_key") || strcasestr(s, "license_type")) m->drm = 1;    // locked: the TV has no key
    else if (!strncmp(s, "#EXT-X-", 7)) m->single = 1;      // not a list: a channel by itself
    return;
  }
  if (m->single || !m->entry || m->tooLong) { m->entry = 0; return; }
  m->entry = 0;
  { char *bar = strchr(s, '|'); if (bar) behindBar(m, bar); }
  if (m->drm || !strstr(s, "://") || isFilmFile(s) || m->n >= MAX_STREAMS) return;
  putLine(m->f, s, m->name, m->group[0] ? m->group : m->extGroup, m->gid, m->logo, m->agent, m->referer);
  m->n++;
  if (m->soFar) atomic_store(m->soFar, m->n);
}
static int m3uTake(void *u, const char *d, size_t n) {
  M3u *m = u;
  m->bytes += (long long)n;
  if (m->bytes > BYTES_MAX) return 0;
  while (n) {
    const char *e = memchr(d, '\n', n);
    size_t k = e ? (size_t)(e - d) : n;
    if (m->len + (int)k < LINE_MAX_ - 1) { memcpy(m->line + m->len, d, k); m->len += (int)k; }
    else m->tooLong = 1;
    if (!e) break;
    m3uLine(m);
    m->len = 0; m->tooLong = 0;
    d = e + 1; n -= k + 1;
  }
  return !ferror(m->f);
}
static int m3uStop(void *u) { M3u *m = u; return m->cancel && *m->cancel; }
static void m3uEnd(M3u *m) { if (m->len) m3uLine(m); m->len = 0; }

int live_read_m3u(const char *from, const char *to, char *guide, unsigned size) {
  M3u m;
  char b[4096];
  size_t n;
  FILE *f = fopen(from, "rb");
  memset(&m, 0, sizeof m);
  if (!f) return 0;
  m.line = malloc(LINE_MAX_); m.f = fopen(to, "wb");
  if (m.line && m.f) { while ((n = fread(b, 1, sizeof b, f)) > 0) if (!m3uTake(&m, b, n)) break; m3uEnd(&m); }
  fclose(f); if (m.f) fclose(m.f);
  free(m.line);
  if (guide && size) snprintf(guide, size, "%s", m.guide);
  return m.n;
}

// ------------------------------------------------------------- reading a source

static void encode(const char *s, char *dst, unsigned size) {
  unsigned w = 0;
  for (; *s && w + 4 < size; s++) {
    if (isalnum((unsigned char)*s) || strchr("-_.~", *s)) dst[w++] = *s;
    else w += (unsigned)snprintf(dst + w, size - w, "%%%02X", (unsigned char)*s);
  }
  dst[w] = 0;
}
static int textOrNumber(const char *p, const char *e, const char *key, char *dst, unsigned size) {
  double v;
  if (js_text(p, e, key, dst, size) && dst[0]) return 1;
  v = js_num(p, e, key, -1.0);
  if (v < 0.0) { dst[0] = 0; return 0; }
  snprintf(dst, size, "%.0f", v);
  return 1;
}
static char *askLogin(const LiveSource *s, const char *action, int *status) {
  char u[400], p[400], url[2048];
  encode(s->user, u, sizeof u); encode(s->password, p, sizeof p);
  snprintf(url, sizeof url, "%s/player_api.php?username=%s&password=%s&action=%s", s->url, u, p, action);
  return net_download_st(url, WAIT_S, NULL, status);
}

typedef struct { char id[24], name[100]; } Cat;
// A login tells its channels and their groups itself.
static int readLogin(const LiveSource *s, FILE *f, atomic_int *soFar, int *why) {
  int st = 0, n = 0, nCat = 0, room = 0;
  Cat *cat = NULL;
  const char *p;
  char *b = askLogin(s, "get_live_streams", &st), *c;
  *why = SCAN_SILENT;
  if (!b) { if (st == 401 || st == 403) *why = SCAN_REFUSED; return 0; }
  p = b;
  while (*p && (unsigned char)*p <= ' ') p++;
  if (*p != '[') { *why = SCAN_REFUSED; free(b); return 0; }
  *why = SCAN_EMPTY;
  c = askLogin(s, "get_live_categories", &st);
  for (const char *q = c ? strchr(c, '[') : NULL; q && *q; ) {
    const char *e;
    q += strcspn(q, "{");
    if (!*q || !(e = js_end(q))) break;
    if (nCat == room) { Cat *m = realloc(cat, (size_t)(room += 256) * sizeof *cat); if (!m) break; cat = m; }
    if (textOrNumber(q, e, "category_id", cat[nCat].id, sizeof cat[0].id) && js_text(q, e, "category_name", cat[nCat].name, sizeof cat[0].name)) nCat++;
    q = js_next(e);
  }
  free(c);
  for (p = strchr(p, '{'); p && *p == '{' && n < MAX_STREAMS; ) {
    const char *e = js_end(p), *group = "";
    char id[24], name[256], logo[600], gid[160], in[24], url[40];
    if (!e) break;
    if (textOrNumber(p, e, "stream_id", id, sizeof id) && js_text(p, e, "name", name, sizeof name) && name[0]) {
      if (!js_text(p, e, "stream_icon", logo, sizeof logo)) logo[0] = 0;
      if (!js_text(p, e, "epg_channel_id", gid, sizeof gid)) gid[0] = 0;
      if (textOrNumber(p, e, "category_id", in, sizeof in))
        for (int i = 0; i < nCat; i++) if (!strcmp(cat[i].id, in)) { group = cat[i].name; break; }
      snprintf(url, sizeof url, "login:%s", id);      // the login itself stays with the source
      putLine(f, url, name, group, gid, logo, "", "");
      atomic_store(soFar, ++n);
    }
    p = js_next(e);
    while (p && *p && (unsigned char)*p <= ' ') p++;
  }
  free(b); free(cat);
  return n;
}

typedef struct { FILE *f; int n; atomic_int *soFar; } PortalTake;
static void portalTake(void *u, const char *name, const char *logo, const char *genre, const char *cmd, const char *gid) {
  PortalTake *t = u;
  char url[240];
  if (!name[0] || !cmd[0] || t->n >= MAX_STREAMS) return;
  snprintf(url, sizeof url, "portal:%s", cmd);
  putLine(t->f, url, name, genre, gid, logo, "", "");
  atomic_store(t->soFar, ++t->n);
}

// Reads the whole of a source into `path`. SCAN_READY or why not.
static int readSource(LiveSource *s, const char *path, atomic_int *soFar, volatile int *cancel) {
  char tmp[600];
  FILE *f;
  int n = 0, why = SCAN_SILENT;
  atomic_store(soFar, 0);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  data_fs_lock();
  f = fopen(tmp, "wb");
  data_fs_free();
  if (!f) return SCAN_NO_ROOM;
  if (s->kind == LS_LOGIN) n = readLogin(s, f, soFar, &why);
  else if (s->kind == LS_PORTAL) {
    PortalTake t = { f, 0, soFar };
    n = stalker_all(portalTake, &t);
  } else {
    M3u m;
    NetStream r = { 0 };
    int whole = 0;
    memset(&m, 0, sizeof m);
    m.f = f; m.soFar = soFar; m.cancel = cancel;
    m.line = malloc(LINE_MAX_);
    if (m.line) {
      static const char *const head[] = { "Accept: */*", NULL };
      whole = net_stream(s->url, head, 0, 0, WAIT_S * 1000UL, m3uTake, m3uStop, &m, &r, NULL, 0) || m.bytes > BYTES_MAX;
      m3uEnd(&m);
    }
    free(m.line);
    n = whole ? m.n : 0;                          // half a list is no list
    if (m.single && whole && !n) {                         // the link is a channel, not a list of them
      char host[200] = "";
      const char *h = strstr(s->url, "://");
      if (h) snprintf(host, sizeof host, "%.*s", (int)strcspn(h + 3, "/:?"), h + 3);
      putLine(f, s->url, host[0] ? host : "Channel", "", "", "", "", "");
      atomic_store(soFar, n = 1);
    }
    if (n) snprintf(s->guide, sizeof s->guide, "%s", m.guide);
    why = r.status == 401 || r.status == 403 ? SCAN_REFUSED : r.status >= 200 && r.status < 300 ? SCAN_EMPTY : SCAN_SILENT;
  }
  { int bad = ferror(f);
    data_fs_lock();
    bad |= fclose(f) != 0;
    if (bad) { why = SCAN_NO_ROOM; n = 0; }
    // A source that answers nothing today does not take yesterday's channels away.
    if (n && !(cancel && *cancel)) rename(tmp, path); else unlink(tmp);
    data_mark_dirty(1);
    data_fs_free(); }
  printf("[live] a source was read: %d stream(s)\n", n);
  fflush(stdout);
  if (!n) return why;
  s->streams = n; s->at = (long long)time(NULL);
  return SCAN_READY;
}

// ------------------------------------------------------------- the list

static LiveKey fnv(const char *s, LiveKey h) { for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ULL; return h; }
#define FNV0 1469598103934665603ULL

typedef struct {
  LiveList *l;
  LiveFilter but;                    // of this source
  size_t used, room;
  int chanRoom, streamRoom, groupRoom;
  int *slot; unsigned mask;          // channel by its key
  signed char *kept;                 // of this source, by group: 0 not asked yet, 1 yes, -1 no
  int failed;
} Build;

static unsigned add(Build *b, const char *s) {
  size_t n = strlen(s) + 1, at = b->used;
  if (n == 1) return 0;
  if (at + n > b->room) {
    size_t r = b->room ? b->room * 2 : 1u << 16;
    char *t;
    while (r < at + n) r *= 2;
    t = realloc(b->l->text, r);
    if (!t) { b->failed = 1; return 0; }
    b->l->text = t; b->room = r;
  }
  memcpy(b->l->text + at, s, n);
  b->used += n;
  return (unsigned)at;
}
static int groupOf(Build *b, int country, const char *title, int *last) {
  LiveList *l = b->l;
  char key[72], name[72];
  if (country >= 0) { snprintf(key, sizeof key, "%s", live_country_code(country)); snprintf(name, sizeof name, "%s", live_country_name(country)); }
  else {
    char t[256];
    snprintf(t, sizeof t, "%s", title);
    { char *semi = strchr(t, ';'); if (semi) *semi = 0; }
    for (int n = (int)strlen(t); n && strchr(" |-:", t[n - 1]); ) t[--n] = 0;
    { int a = (int)strspn(t, " |-:"); if (a) memmove(t, t + a, strlen(t + a) + 1); }
    if (!t[0] || !strcasecmp(t, "undefined")) snprintf(t, sizeof t, "Other channels");
    snprintf(name, sizeof name, "%.60s", t);
    for (int n = (int)strlen(name); n && ((unsigned char)name[n - 1] & 0xC0) == 0x80 && n > 56; ) name[--n] = 0;
    snprintf(key, sizeof key, "g:%.66s", name);
  }
  if (*last >= 0 && !strcmp(l->group[*last].key, key)) return *last;
  for (int i = 0; i < l->nGroups; i++) if (!strcmp(l->group[i].key, key)) return *last = i;
  if (l->nGroups == b->groupRoom) {
    int r = b->groupRoom ? b->groupRoom * 2 : 32;
    LiveGroup *g;
    signed char *k;
    if (r > 4096) return -1;
    g = realloc(l->group, (size_t)r * sizeof *g);
    if (!g) { b->failed = 1; return -1; }
    l->group = g;
    k = realloc(b->kept, (size_t)r);
    if (!k) { b->failed = 1; return -1; }
    memset(k + b->groupRoom, 0, (size_t)(r - b->groupRoom));
    b->kept = k; b->groupRoom = r;
  }
  { LiveGroup *g = &l->group[l->nGroups];
    memset(g, 0, sizeof *g);
    memcpy(g->key, key, sizeof key); memcpy(g->name, name, sizeof name);
    g->country = country; }
  return *last = l->nGroups++;
}
static int slotOf(Build *b, LiveKey k) {
  unsigned i = (unsigned)(k ^ (k >> 32)) & b->mask;
  while (b->slot[i] >= 0 && b->l->chan[b->slot[i]].key != k) i = (i + 1) & b->mask;
  return (int)i;
}
static void grow(Build *b) {
  unsigned size = b->mask ? (b->mask + 1) * 2 : 4096;
  int *s = malloc(size * sizeof *s);
  if (!s) { b->failed = 1; return; }
  free(b->slot);
  b->slot = s; b->mask = size - 1;
  for (unsigned i = 0; i < size; i++) s[i] = -1;
  for (int i = 0; i < b->l->n; i++) s[slotOf(b, b->l->chan[i].key)] = i;
}
static void addLine(Build *b, int source, const LiveSource *s, const Line *ln, int linkCountry) {
  static _Thread_local char lastTitle[200];
  static _Thread_local int lastCountry, lastTopic, lastKind, lastGroup, lastSource = -1;
  LiveList *l = b->l;
  char name[160], plain[160], key[200];
  int quality = 2, country, g, at, c, topic, once;
  LiveKey k;
  if (lastSource != source || b->used == 1) { lastSource = source; lastTitle[0] = 1; lastTitle[1] = 0; lastGroup = -1; }
  if (!live_name_clean(ln->name, name, sizeof name, &quality)) return;
  if (strcmp(lastTitle, ln->group)) {
    snprintf(lastTitle, sizeof lastTitle, "%s", ln->group);
    lastCountry = live_country(NULL, ln->group, NULL);
    lastKind = live_kind(ln->group, "");
    lastTopic = live_topic(ln->group, "");
  }
  country = live_country(NULL, NULL, ln->name);
  if (country < 0) country = lastCountry;
  if (country < 0) country = live_country(ln->gid, NULL, NULL);
  if (country < 0) country = linkCountry;
  g = groupOf(b, country, ln->group, &lastGroup);
  if (g < 0 || b->failed) return;
  if (!b->kept[g]) {
    char w[80];
    snprintf(w, sizeof w, "\n%s\n", l->group[g].key);
    b->kept[g] = !s->keep || strstr(s->keep, w) ? 1 : -1;
  }
  if (b->kept[g] < 0 && !b->but.nIn) return;
  live_name_key(name, key, sizeof key);
  k = fnv(country >= 0 ? live_country_code(country) : "?", fnv("|", fnv(key, FNV0)));
  if (!k) k = 1;
  topic = lastTopic ? lastTopic : live_topic("", name);
  once = live_one_show(name);
  if (!b->mask || (unsigned)l->n * 2 > b->mask) { grow(b); if (b->failed) return; }
  at = slotOf(b, k);
  c = b->slot[at];
  // Copies of one channel can stand in groups of other kinds: the first of this source speaks for them.
  if (c >= 0 && l->chan[c].from == source) { topic = l->chan[c].topic; once = l->chan[c].once; }
  if (!live_filter_takes(&b->but, b->kept[g] > 0, k, topic, once)) return;
  if (c < 0) {
    LiveChan *ch;
    if (l->n == b->chanRoom) {
      int r = b->chanRoom ? b->chanRoom * 2 : 512;
      LiveChan *m = realloc(l->chan, (size_t)r * sizeof *m);
      if (!m) { b->failed = 1; return; }
      l->chan = m; b->chanRoom = r;
    }
    live_plain(name, plain, sizeof plain);
    ch = &l->chan[l->n];
    memset(ch, 0, sizeof *ch);
    ch->key = k; ch->group = (short)g; ch->stream = -1;
    ch->name = add(b, name); ch->plain = add(b, plain); ch->logo = add(b, ln->logo); ch->gid = add(b, ln->gid);
    ch->kind = (unsigned char)(lastKind ? lastKind : live_kind("", name));
    ch->tone = (unsigned char)((k >> 20) % 10);
    ch->topic = (unsigned char)topic; ch->once = (unsigned char)once; ch->from = (short)source;
    c = b->slot[at] = l->n++;
  }
  { LiveChan *ch = &l->chan[c];
    LiveStream *st;
    int *into = &ch->stream, me;
    if (ch->nStreams >= MAX_COPIES) return;
    // The same address twice is no second chance.
    for (int i = ch->stream; i >= 0; i = l->stream[i].next) if (!strcmp(LIVE_TEXT(l, l->stream[i].url), ln->url)) return;
    if (l->nStreams == b->streamRoom) {
      int r = b->streamRoom ? b->streamRoom * 2 : 512;
      LiveStream *m = realloc(l->stream, (size_t)r * sizeof *m);
      if (!m) { b->failed = 1; return; }
      l->stream = m; b->streamRoom = r;
    }
    me = l->nStreams++;
    st = &l->stream[me];
    st->source = (short)source; st->quality = (signed char)quality;
    st->url = add(b, ln->url); st->agent = add(b, ln->agent); st->referer = add(b, ln->referer);
    while (*into >= 0 && l->stream[*into].quality >= quality) into = &l->stream[*into].next;
    st->next = *into; *into = me;
    ch->nStreams++;
    if (!ch->hint) ch->hint = st->url;
    if (!ch->gid) ch->gid = add(b, ln->gid);
    if (!ch->logo) ch->logo = add(b, ln->logo); }
}

static LiveGroup *sortGroups;
static int byPlace(const void *a, const void *b) {
  int x = *(const int *)a, y = *(const int *)b, cx = sortGroups[x].country, cy = sortGroups[y].country;
  if ((cx < 0) != (cy < 0)) return cx < 0 ? 1 : -1;
  if (cx != cy) return cx - cy;
  return x - y;
}
static pthread_mutex_t sortLock = PTHREAD_MUTEX_INITIALIZER;

// The groups in their order, without the empty ones, and the channels group by group.
static int settle(LiveList *l) {
  int *order = malloc(sizeof(int) * (size_t)(l->nGroups + 1)), *place = malloc(sizeof(int) * (size_t)(l->nGroups + 1)), n = 0, at = 0;
  LiveGroup *g = malloc(sizeof *g * (size_t)(l->nGroups + 1));
  LiveChan *c = malloc(sizeof *c * (size_t)(l->n + 1));
  if (!order || !place || !g || !c) { free(order); free(place); free(g); free(c); return 0; }
  for (int i = 0; i < l->nGroups; i++) { order[i] = i; l->group[i].n = 0; }
  for (int i = 0; i < l->n; i++) l->group[l->chan[i].group].n++;
  pthread_mutex_lock(&sortLock);
  sortGroups = l->group;
  qsort(order, (size_t)l->nGroups, sizeof *order, byPlace);
  pthread_mutex_unlock(&sortLock);
  for (int i = 0; i < l->nGroups; i++) {
    int o = order[i];
    if (!l->group[o].n) { place[o] = -1; continue; }
    g[n] = l->group[o]; order[n] = at; at += g[n].n; place[o] = n++;
  }
  for (int i = 0; i < l->n; i++) { int p = place[l->chan[i].group]; LiveChan *d = &c[order[p]++]; *d = l->chan[i]; d->group = (short)p; }
  free(l->group); free(l->chan); free(order); free(place);
  l->group = g; l->nGroups = n; l->chan = c;
  return 1;
}

static LiveList *buildFrom(const LiveSource *s, int nSources, int fileOf0) {
  Build b;
  char path[512], *line = malloc(LINE_MAX_);
  memset(&b, 0, sizeof b);
  b.l = calloc(1, sizeof *b.l);
  if (!b.l || !line) { free(b.l); free(line); return NULL; }
  b.l->text = malloc(b.room = 1u << 16);
  if (!b.l->text) { free(b.l); free(line); return NULL; }
  b.l->text[0] = 0; b.used = 1;
  for (int i = 0; i < nSources && !b.failed; i++) {
    FILE *f = listFile(fileOf0 ? 0 : s[i].id, path, sizeof path) ? fopen(path, "rb") : NULL;
    int link = s[i].kind == LS_LINK ? live_country_of_link(s[i].url) : -1;
    if (!f) continue;
    if (b.kept) memset(b.kept, 0, (size_t)b.groupRoom);
    live_filter_read(s[i].but, &b.but);
    while (fgets(line, LINE_MAX_, f) && !b.failed) { Line l; if (cutLine(line, &l)) addLine(&b, i, &s[i], &l, link); }
    fclose(f);
    live_filter_free(&b.but);
  }
  free(b.slot); free(b.kept); free(line);
  if (b.failed || !settle(b.l)) { live_free(b.l); return NULL; }
  { char *t = realloc(b.l->text, b.used); if (t) b.l->text = t; }
  return b.l;
}
LiveList *live_build(const LiveSource *s, int nSources) { return buildFrom(s, nSources, 0); }
void live_free(LiveList *l) {
  if (!l) return;
  free(l->text); free(l->chan); free(l->stream); free(l->group); free(l);
}

int live_find(const LiveList *l, LiveKey key) {
  if (l && key) for (int i = 0; i < l->n; i++) if (l->chan[i].key == key) return i;
  return -1;
}
int live_stream(const LiveList *l, int chan, int i) {
  int s;
  if (!l || chan < 0 || chan >= l->n || i < 0) return -1;
  for (s = l->chan[chan].stream; s >= 0 && i; i--) s = l->stream[s].next;
  return s;
}

// ------------------------------------------------------------- the sources, and the thread

static LiveSource src[LIVE_SOURCES];
static int nSrc, profile = -1, on;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;    // over src: live_address reads it from elsewhere

static LiveList *list;
static unsigned serial;
static int loaded, wantBuild, wantRead, wantScan, wantGroups = -1;

enum { J_BUILD, J_READ, J_SCAN, J_GROUPS };
static struct {
  int kind, n, state;
  LiveSource s[LIVE_SOURCES];        // copies; `keep` too
  LiveList *out;
} job;
static atomic_int running, done, soFar;
static volatile int cancel;
static pthread_t thread;

static int scanState, scanOf = -1, nScan, scanChannels, scanCopies;
static LiveSource scanSrc;
static LiveList *scanList;           // what is being chosen from
static ScanGroup *scanG;

static const char *sourcesFile(void) { static char f[48]; snprintf(f, sizeof f, "live-sources-p%d.txt", profile); return f; }

static char *keepCopy(const char *k) { return k ? strdup(k) : NULL; }
static void save(void) {
  size_t room = 4096, used = 0;
  char *t;
  for (int i = 0; i < nSrc; i++) room += 2600 + (src[i].keep ? strlen(src[i].keep) + 4096 * 8 : 0) + (src[i].but ? strlen(src[i].but) * 2 + 400 : 0);
  if (!(t = malloc(room))) return;
  used += (size_t)snprintf(t, room, "# The logins are in here: never share this file.\n");
  for (int i = 0; i < nSrc; i++) {
    const LiveSource *s = &src[i];
    used += (size_t)snprintf(t + used, room - used, "source\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%lld\t%d\n", s->id, s->kind, s->url, s->user, s->password,
                             s->mac, s->guide, s->at, s->streams);
    for (const char *k = s->keep; k && *k; ) {
      int n;
      while (*k == '\n') k++;
      n = (int)strcspn(k, "\n");
      if (!n) break;
      if (used + (size_t)n + 32 > room) { size_t r = room * 2 + (size_t)n; char *m = realloc(t, r); if (!m) break; t = m; room = r; }
      used += (size_t)snprintf(t + used, room - used, "keep\t%d\t%.*s\n", s->id, n, k);
      k += n;
    }
    for (const char *k = s->but; k && *k; ) {
      int n;
      while (*k == '\n') k++;
      n = (int)strcspn(k, "\n");
      if (!n) break;
      if (used + (size_t)n + 32 > room) { size_t r = room * 2 + (size_t)n; char *m = realloc(t, r); if (!m) break; t = m; room = r; }
      used += (size_t)snprintf(t + used, room - used, "but\t%d\t%.*s\n", s->id, n, k);
      k += n;
    }
  }
  data_write(sourcesFile(), t);
  free(t);
}
static void forget(LiveSource *s) { free(s->keep); free(s->but); memset(s, 0, sizeof *s); }

static char *field(char **p) {
  char *s = *p, *e = s ? strchr(s, '\t') : NULL;
  if (e) *e++ = 0;
  *p = e;
  return s ? s : "";
}
static void load(void) {
  char *b, *l, *end;
  size_t used[LIVE_SOURCES][2] = { { 0 } };     // thousands of single channels: no strlen for each
  pthread_mutex_lock(&lock);
  while (nSrc) forget(&src[--nSrc]);
  profile = profiles_active();
  b = data_read(sourcesFile());
  for (l = b; l && *l; l = end) {
    char *p = l, *what;
    end = strchr(l, '\n');
    if (end) *end++ = 0;
    what = field(&p);
    if (!strcmp(what, "source") && nSrc < LIVE_SOURCES) {
      LiveSource *s = &src[nSrc];
      memset(s, 0, sizeof *s);
      s->id = atoi(field(&p)); s->kind = atoi(field(&p));
      snprintf(s->url, sizeof s->url, "%s", field(&p));
      snprintf(s->user, sizeof s->user, "%s", field(&p));
      snprintf(s->password, sizeof s->password, "%s", field(&p));
      snprintf(s->mac, sizeof s->mac, "%s", field(&p));
      snprintf(s->guide, sizeof s->guide, "%s", field(&p));
      s->at = atoll(field(&p)); s->streams = atoi(field(&p));
      if (s->id > 0 && s->kind > LS_NONE && s->kind <= LS_PORTAL && s->url[0]) nSrc++;
    } else if (!strcmp(what, "keep") || !strcmp(what, "but")) {
      int id = atoi(field(&p));
      const char *k = field(&p);
      for (int i = 0; i < nSrc; i++) if (src[i].id == id && k[0]) {
        char **to = what[0] == 'k' ? &src[i].keep : &src[i].but;
        size_t n = used[i][what[0] != 'k'];
        char *m = realloc(*to, n + strlen(k) + 3);
        if (!m) break;
        *to = m;
        used[i][what[0] != 'k'] = n + (size_t)sprintf(m + n, n ? "%s\n" : "\n%s\n", k);
      }
    }
    if (!end) break;
  }
  free(b);
  pthread_mutex_unlock(&lock);
}

static void *work(void *u) {
  (void)u;
#ifdef __linux__
  setpriority(PRIO_PROCESS, 0, 10);      // the screen and the picture first
#endif
  char path[512];
  if (job.kind == J_SCAN) {
    job.state = listFile(0, path, sizeof path) ? readSource(&job.s[0], path, &soFar, &cancel) : SCAN_NO_ROOM;
    if (job.state == SCAN_READY) job.out = buildFrom(job.s, 1, 1);
  } else if (job.kind == J_GROUPS) {
    free(job.s[0].keep); free(job.s[0].but); job.s[0].keep = job.s[0].but = NULL;
    job.out = live_build(job.s, 1);
    job.state = job.out && job.out->n ? SCAN_READY : SCAN_EMPTY;
  } else {
    if (job.kind == J_READ)
      for (int i = 0; i < job.n && !cancel; i++)
        if ((long long)time(NULL) - job.s[i].at > DAY_S && listFile(job.s[i].id, path, sizeof path)) readSource(&job.s[i], path, &soFar, &cancel);
    if (!cancel) job.out = live_build(job.s, job.n);
  }
  atomic_store(&done, 1);
  return NULL;
}
static void startJob(int kind, const LiveSource *s, int n) {
  memset(&job, 0, sizeof job);
  job.kind = kind; job.n = n;
  for (int i = 0; i < n; i++) { job.s[i] = s[i]; job.s[i].keep = keepCopy(s[i].keep); job.s[i].but = keepCopy(s[i].but); }
  cancel = 0;
  atomic_store(&done, 0);
  atomic_store(&running, 1);
  if (pthread_create(&thread, NULL, work, NULL)) { atomic_store(&running, 0); for (int i = 0; i < n; i++) { free(job.s[i].keep); free(job.s[i].but); } if (kind >= J_SCAN) scanState = SCAN_SILENT; }
}

static void scanClear(void) { live_free(scanList); scanList = NULL; free(scanG); scanG = NULL; nScan = 0; forget(&scanSrc); scanOf = -1; }

static void finish(void) {
  pthread_join(thread, NULL);
  atomic_store(&running, 0);
  if (!on || cancel) live_free(job.out);
  else if (job.kind == J_BUILD || job.kind == J_READ) {
    int changed = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < job.n; i++) for (int j = 0; j < nSrc; j++)
      if (src[j].id == job.s[i].id && src[j].at != job.s[i].at) {
        src[j].at = job.s[i].at; src[j].streams = job.s[i].streams;
        memcpy(src[j].guide, job.s[i].guide, sizeof src[j].guide);
        changed = 1;
      }
    pthread_mutex_unlock(&lock);
    if (changed) save();
    if (job.out) {
      live_list_release(list); list = job.out; list->held = 1; serial++; loaded = 1;
      printf("[live] %d channel(s) in %d group(s), %d stream(s)\n", list->n, list->nGroups, list->nStreams);
      fflush(stdout);
    } else loaded = 1;
  } else if (scanState == SCAN_RUNS) {
    LiveList *l = job.out;
    if (job.kind == J_SCAN) { char *k = scanSrc.keep, *out = scanSrc.but; scanSrc = job.s[0]; scanSrc.keep = k; scanSrc.but = out; }
    scanState = job.state;
    if (l && scanState == SCAN_READY && (scanG = calloc((size_t)l->nGroups + 1, sizeof *scanG))) {
      nScan = l->nGroups; scanChannels = l->n; scanCopies = l->nStreams - l->n;
      for (int i = 0; i < nScan; i++) {
        memcpy(scanG[i].key, l->group[i].key, sizeof scanG[i].key); memcpy(scanG[i].name, l->group[i].name, sizeof scanG[i].name);
        scanG[i].country = l->group[i].country; scanG[i].n = l->group[i].n;
        if (scanSrc.keep) { char w[80]; snprintf(w, sizeof w, "\n%s\n", scanG[i].key); scanG[i].on = strstr(scanSrc.keep, w) != NULL; }
        else scanG[i].on = scanOf >= 0;
      }
    }
    if (nScan) scanList = l; else live_free(l);
  } else live_free(job.out);
  for (int i = 0; i < job.n; i++) { free(job.s[i].keep); free(job.s[i].but); }
  memset(&job, 0, sizeof job);
}

void live_store_start(void) {
  if (on && profile == profiles_active()) return;
  if (on) live_store_stop();
  on = 1; loaded = 0;
  load();
  if (nSrc) wantBuild = 1; else loaded = 1;
}
void live_store_stop(void) {
  if (!on) return;
  on = 0; cancel = 1;
  wantBuild = wantRead = wantScan = 0; wantGroups = -1;
  live_list_release(list); list = NULL; serial++; loaded = 0;
  scanClear(); scanState = SCAN_NONE;
  pthread_mutex_lock(&lock);
  while (nSrc) forget(&src[--nSrc]);
  pthread_mutex_unlock(&lock);
}
void live_store_pump(void) {
  if (atomic_load(&running)) { if (!atomic_load(&done)) return; finish(); }
  if (!on) return;
  if (wantBuild) { wantBuild = 0; startJob(J_BUILD, src, nSrc); }
  else if (wantScan) { wantScan = 0; startJob(J_SCAN, &scanSrc, 1); }
  else if (wantGroups >= 0) { int i = wantGroups; wantGroups = -1; if (i < nSrc) startJob(J_GROUPS, &src[i], 1); }
  else if (wantRead) { wantRead = 0; startJob(J_READ, src, nSrc); }
}
const LiveList *live_list(void) { return list; }
LiveList *live_list_hold(void) { if (list) __atomic_add_fetch(&list->held, 1, __ATOMIC_SEQ_CST); return list; }
void live_list_release(LiveList *l) { if (l && __atomic_sub_fetch(&l->held, 1, __ATOMIC_SEQ_CST) <= 0) live_free(l); }
unsigned live_list_serial(void) { return serial; }
int live_store_busy(void) { return atomic_load(&running) || wantBuild || wantScan || wantRead; }
int live_store_loaded(void) { return loaded; }
void live_store_refresh(int now) {
  if (!on || wantRead) return;
  for (int i = 0; i < nSrc; i++) {
    if (now) src[i].at = 0;
    if ((long long)time(NULL) - src[i].at > DAY_S) wantRead = 1;
  }
}
int live_sources(void) { return nSrc; }
const LiveSource *live_source(int i) { return i >= 0 && i < nSrc ? &src[i] : NULL; }
const char *live_source_name(int i, char *dst, unsigned size) {
  const LiveSource *s = live_source(i);
  const char *h = s ? strstr(s->url, "://") : NULL;
  dst[0] = 0;
  if (h) { h += 3; if (!strncmp(h, "www.", 4)) h += 4; snprintf(dst, size, "%.*s", (int)strcspn(h, "/:?"), h); }
  return dst;
}

int live_login_guide(int i, char *url, unsigned size) {
  char u[400], p[400];
  if (i < 0 || i >= nSrc || src[i].kind != LS_LOGIN) return 0;
  encode(src[i].user, u, sizeof u); encode(src[i].password, p, sizeof p);
  return snprintf(url, size, "%s/xmltv.php?username=%s&password=%s", src[i].url, u, p) < (int)size;
}

int live_address(int source, const char *kept, char *url, unsigned size) {
  LiveSource s;
  char u[400], p[400];
  url[0] = 0;
  if (!strncmp(kept, "portal:", 7)) return stalker_resolve_cmd(kept + 7, url, size);
  if (strncmp(kept, "login:", 6)) { snprintf(url, size, "%s", kept); return url[0] != 0; }
  pthread_mutex_lock(&lock);
  if (source < 0 || source >= nSrc) { pthread_mutex_unlock(&lock); return 0; }
  s = src[source]; s.keep = s.but = NULL;
  pthread_mutex_unlock(&lock);
  encode(s.user, u, sizeof u); encode(s.password, p, sizeof p);
  // .m3u8 and not .ts: see xtream_url.
  snprintf(url, size, "%s/live/%s/%s/%s.m3u8", s.url, u, p, kept + 6);
  return 1;
}

// ------------------------------------------------------------- adding

int live_scan(const LivePaste *w) {
  if (!on || !w || w->kind == LS_NONE) return 0;
  live_scan_drop();
  // The one that is there already is not added twice: its groups open instead.
  for (int i = 0; i < nSrc; i++)
    if (src[i].kind == w->kind && !strcmp(src[i].url, w->url) && !strcmp(src[i].user, w->user) && !strcmp(src[i].mac, w->mac)) {
      if (w->kind != LS_LOGIN || !strcmp(src[i].password, w->password)) return live_scan_source(i);
    }
  if (nSrc >= LIVE_SOURCES) return 0;
  scanSrc.kind = w->kind;
  memcpy(scanSrc.url, w->url, sizeof scanSrc.url); memcpy(scanSrc.user, w->user, sizeof scanSrc.user);
  memcpy(scanSrc.password, w->password, sizeof scanSrc.password); memcpy(scanSrc.mac, w->mac, sizeof scanSrc.mac);
  if (w->kind == LS_PORTAL) { stalker_set_portal(w->url); stalker_set_mac(w->mac); }
  atomic_store(&soFar, 0);
  scanState = SCAN_RUNS; wantScan = 1;
  return 1;
}
int live_scan_source(int i) {
  if (!on || i < 0 || i >= nSrc) return 0;
  scanClear();
  scanSrc = src[i]; scanSrc.keep = keepCopy(src[i].keep); scanSrc.but = keepCopy(src[i].but);
  scanOf = src[i].id; scanState = SCAN_RUNS; wantGroups = i;
  return 1;
}
int live_scan_state(int *n) { if (n) *n = atomic_load(&soFar); return scanState; }
int live_scan_groups(ScanGroup **g, int *channels, int *copies) {
  if (g) *g = scanG;
  if (channels) *channels = scanChannels;
  if (copies) *copies = scanCopies;
  return nScan;
}
const LiveList *live_scan_list(void) { return scanState == SCAN_READY ? scanList : NULL; }
const char *live_scan_but(void) { return scanSrc.but; }
void live_scan_keep(const LiveFilter *f) {
  size_t room = 4;
  char *k, *but = f ? live_filter_write(f) : NULL;
  int all = 1, i;
  if (scanState != SCAN_READY) { free(but); return; }
  for (i = 0; i < nScan; i++) { all &= scanG[i].on; room += strlen(scanG[i].key) + 1; }
  if ((k = malloc(room))) {
    size_t n = 0;
    k[n++] = '\n';
    for (i = 0; i < nScan; i++) if (scanG[i].on) n += (size_t)sprintf(k + n, "%s\n", scanG[i].key);
    if (n == 1) { k[n++] = '-'; k[n++] = '\n'; }       // no group at all, only single channels
    k[n] = 0;
  }
  if (all) { free(k); k = NULL; }        // and what the list grows later
  pthread_mutex_lock(&lock);
  for (i = 0; i < nSrc && src[i].id != scanOf; i++) {}
  if (scanOf >= 0 && i < nSrc) { free(src[i].keep); free(src[i].but); src[i].keep = k; src[i].but = but; }
  else if (nSrc < LIVE_SOURCES) {
    char a[512], b[512];
    int id = 1;
    for (int j = 0; j < nSrc; j++) if (src[j].id >= id) id = src[j].id + 1;
    // A portal is one: another takes its place.
    if (scanSrc.kind == LS_PORTAL) for (int j = 0; j < nSrc; j++) if (src[j].kind == LS_PORTAL) {
      forget(&src[j]); memmove(&src[j], &src[j + 1], sizeof src[0] * (size_t)(nSrc - j - 1)); nSrc--; j--;
    }
    if (listFile(0, a, sizeof a) && listFile(id, b, sizeof b)) { data_fs_lock(); rename(a, b); data_mark_dirty(0); data_fs_free(); }
    src[nSrc] = scanSrc; src[nSrc].id = id; src[nSrc].keep = k; src[nSrc].but = but; nSrc++;
    scanSrc.keep = scanSrc.but = NULL;
  } else { free(k); free(but); }
  pthread_mutex_unlock(&lock);
  save();
  scanClear(); scanState = SCAN_NONE; wantBuild = 1;
}
void live_scan_drop(void) {
  if (scanState == SCAN_NONE) return;
  if (atomic_load(&running) && job.kind >= J_SCAN) cancel = 1;
  if (scanOf < 0 && scanSrc.kind == LS_PORTAL) {
    int had = 0;
    for (int i = 0; i < nSrc; i++) if (src[i].kind == LS_PORTAL) { stalker_set_portal(src[i].url); stalker_set_mac(src[i].mac); had = 1; }
    if (!had) stalker_forget();
  }
  wantScan = 0; wantGroups = -1;
  scanClear(); scanState = SCAN_NONE;
}
void live_source_remove(int i) {
  char path[512];
  if (i < 0 || i >= nSrc) return;
  pthread_mutex_lock(&lock);
  if (src[i].kind == LS_PORTAL) stalker_forget();
  if (listFile(src[i].id, path, sizeof path)) { data_fs_lock(); unlink(path); data_mark_dirty(0); data_fs_free(); }
  forget(&src[i]);
  memmove(&src[i], &src[i + 1], sizeof src[0] * (size_t)(nSrc - i - 1));
  nSrc--;
  memset(&src[nSrc], 0, sizeof src[0]);
  pthread_mutex_unlock(&lock);
  save();
  wantBuild = 1;
}
