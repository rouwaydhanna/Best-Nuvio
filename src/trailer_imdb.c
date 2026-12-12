#include "trailer_imdb.h"
#include "trailer_apple.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "settings.h"
#include "discovery.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define TR_MAX 32
// Up to four definitions per title (IMDb serves 1080p, 720p, 480p and SD); the
// reader picks by the Settings ceiling.
#define DEF_MAX 4
typedef struct {
  char imdb[24];       // "tt..." or "tmdb:<n>" (TMDB-keyed cards, resolved in buscar)
  int  n;
  int  alt[DEF_MAX];
  char url[DEF_MAX][1024];
  char name_str[64];
  char reason[64];    // why there's no trailer, for the on-screen notice (not on disk)
  long expires;        // epoch; 0 = sem trailer (resposta negativa)
  int  emFlight, answered;
} Entry;
static Entry tab[TR_MAX];
static int nTab, next;
static SDL_mutex *mtx;

static time_t coolUntil;   // no new lookup before this (see buscar)
static char lastCrash[48];   // the failed lookup that started the pause (notice)
static void lock(void)   { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void unlock(void){ SDL_UnlockMutex(mtx); }

static Entry *find(const char *imdb) {
  int i;
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].imdb, imdb)) return &tab[i];
  return NULL;
}
static Entry *reserve(const char *imdb) {
  Entry *e = find(imdb);
  if (e) return e;
  if (nTab < TR_MAX) e = &tab[nTab++];
  else { e = &tab[next]; next = (next + 1) % TR_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

// "Expires=1790035589" dentro da URL assinada.
static long expiresOf(const char *url) {
  const char *p = strstr(url, "Expires=");
  return p ? atol(p + 8) : 0;
}

static void pathDisk(const char *imdb, char *dst, unsigned size) {
  char folder[512];
  dst[0] = 0;
  if (!data_path(folder, sizeof folder, "trailer")) return;
  mkdir(folder, 0755);
  snprintf(dst, size, "%s/%s", folder, imdb);
}

// Format: line 1 "expires name", then one "height url" line per definition.
static int readDisk(Entry *e) {
  char c[600], line[1200];
  FILE *f;
  pathDisk(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(line, sizeof line, f)) { fclose(f); return 0; }
  line[strcspn(line, "\r\n")] = 0;
  e->expires = atol(line);
  { const char *sp = strchr(line, ' ');
    snprintf(e->name_str, sizeof e->name_str, "%s", sp ? sp + 1 : ""); }
  e->n = 0;
  while (e->n < DEF_MAX && fgets(line, sizeof line, f)) {
    const char *sp;
    line[strcspn(line, "\r\n")] = 0;
    sp = strchr(line, ' ');
    if (!sp || atoi(line) <= 0) continue;
    e->alt[e->n] = atoi(line);
    snprintf(e->url[e->n], sizeof e->url[e->n], "%s", sp + 1);
    e->n++;
  }
  fclose(f);
  return 1;
}
static void writeDisk(const Entry *e) {
  char c[600];
  FILE *f;
  int i;
  pathDisk(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  fprintf(f, "%ld %s\n", e->expires, e->name_str);
  for (i = 0; i < e->n; i++) fprintf(f, "%d %s\n", e->alt[i], e->url[i]);
  fclose(f);
  data_mark_dirty(1);   // IDBFS (Samsung): cache re-obtivel, descarga leve
}

static int valid(const Entry *e) {
  // One hour of slack: the URL must not expire in the middle of the trailer.
  return e->answered && e->expires > (long)time(NULL) + 3600;
}

// Collects all the MP4s from playbackURLs (one URL per definition) into `e`, in
// descending order of height. Returns the largest height, 0 with no MP4.
// THE TRAILER, NOT JUST THE FIRST VIDEO (Roro, 09/12: Spider-Man: Beyond the
// Spider-Verse had no trailer although one is out). primaryVideos(first:1)
// is often a clip, teaser or featurette, or one without MP4s. Now six come
// back: the first whose name says "Trailer" and has MP4s wins, else the first
// with MP4s.
static int chooseNo(const char *no, const char *end_pos, Entry *e);
static int choose(const char *json, Entry *e) {
  const char *endAll = json + strlen(json);
  const char *no = strstr(json, "\"node\""), *next;
  Entry best;
  int foundTrailer = 0, found = 0;
  memset(&best, 0, sizeof best);
  for (; no; no = next) {
    const char *end_pos;
    next = strstr(no + 6, "\"node\"");
    end_pos = next ? next : endAll;
    {
      Entry t;
      memset(&t, 0, sizeof t);
      if (!chooseNo(no, end_pos, &t)) continue;
      { char low[160]; int i;
        for (i = 0; t.name_str[i] && i < (int)sizeof low - 1; i++) low[i] = (char)tolower((unsigned char)t.name_str[i]);
        low[i] = 0;
        if (strstr(low, "trailer") && !foundTrailer) { best = t; foundTrailer = found = 1; break; } }
      if (!found) { best = t; found = 1; }
    }
  }
  if (!found) { e->n = 0; return 0; }
  memcpy(e->name_str, best.name_str, sizeof e->name_str);
  e->n = best.n;
  memcpy(e->alt, best.alt, sizeof e->alt);
  memcpy(e->url, best.url, sizeof e->url);
  return e->n ? e->alt[0] : 0;
}
static int chooseNo(const char *no, const char *end_pos, Entry *e) {
  const char *p;
  e->n = 0;
  if (!no) return 0;
  { const char *n2 = strstr(no, "\"name\"");
    if (n2 && n2 < end_pos) js_text(n2, end_pos, "value", e->name_str, sizeof e->name_str); }
  p = js_array(no, end_pos, "playbackURLs");
  for (; p; p = js_next(js_end(p))) {
    const char *pe = js_end(p);
    char mime[16], def[16], u[1024];
    int alt, i, j;
    js_text(p, pe, "videoMimeType", mime, sizeof mime);
    js_text(p, pe, "videoDefinition", def, sizeof def);
    if (strcmp(mime, "MP4")) continue;
    // "DEF_1080p", "DEF_720p", "DEF_480p"; "DEF_SD" conta como 360.
    alt = !strcmp(def, "DEF_SD") ? 360 : atoi(def + (strncmp(def, "DEF_", 4) ? 0 : 4));
    if (alt <= 0) continue;
    if (!js_text(p, pe, "url", u, sizeof u)) continue;
    for (i = 0; i < e->n && e->alt[i] > alt; i++) ;
    if (i < e->n && e->alt[i] == alt) continue;
    if (e->n >= DEF_MAX) { if (i >= DEF_MAX) continue; e->n = DEF_MAX - 1; }
    for (j = e->n; j > i; j--) { e->alt[j] = e->alt[j - 1]; memcpy(e->url[j], e->url[j - 1], sizeof e->url[j]); }
    e->alt[i] = alt;
    snprintf(e->url[i], sizeof e->url[i], "%s", u);
    e->n++;
  }
  return e->n ? e->alt[0] : 0;
}

// TMDB-KEYED CARDS (Roro, 09/12: Spider-Man: Beyond the Spider-Verse had no
// trailer). Discover, TMDB addon rows and TMDB search results key their cards
// "tmdb:<n>", and the IMDb question needs the tt id, so those titles never asked
// IMDb at all. The thread first asks TMDB for the title's imdb_id (movie or tv
// by the card's type; unknown type tries movie, then tv). Writes "" when TMDB
// has none yet, -1 when there was no answer.
static int imdbOfTmdb(const char *id, int series2, char *tt, size_t n) {
  const char *key2 = desc_key_tmdb_fallback();
  long num = atol(id + 5 + (id[5] == 'm' || id[5] == 't'));
  int k, noReply = 0;
  tt[0] = 0;
  if (id[5] == 'm') series2 = 0;
  else if (id[5] == 't') series2 = 1;
  if (!key2 || !key2[0] || num <= 0) return 0;
  for (k = 0; k < 2; k++) {
    int s = series2 < 0 ? k : series2;
    char url[300], *body_text;
    if (series2 >= 0 && k) break;
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/external_ids?api_key=%s",
             s ? "tv" : "movie", num, key2);
    body_text = net_download(url, 15);
    if (!body_text) { noReply = 1; continue; }
    js_text_root(body_text, "imdb_id", tt, n);
    free(body_text);
    if (!strncmp(tt, "tt", 2)) return 1;
    tt[0] = 0;
  }
  return noReply ? -1 : 0;
}

// What the answer held, for the notice: how many videos and which formats.
static void countVideos(const char *json, int *nodes, int *mp4, int *others) {
  const char *p;
  *nodes = *mp4 = *others = 0;
  for (p = strstr(json, "\"node\""); p; p = strstr(p + 6, "\"node\"")) (*nodes)++;
  for (p = strstr(json, "\"videoMimeType\""); p; p = strstr(p + 15, "\"videoMimeType\"")) {
    if (!strncmp(p + 15, ":\"MP4\"", 7)) (*mp4)++; else (*others)++;
  }
}

// ---------------------------------------------------------------------------
// iTunes preview, the in-app source after IMDb (Roro, 09/12: "it's nicer if
// trailers play inside the app"). IMDb answers 403 to the TV on every door, so
// titles Apple TV doesn't list went straight to the YouTube hand-off. Apple's
// public iTunes Search API lists most films sold or rented on iTunes with a
// "previewUrl": the studio trailer as a plain H.264 .m4v on Apple's CDN, which
// uMS plays like the IMDb MP4s (sound in the same file, muted by volume).
// The question needs the title and year, which come from TMDB (find by the tt
// id, or the movie/tv record for a tmdb: id). Series ask for tvSeason entries
// of the show's name.
static int imdbBarred;   // IMDb refused this run with 403: don't knock again

static void encodeUrl(const char *s, char *d, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.') d[k++] = (char)c;
    else if (c == ' ') d[k++] = '+';
    else { d[k++] = '%'; d[k++] = hex[c >> 4]; d[k++] = hex[c & 15]; }
  }
  d[k] = 0;
}
// Lower-case letters and digits only, "&" read as "and": "Spider-Man: Across
// the Spider-Verse" and "Spider-Man Across The Spider Verse" compare equal.
static void normalize(const char *s, char *d, size_t n) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '&') { d[k++] = 'a'; d[k++] = 'n'; d[k++] = 'd'; }
    else if (c >= 0x80) d[k++] = (char)c;
    else if (isalnum(c)) d[k++] = (char)tolower(c);
  }
  d[k] = 0;
}

