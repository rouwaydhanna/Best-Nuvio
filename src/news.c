// Ver news.h.
#include "news.h"
#include "net.h"
#include "data.h"
#include "settings.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define NOT_ENTRIES 24
#define NOT_VALIDITY (6 * 3600)

typedef struct {
  char imdb[40];
  int  n, answered, emFlight;
  long when;                 // epoch of the response
  News items[NOT_MAX];
} Entry;

static Entry ent[NOT_ENTRIES];
static int nEnt;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static Entry *find(const char *imdb) {
  int i;
  for (i = 0; i < nEnt; i++) if (!strcmp(ent[i].imdb, imdb)) return &ent[i];
  return NULL;
}
static Entry *reserve(const char *imdb) {
  Entry *e = find(imdb);
  if (e) return e;
  // Full: recycles the oldest one that is not in flight.
  if (nEnt < NOT_ENTRIES) e = &ent[nEnt++];
  else {
    int i, v = -1;
    for (i = 0; i < nEnt; i++)
      if (!ent[i].emFlight && (v < 0 || ent[i].when < ent[v].when)) v = i;
    if (v < 0) v = 0;
    e = &ent[v];
  }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

// --- texto -------------------------------------------------------------------

static void encode(const char *s, char *dst, size_t cap) {
  size_t z = 0;
  const unsigned char *c = (const unsigned char *)s;
  for (; *c && z + 4 < cap; c++) {
    if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
        *c == '-' || *c == '_' || *c == '.') dst[z++] = (char)*c;
    else if (*c == ' ') dst[z++] = '+';
    else { snprintf(dst + z, 4, "%%%02X", *c); z += 3; }
  }
  dst[z] = 0;
}

// Entities that Google puts in the title inside the XML: &amp; &#39; &quot; and
// the numeric ones. Only what actually appears in headlines.
static void unentity(char *s) {
  char *r = s, *w = s;
  while (*r) {
    if (*r == '&') {
      if (!strncmp(r, "&amp;", 5))       { *w++ = '&';  r += 5; continue; }
      if (!strncmp(r, "&quot;", 6))      { *w++ = '"';  r += 6; continue; }
      if (!strncmp(r, "&apos;", 6))      { *w++ = '\''; r += 6; continue; }
      if (!strncmp(r, "&lt;", 4))        { *w++ = '<';  r += 4; continue; }
      if (!strncmp(r, "&gt;", 4))        { *w++ = '>';  r += 4; continue; }
      if (r[1] == '#') {
        long v = strtol(r + 2 + (r[2] == 'x' || r[2] == 'X'), NULL, (r[2] == 'x' || r[2] == 'X') ? 16 : 10);
        char *end_pos = strchr(r, ';');
        if (end_pos && v > 0) {
          // UTF-8 of up to 3 bytes: what a headline uses.
          if (v < 0x80) *w++ = (char)v;
          else if (v < 0x800) { *w++ = (char)(0xC0 | (v >> 6)); *w++ = (char)(0x80 | (v & 0x3F)); }
          else { *w++ = (char)(0xE0 | (v >> 12)); *w++ = (char)(0x80 | ((v >> 6) & 0x3F)); *w++ = (char)(0x80 | (v & 0x3F)); }
          r = end_pos + 1; continue;
        }
      }
    }
    *w++ = *r++;
  }
  *w = 0;
}

// Copies the content between <tag> and </tag> from `de`; returns where it stopped.
static const char *field(const char *of, const char *end_pos, const char *tag, char *dst, size_t cap) {
  char ab[40], fe[40];
  const char *a, *b;
  size_t n;
  dst[0] = 0;
  snprintf(ab, sizeof ab, "<%s", tag);
  snprintf(fe, sizeof fe, "</%s>", tag);
  a = strstr(of, ab);
  if (!a || a >= end_pos) return NULL;
  a = strchr(a, '>');
  if (!a) return NULL;
  a++;
  b = strstr(a, fe);
  if (!b || b > end_pos) return NULL;
  // CDATA, when present.
  if (!strncmp(a, "<![CDATA[", 9)) { a += 9; if (b - 3 > a && !strncmp(b - 3, "]]>", 3)) b -= 3; }
  n = (size_t)(b - a);
  if (n >= cap) n = cap - 1;
  memcpy(dst, a, n); dst[n] = 0;
  return b;
}