// Title, year and kind from TMDB. 1 found, 0 none, -1 no answer.
static int titleTmdb(const char *id, const char *tt, int series2, char *title_text, size_t n, int *year, int *ehSeries) {
  const char *key2 = desc_key_tmdb_fallback();
  char url[320], data[16] = "";
  char *body_text;
  int k;
  title_text[0] = 0; *year = 0; *ehSeries = 0;
  if (!key2 || !key2[0]) return 0;
  if (!strncmp(id, "tmdb:", 5)) {
    long num = atol(id + 5 + (id[5] == 'm' || id[5] == 't'));
    if (id[5] == 'm') series2 = 0; else if (id[5] == 't') series2 = 1;
    for (k = 0; k < 2; k++) {
      int s = series2 < 0 ? k : series2;
      if (series2 >= 0 && k) break;
      snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld?api_key=%s", s ? "tv" : "movie", num, key2);
      if (!(body_text = net_download(url, 15))) return -1;
      js_text_root(body_text, s ? "name" : "title", title_text, n);
      js_text_root(body_text, s ? "first_air_date" : "release_date", data, sizeof data);
      free(body_text);
      if (title_text[0]) { *year = atoi(data); *ehSeries = s; return 1; }
    }
    return 0;
  }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", tt, key2);
  if (!(body_text = net_download(url, 15))) return -1;
  for (k = 0; k < 2 && !title_text[0]; k++) {
    int s = series2 == 1 ? !k : k;
    const char *endC = body_text + strlen(body_text);
    const char *el = js_array(body_text, endC, s ? "tv_results" : "movie_results");
    const char *fe = el && *el == '{' ? js_end(el) : NULL;
    if (!fe) continue;
    js_text(el, fe, s ? "name" : "title", title_text, n);
    js_text(el, fe, s ? "first_air_date" : "release_date", data, sizeof data);
    if (title_text[0]) { *year = atoi(data); *ehSeries = s; }
  }
  free(body_text);
  return title_text[0] ? 1 : 0;
}

// Height from Apple's file name: "...640x352.h264lc.U.p.m4v" -> 352.
static int heightOf(const char *url) {
  const char *p;
  int alt = 0;
  for (p = url; (p = strchr(p, 'x')) != NULL; p++) {
    const char *q = p - 1;
    int a = 0;
    if (q < url || !isdigit((unsigned char)*q) || !isdigit((unsigned char)p[1])) continue;
    a = atoi(p + 1);
    if (a >= 144 && a <= 2160) alt = a;
  }
  return alt ? alt : 360;
}

// Fills e with the iTunes preview. 1 found, 0 none, -1 no answer.
static int fetchItunes(const char *id, const char *tt, int series2, Entry *e, char *reason, size_t nm) {
  char title_text[160], target[160], term[400], url[600];
  int year = 0, ehSeries = 0, r, best = -1, yearBest = 0;
  char *body_text;
  const char *el, *endC;
  r = titleTmdb(id, tt, series2, title_text, sizeof title_text, &year, &ehSeries);
  if (r <= 0) { snprintf(reason, nm, "%s", r < 0 ? "TMDB no answer" : "title not on TMDB"); return r; }
  normalize(title_text, target, sizeof target);
  encodeUrl(title_text, term, sizeof term);
  snprintf(url, sizeof url, ehSeries
    ? "https://itunes.apple.com/search?term=%s&media=tvShow&entity=tvSeason&country=US&limit=25"
    : "https://itunes.apple.com/search?term=%s&media=movie&entity=movie&country=US&limit=25", term);
  body_text = net_download(url, 15);
  printf("[trailer] itunes %s: \"%s\" (%d, %s) -> %s\n", id, title_text, year, ehSeries ? "series" : "movie", body_text ? "reply" : "no reply");
  if (!body_text) { snprintf(reason, nm, "no answer"); return -1; }
  endC = body_text + strlen(body_text);
  // Best match: same normalized name; for films the year closest to TMDB's
  // (within one year: iTunes dates the US release, TMDB the first one).
  for (el = js_array(body_text, endC, "results"); el && *el == '{'; el = js_next(js_end(el))) {
    const char *fe = js_end(el);
    char name_str[200], nn[200], prev[1024], data[16] = "";
    int dif;
    if (!fe) break;
    prev[0] = 0;
    js_text(el, fe, "previewUrl", prev, sizeof prev);
    js_text(el, fe, ehSeries ? "artistName" : "trackName", name_str, sizeof name_str);
    js_text(el, fe, "releaseDate", data, sizeof data);
    normalize(name_str, nn, sizeof nn);
    if (!prev[0] || strcmp(nn, target)) continue;
    dif = year && atoi(data) ? abs(atoi(data) - year) : 0;
    if (!ehSeries && dif > 1) continue;
    // Films: the year closest to TMDB's. Series: the newest season.
    if (best < 0 || (ehSeries ? atoi(data) > yearBest : dif < best)) {
      best = dif; yearBest = atoi(data);
      e->n = 1;
      e->alt[0] = heightOf(prev);
      snprintf(e->url[0], sizeof e->url[0], "%s", prev);
    }
  }
  free(body_text);
  printf("[trailer] itunes %s: %s\n", id, e->n ? e->url[0] : "none");
  fflush(stdout);
  snprintf(reason, nm, "%s", e->n ? "found" : "not in iTunes");
  return e->n ? 1 : 0;
}