// "Sat, 20 Sep 2026 12:00:00 GMT" -> "20 Sep" / "20 set".
static long dataShort(const char *rfc, char *dst, size_t cap) {
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  int d = 0, m = -1, i, year = 0;
  char month[8] = "";
  dst[0] = 0;
  if (sscanf(rfc, "%*[^,], %d %7s %d", &d, month, &year) < 2) return 0;
  for (i = 0; i < 12; i++) if (!strncmp(month, EN[i], 3)) m = i;
  if (m < 0) return 0;
  // The YEAR only when it is not the current one: "25 set 2025" next to "19 set" says
  // that one is old without spending the line's width on the new ones.
  { time_t now = time(NULL); struct tm *tmp = gmtime(&now);
    int yearCurrent = tmp ? tmp->tm_year + 1900 : 0;
    if (year && year != yearCurrent)
      snprintf(dst, cap, "%d %s %d", d, settings_lang_english() ? EN[m] : PT[m], year);
    else
      snprintf(dst, cap, "%d %s", d, settings_lang_english() ? EN[m] : PT[m]); }
  return (long)year * 10000L + (long)(m + 1) * 100L + d;
}

static void interpret(Entry *e, const char *xml) {
  const char *p = xml;
  e->n = 0;
  while (e->n < NOT_MAX && (p = strstr(p, "<item>"))) {
    const char *end_pos = strstr(p, "</item>");
    News *nt = &e->items[e->n];
    char buf[300], source2[120];
    if (!end_pos) break;
    memset(nt, 0, sizeof *nt);
    if (field(p, end_pos, "title", buf, sizeof buf)) {
      unentity(buf);
      snprintf(nt->title_text, sizeof nt->title_text, "%s", buf);
    }
    if (field(p, end_pos, "source", source2, sizeof source2)) {
      unentity(source2);
      snprintf(nt->source2, sizeof nt->source2, "%s", source2);
      // Google's headline ends in " - Outlet"; strip it, since the outlet goes
      // on the line below.
      { size_t lt = strlen(nt->title_text), lf = strlen(nt->source2);
        if (lf && lt > lf + 3 && !strcmp(nt->title_text + lt - lf, nt->source2) &&
            !strncmp(nt->title_text + lt - lf - 3, " - ", 3))
          nt->title_text[lt - lf - 3] = 0; }
    }
    if (field(p, end_pos, "pubDate", buf, sizeof buf)) nt->key2 = dataShort(buf, nt->data, sizeof nt->data);
    if (nt->title_text[0]) e->n++;
    p = end_pos + 7;
  }
  // FROM NEWEST TO OLDEST. The search RSS comes by relevance, and the
  // Agenda line shows only the first: it has to be the latest news.
  { int i, j;
    for (i = 1; i < e->n; i++)
      for (j = i; j > 0 && e->items[j].key2 > e->items[j - 1].key2; j--) {
        News t = e->items[j]; e->items[j] = e->items[j - 1]; e->items[j - 1] = t;
      } }
}

// --- disco -------------------------------------------------------------------

static void nameDisk(const char *imdb, char *dst, size_t cap) {
  snprintf(dst, cap, "noticias-%s-%s.txt", imdb, settings_lang_english() ? "en" : "pt");
}
static void write_out(const Entry *e) {
  char name_str[80], *txt;
  size_t cap = 64 + (size_t)e->n * (sizeof(News) + 8), k = 0;
  int i;
  txt = malloc(cap);
  if (!txt) return;
  k += (size_t)snprintf(txt + k, cap - k, "%ld\n", e->when);
  for (i = 0; i < e->n && k < cap; i++)
    k += (size_t)snprintf(txt + k, cap - k, "%ld\t%s\t%s\t%s\n", e->items[i].key2, e->items[i].data, e->items[i].source2, e->items[i].title_text);
  nameDisk(e->imdb, name_str, sizeof name_str);
  data_write_light(name_str, txt);
  free(txt);
}
static int readDisk(Entry *e) {
  char name_str[80], *txt, *l, *next;
  long q;
  nameDisk(e->imdb, name_str, sizeof name_str);
  txt = data_read(name_str);
  if (!txt) return 0;
  q = atol(txt);
  if (q <= 0 || time(NULL) - q > NOT_VALIDITY) { free(txt); return 0; }
  e->when = q; e->n = 0;
  l = strchr(txt, '\n');
  while (l && *++l && e->n < NOT_MAX) {
    News *nt = &e->items[e->n];
    char *t0, *t1, *t2;
    next = strchr(l, '\n'); if (next) *next = 0;
    t0 = strchr(l, '\t'); if (!t0) { l = next; continue; }
    *t0++ = 0;
    t1 = strchr(t0, '\t'); if (!t1) { l = next; continue; }
    *t1++ = 0;
    t2 = strchr(t1, '\t'); if (!t2) { l = next; continue; }
    *t2++ = 0;
    nt->key2 = atol(l);
    snprintf(nt->data, sizeof nt->data, "%s", t0);
    snprintf(nt->source2, sizeof nt->source2, "%s", t1);
    snprintf(nt->title_text, sizeof nt->title_text, "%s", t2);
    e->n++;
    l = next;
  }
  free(txt);
  return 1;
}