static void *fetch(void *arg) {
  char imdb[24], tt[24], reason[64] = "";
  int stGet = 0, stPost = 0;
  char query[512];
  char *body_text;
  Entry read_f;
  static const char *const cabs[] = {
    "Accept: application/json",
    "Content-Type: application/json",
    "Referer: https://www.imdb.com/",
    NULL };
  Entry *e;
  int series2 = ((const char *)arg)[0] - '1';   // '0' unknown, '1' movie, '2' series
  snprintf(imdb, sizeof imdb, "%s", (const char *)arg + 1);
  free(arg);
  snprintf(tt, sizeof tt, "%s", imdb);
  if (!strncmp(imdb, "tmdb:", 5)) {
    int r = imdbOfTmdb(imdb, series2, tt, sizeof tt);
    printf("[trailer] imdb %s: tmdb -> %s\n", imdb, r > 0 ? tt : r < 0 ? "no reply" : "no imdb_id");
    fflush(stdout);
#ifndef __EMSCRIPTEN__
    if (r == 0) {   // no IMDb id yet: the title can still be on iTunes
      char mi[40] = "";
      memset(&read_f, 0, sizeof read_f);
      snprintf(read_f.name_str, sizeof read_f.name_str, "Trailer");
      if (fetchItunes(imdb, tt, series2, &read_f, mi, sizeof mi) > 0) {
        lock();
        e = reserve(imdb);
        e->emFlight = 0; e->answered = 1; e->n = read_f.n;
        memcpy(e->alt, read_f.alt, sizeof e->alt);
        memcpy(e->url, read_f.url, sizeof e->url);
        snprintf(e->name_str, sizeof e->name_str, "%s", read_f.name_str);
        snprintf(e->reason, sizeof e->reason, "iTunes: found");
        e->expires = (long)time(NULL) + 7 * 86400;
        writeDisk(e);
        unlock();
        return NULL;
      }
    }
#endif
    if (r <= 0) {
      lock();
      Entry *e = reserve(imdb);
      e->emFlight = 0; e->answered = 1; e->n = 0;
      snprintf(e->reason, sizeof e->reason, "%s", r < 0 ? "TMDB no answer" : "TMDB has no IMDb id");
      // No imdb id yet (a new title): ask again in a day. No answer: not kept.
      e->expires = r < 0 ? 0 : (long)time(NULL) + 86400;
      if (r == 0) writeDisk(e);
      else { coolUntil = time(NULL) + 60; snprintf(lastCrash, sizeof lastCrash, "%s", e->reason); }
      unlock();
      return NULL;
    }
  }
  // 1.6.11 (Roro): no more calls to IMDb's private GraphQL API, which answers
  // 403 to the TV anyway. This slot of the trailer chain is now the iTunes
  // preview (below); Apple TV and YouTube live in their own modules.
  (void)cabs; (void)query; (void)stGet; (void)stPost;
  body_text = NULL;
  snprintf(reason, sizeof reason, "IMDb not used");
  if (body_text) {
    int nodes, mp4, others;
    countVideos(body_text, &nodes, &mp4, &others);
    printf("[trailer] imdb %s: %d videos, %d MP4, %d other formats\n", imdb, nodes, mp4, others);
    snprintf(reason, sizeof reason, "%d videos, %d MP4, %d other", nodes, mp4, others);
  }
  memset(&read_f, 0, sizeof read_f);
  snprintf(read_f.name_str, sizeof read_f.name_str, "Trailer");
  { int alt = body_text ? choose(body_text, &read_f) : 0;
    printf("[trailer] imdb %s: %s%dp (%d definicoes)\n", imdb,
           !body_text ? "no reply " : alt ? "MP4 ate " : "no trailer ", alt, read_f.n);
    fflush(stdout); }
#ifndef __EMSCRIPTEN__
  // No IMDb MP4: the iTunes preview, still inside the app.
  if (!read_f.n) {
    char mi[40] = "", m2[64];
    int ri;
    memset(&read_f, 0, sizeof read_f);
    snprintf(read_f.name_str, sizeof read_f.name_str, "Trailer");
    ri = fetchItunes(imdb, tt, series2, &read_f, mi, sizeof mi);
    snprintf(m2, sizeof m2, "%.24s; iTunes: %s", reason[0] ? reason : "none", mi);
    snprintf(reason, sizeof reason, "%s", m2);
    if (ri > 0) {
      lock();
      e = reserve(imdb);
      e->emFlight = 0; e->answered = 1;
      e->n = read_f.n;
      memcpy(e->alt, read_f.alt, sizeof e->alt);
      memcpy(e->url, read_f.url, sizeof e->url);
      snprintf(e->name_str, sizeof e->name_str, "%s", read_f.name_str);
      snprintf(e->reason, sizeof e->reason, "%s", reason);
      e->expires = (long)time(NULL) + 7 * 86400;   // Apple's CDN links don't expire
      writeDisk(e);
      unlock();
      free(body_text);
      return NULL;
    }
    // iTunes answered "not there": that is an answer, kept for a day, and
    // no reason to pause the next title's lookup.
    if (ri == 0 && !body_text) {
      lock();
      e = reserve(imdb);
      e->emFlight = 0; e->answered = 1; e->n = 0;
      snprintf(e->reason, sizeof e->reason, "%s", reason);
      e->expires = (long)time(NULL) + 86400;
      writeDisk(e);
      unlock();
      return NULL;
    }
  }
#endif
  lock();
  e = reserve(imdb);
  e->emFlight = 0; e->answered = 1;
  e->n = read_f.n;
  memcpy(e->alt, read_f.alt, sizeof e->alt);
  memcpy(e->url, read_f.url, sizeof e->url);
  snprintf(e->name_str, sizeof e->name_str, "%s", read_f.name_str);
  snprintf(e->reason, sizeof e->reason, "%s", reason);
  // No response: does not write (tries again on the next opening). No trailer:
  // valid for a day. With a trailer: valid until the signature expires.
  e->expires = !body_text ? 0 : e->n ? expiresOf(e->url[0]) : (long)time(NULL) + 86400;
  if (body_text) writeDisk(e);
  else { coolUntil = time(NULL) + 60; snprintf(lastCrash, sizeof lastCrash, "%s", e->reason); }
  unlock();
  free(body_text);
  return NULL;
}

void trailer_imdb_request(const char *imdb) { trailer_imdb_request_kind(imdb, -1); }
void trailer_imdb_request_kind(const char *imdb, int series2) {
  Entry *e;
  pthread_t f;
  char *arg;
  if (!imdb || (strncmp(imdb, "tt", 2) && strncmp(imdb, "tmdb:", 5)) || strlen(imdb) >= sizeof e->imdb) return;
  trailer_cache_clear_one_turn();
  lock();
  e = reserve(imdb);
  if (!e->answered && !e->emFlight && readDisk(e)) e->answered = 1;
  if (e->emFlight || valid(e)) { unlock(); return; }
  // Cooling down after a lookup got no answer (see trailer_apple.c).
  if (time(NULL) < coolUntil) { e->answered = 1; e->expires = 0; e->n = 0; snprintf(e->reason, sizeof e->reason, "paused, last: %s", lastCrash[0] ? lastCrash : "?"); unlock(); return; }
  e->emFlight = 1; e->answered = 0;
  unlock();
  arg = malloc(strlen(imdb) + 2);
  if (!arg) return;
  arg[0] = (char)('1' + (series2 < 0 ? -1 : series2 ? 1 : 0));
  strcpy(arg + 1, imdb);
  if (pthread_create(&f, NULL, fetch, arg) == 0) pthread_detach(f);
  else { free(arg); lock(); e->emFlight = 0; unlock(); }
}