// --- rede --------------------------------------------------------------------

typedef struct { char imdb[40]; char title_text[200]; char net[64]; int series2; } Request;

static void *fetch(void *arg) {
  Request *p = arg;
  char q[700], url[900], *xml;
  Entry *e;
  int en = settings_lang_english();
  // Title in quotes plus the support word: "Silo" serie finds the series and
  // not the warehouse.
  // The NETWORK goes in quotes when known ("Foundation" "Apple TV+"): without
  // it, searching "Foundation" brought up the Wikimedia Foundation.
  if (p->net[0]) snprintf(q, sizeof q, "\"%s\" \"%s\"", p->title_text, p->net);
  else snprintf(q, sizeof q, "\"%s\" %s", p->title_text,
                p->series2 ? (en ? "series" : "s\xc3\xa9rie") : (en ? "movie" : "filme"));
  { char qc[900]; encode(q, qc, sizeof qc);
#if defined(__EMSCRIPTEN__)
    // SAMSUNG: Google News sends no CORS and the wgt's fetch dies (12 of 12
    // "rede falhou" in the 21/09/2026 log). The recommendations service
    // relays the same RSS with CORS (route /v1/noticias, no session). Without
    // NV_REC_URL in the build there is nowhere to go: it stays without news, without error.
    if (!NV_REC_URL[0]) { pthread_mutex_lock(&lock); e = find(p->imdb);
      if (e) { e->n = 0; e->when = (long)time(NULL); e->answered = 1; e->emFlight = 0; }
      pthread_mutex_unlock(&lock); free(p); return NULL; }
    snprintf(url, sizeof url, "%s/v1/noticias?q=%s&hl=%s&gl=%s&ceid=%s", NV_REC_URL,
             qc, en ? "en-US" : "pt-BR", en ? "US" : "BR", en ? "US:en" : "BR:pt-419");
#else
    snprintf(url, sizeof url, "https://news.google.com/rss/search?q=%s&hl=%s&gl=%s&ceid=%s",
             qc, en ? "en-US" : "pt-BR", en ? "US" : "BR", en ? "US:en" : "BR:pt-419");
#endif
  }
  xml = net_download(url, 12);
  pthread_mutex_lock(&lock);
  e = find(p->imdb);
  if (e) {
    e->n = 0;
    if (xml) interpret(e, xml);
    e->when = (long)time(NULL);
    e->answered = 1; e->emFlight = 0;
    if (xml) write_out(e);
    printf("[news] %s (%s): %d headline(s)%s\n", p->imdb, p->title_text, e->n, xml ? "" : " (network failed)");
    fflush(stdout);
  }
  pthread_mutex_unlock(&lock);
  free(xml);
  free(p);
  return NULL;
}

void news_request(const char *imdb, const char *title_text, const char *net, int series2) {
  Entry *e;
  Request *p;
  pthread_t f;
  if (!imdb || !imdb[0] || !title_text || !title_text[0]) return;
  pthread_mutex_lock(&lock);
  e = reserve(imdb);
  if (!e->answered && !e->emFlight && readDisk(e)) e->answered = 1;
  if (e->emFlight || (e->answered && time(NULL) - e->when <= NOT_VALIDITY)) { pthread_mutex_unlock(&lock); return; }
  e->emFlight = 1; e->answered = 0;
  pthread_mutex_unlock(&lock);
  p = calloc(1, sizeof *p);
  if (!p) return;
  snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
  snprintf(p->title_text, sizeof p->title_text, "%s", title_text);
  snprintf(p->net, sizeof p->net, "%s", net ? net : "");
  p->series2 = series2;
  if (pthread_create(&f, NULL, fetch, p) == 0) pthread_detach(f);
  else { free(p); pthread_mutex_lock(&lock); e->emFlight = 0; pthread_mutex_unlock(&lock); }
}

int news_answered(const char *imdb) {
  Entry *e; int r;
  pthread_mutex_lock(&lock);
  e = imdb ? find(imdb) : NULL;
  r = e ? e->answered : 0;
  pthread_mutex_unlock(&lock);
  return r;
}
int news_n(const char *imdb) {
  Entry *e; int r;
  pthread_mutex_lock(&lock);
  e = imdb ? find(imdb) : NULL;
  r = (e && e->answered) ? e->n : 0;
  pthread_mutex_unlock(&lock);
  return r;
}
// The pointer points to the static table; the drawing loop reads on the same thread
// where news_n was called, and the entry is only recycled by news_request
// (same thread). It is the same contract as schedule_list.
const News *news_item(const char *imdb, int i) {
  Entry *e = imdb ? find(imdb) : NULL;
  if (!e || !e->answered || i < 0 || i >= e->n) return NULL;
  return &e->items[i];
}