const char *trailer_imdb_url(const char *imdb, const char **name_str) {
  // A copy, for the same reason as trailer_apple_url. Main thread only.
  static char copy[2][1024], copyName[2][64];
  static int turn;
  Entry *e;
  const char *r = NULL;
  if (!imdb || !imdb[0]) return NULL;
  lock();
  e = find(imdb);
  if (e && valid(e) && e->n) {
    // The Settings ceiling: the largest definition that does not exceed it; with
    // none below the ceiling, the smallest there is.
    int ceiling = settings_trailer_quality(), i, k = e->n - 1;
    for (i = 0; i < e->n; i++) if (!ceiling || e->alt[i] <= ceiling) { k = i; break; }
    turn ^= 1;
    snprintf(copy[turn], sizeof copy[turn], "%s", e->url[k]);
    snprintf(copyName[turn], sizeof copyName[turn], "%s", e->name_str);
    r = copy[turn];
    if (name_str) *name_str = copyName[turn];
  }
  unlock();
  return r;
}

const char *trailer_imdb_reason(const char *imdb) {
  static char copy[64];
  Entry *e;
  copy[0] = 0;
  if (!imdb || !imdb[0]) return copy;
  lock();
  e = find(imdb);
  if (!e) snprintf(copy, sizeof copy, "not asked");
  else if (!e->answered) snprintf(copy, sizeof copy, "asking");
  else if (e->reason[0]) snprintf(copy, sizeof copy, "%s", e->reason);
  else snprintf(copy, sizeof copy, "%s", e->n ? "found" : "none (saved answer)");
  unlock();
  return copy;
}

int trailer_imdb_answered(const char *imdb) {
  Entry *e;
  int r;
  if (!imdb || !imdb[0]) return 1;
  lock();
  e = find(imdb);
  r = !e || e->answered;
  unlock();
  return r;
}
