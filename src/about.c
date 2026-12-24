#include "about.h"
#include "data.h"
#include "discovery.h"
#include "js.h"
#include "lang.h"
#include "net.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define AB_MAX     1500                  // titles known at once; the oldest one gives way
#define AB_WAITING  400
#define AB_THREADS    2
#define AB_FILE    "title-about.txt"

typedef struct {
  char  imdb[16];
  unsigned key;                          // of the id: found without comparing 1500 texts
  char  genres[80];
  char *synopsis;
  short minutes, year, rating;
  char  series2, asked;                  // asked: Cinemeta was, and this is all there is
  time_t tried;                          // when it was last asked since the app started
} About;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  signal_ = PTHREAD_COND_INITIALIZER;
static About   *v;
static int      n, next, readFile, dirty, threads, busy;
static unsigned gen;
static struct { char imdb[16]; char series2; } waiting[AB_WAITING];
static int      nWaiting;

static int idOf(const char *imdb, char out[16]) {   // the title's, without the episode
  int k = 0;
  if (imdb && !strncmp(imdb, "tt", 2)) while (imdb[k] && imdb[k] != ':' && k < 15) { out[k] = imdb[k]; k++; }
  out[k] = 0;
  return k > 2;
}
static unsigned keyOf(const char *id) {
  unsigned h = 2166136261u;
  while (*id) h = (h ^ (unsigned char)*id++) * 16777619u;
  return h;
}
static About *find(const char *id) {
  unsigned k = keyOf(id);
  for (int i = 0; i < n; i++) if (v[i].key == k && !strcmp(v[i].imdb, id)) return &v[i];
  return NULL;
}
static About *place(const char *id) {
  About *a = find(id);
  if (a) return a;
  if (!v && !(v = calloc(AB_MAX, sizeof *v))) return NULL;
  if (n < AB_MAX) a = &v[n++];
  else { a = &v[next]; next = (next + 1) % AB_MAX; free(a->synopsis); }
  memset(a, 0, sizeof *a);
  snprintf(a->imdb, sizeof a->imdb, "%s", id);
  a->key = keyOf(id);
  return a;
}
static void readDisk(void) {             // with the lock held
  char *t, *l, *end_pos;
  if (readFile) return;
  readFile = 1;
  if (!(t = data_read(AB_FILE))) return;
  for (l = t; l && *l; l = end_pos) {
    char id[16] = "", g[80] = "", s = 0;
    int m = 0, y = 0, r = 0, asked = 0;
    About *a;
    if ((end_pos = strchr(l, '\n')) != NULL) *end_pos++ = 0;
    if (sscanf(l, "%15s %c %d %d %d %d %79[^\n]", id, &s, &m, &y, &r, &asked, g) < 6 || !(a = place(id))) continue;
    a->series2 = s == 's'; a->minutes = (short)m; a->year = (short)y; a->rating = (short)r; a->asked = (char)asked;
    snprintf(a->genres, sizeof a->genres, "%s", g);
  }
  free(t);
}
void about_save(void) {
  char *t = NULL;
  size_t k = 0, cap;
  pthread_mutex_lock(&lock);
  if (dirty) {
    dirty = 0;
    cap = (size_t)n * 128 + 1;
    if ((t = malloc(cap)) != NULL)
      for (int i = 0; i < n; i++)
        if (v[i].minutes || v[i].genres[0] || v[i].asked)
          k += (size_t)snprintf(t + k, cap - k, "%s %c %d %d %d %d %s\n", v[i].imdb, v[i].series2 ? 's' : 'm',
                                v[i].minutes, v[i].year, v[i].rating, v[i].asked, v[i].genres);
  }
  pthread_mutex_unlock(&lock);
  if (t && k) data_write_light(AB_FILE, t);
  free(t);
}

// --- Reading -----------------------------------------------------------------
// ["science-fiction","drama"] or ["Sci-Fi","Drama"] as "Sci-Fi, Drama".
static void genresOf(const char *p, const char *f, char *dst, size_t size) {
  const char *g = p;
  size_t k = 0;
  dst[0] = 0;
  while ((g = strstr(g, "\"genres\"")) != NULL && g < f) {
    g += 8;
    while (*g == ' ' || *g == ':') g++;
    if (*g != '[') continue;
    for (g++; g < f && *g && *g != ']'; ) {
      char one[40] = "";
      size_t z = 0;
      if (*g != '"') { g++; continue; }
      for (g++; *g && *g != '"'; g++) if (z + 1 < sizeof one) one[z++] = *g;
      if (*g) g++;
      one[z] = 0;
      if (!strcmp(one, "science-fiction") || !strcmp(one, "Science Fiction")) snprintf(one, sizeof one, "Sci-Fi");
      else if (islower((unsigned char)one[0]))
        for (z = 0; one[z]; z++) {
          if (one[z] == '-') one[z] = ' ';
          if (!z || one[z - 1] == ' ') one[z] = (char)toupper((unsigned char)one[z]);
        }
      if (!one[0] || !strcmp(one, "None") || k + strlen(one) + 3 > size) continue;
      k += (size_t)snprintf(dst + k, size - k, "%s%s", k ? ", " : "", one);
    }
    return;
  }
}
int about_minutes(const char *meta) {
  int best = 0;
  for (const char *p = meta; p && *p; ) {
    char *e;
    long x;
    if (!isdigit((unsigned char)*p)) { p++; continue; }
    x = strtol(p, &e, 10);
    while (*e == ' ') e++;
    if (*e == 'h') {
      best = (int)x * 60;
      for (e++; *e && !isdigit((unsigned char)*e) && *e != '\xc2'; e++) ;
      if (isdigit((unsigned char)*e)) best += (int)strtol(e, &e, 10);
      return best;
    }
    if (!strncmp(e, "min", 3)) return (int)x;
    p = e;
  }
  return best;
}
static void take(About *a, const char *genres, const char *syn, int minutes, int year, int rating) {
  if (genres[0] && strcmp(a->genres, genres)) { snprintf(a->genres, sizeof a->genres, "%s", genres); dirty = 1; gen++; }
  if (minutes > 0 && minutes < 2000 && a->minutes != minutes) { a->minutes = (short)minutes; dirty = 1; gen++; }
  if (year > 0 && a->year != year) { a->year = (short)year; dirty = 1; gen++; }
  if (rating > 0 && a->rating != rating) { a->rating = (short)rating; dirty = 1; gen++; }
  if (syn[0] && (!a->synopsis || strcmp(a->synopsis, syn))) { free(a->synopsis); a->synopsis = strdup(syn); gen++; }
}

void about_trakt(const char *imdb, int series2, const char *block, const char *end_pos) {
  char id[16], g[80], s[600] = "";
  About *a;
  if (!block || !end_pos || !idOf(imdb, id)) return;
  genresOf(block, end_pos, g, sizeof g);
  js_text(block, end_pos, "overview", s, sizeof s);
  pthread_mutex_lock(&lock);
  readDisk();
  if ((a = place(id)) != NULL) {
    a->series2 = (char)series2;
    // Trakt's own rating is not IMDb's, and the badge says IMDb: left out.
    take(a, g, s, (int)js_num(block, end_pos, "runtime", 0.0), (int)js_num(block, end_pos, "year", 0.0), 0);
  }
  pthread_mutex_unlock(&lock);
}

// --- Cinemeta ------------------------------------------------------------------
static void *worker(void *u) {
  (void)u;
  pthread_mutex_lock(&lock);
  for (;;) {
    char id[16], url[120], g[80] = "", s[600] = "", t[40] = "", *body_text;
    int shows, minutes = 0, year = 0, rating = 0;
    About *a;
    if (!nWaiting) {
      if (!busy && dirty) { pthread_mutex_unlock(&lock); about_save(); pthread_mutex_lock(&lock); if (nWaiting) continue; }
      pthread_cond_wait(&signal_, &lock);
      continue;
    }
    snprintf(id, sizeof id, "%s", waiting[0].imdb); shows = waiting[0].series2;
    memmove(waiting, waiting + 1, sizeof waiting[0] * (size_t)--nWaiting);
    busy++;
    pthread_mutex_unlock(&lock);
    snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/meta/%s/%s.json", shows ? "series" : "movie", id);
    if ((body_text = net_download(url, 12)) != NULL) {
      // Only what comes before a show's episodes: they have names and texts of their own.
      const char *p = strstr(body_text, "\"meta\""), *f;
      p = p ? strchr(p, '{') : NULL;
      if (p && (f = js_end(p)) != NULL) {
        const char *videos;
        js_text_root_em(p, f, "description", s, sizeof s);
        if (js_text_root_em(p, f, "runtime", t, sizeof t)) minutes = about_minutes(t);
        if (!minutes) minutes = atoi(t);
        if (js_text_root_em(p, f, "releaseInfo", t, sizeof t)) year = atoi(t);
        if (js_text_root_em(p, f, "imdbRating", t, sizeof t)) rating = (int)(atof(t) * 10.0 + 0.5);
        genresOf(p, (videos = strstr(p, "\"videos\"")) != NULL && videos < f && !strstr(videos, "\"genres\"") ? videos : f, g, sizeof g);
      }
    }
    pthread_mutex_lock(&lock);
    busy--;
    if (body_text && (a = place(id)) != NULL) {
      a->series2 = (char)shows;
      take(a, g, s, minutes, year, rating);
      a->asked = 1; dirty = 1;
    }
    free(body_text);
  }
  return NULL;
}
void about_ask(const char *imdb, const char *kind, int synopsis, int first) {
  char id[16];
  const About *a;
  int i, shows = kind && !strcmp(kind, "series");
  if (!idOf(imdb, id)) return;
  pthread_mutex_lock(&lock);
  readDisk();
  a = find(id);
  // What it did not say once it will not say now; only the synopsis is not on disk. One the
  // network failed is asked again later.
  if (a && ((synopsis ? a->synopsis != NULL : a->asked || (a->genres[0] && a->minutes)) ||
            (a->tried && (a->asked || time(NULL) - a->tried < 90)))) {
    pthread_mutex_unlock(&lock);
    return;
  }
  for (i = 0; i < nWaiting; i++) if (!strcmp(waiting[i].imdb, id)) break;
  if (i == nWaiting) {
    About *b = place(id);
    if (nWaiting >= AB_WAITING) { if (!first) { pthread_mutex_unlock(&lock); return; } i = --nWaiting; }
    snprintf(waiting[i].imdb, sizeof waiting[i].imdb, "%s", id);
    waiting[i].series2 = (char)shows;
    nWaiting++;
    if (b) b->tried = time(NULL);
    if (threads < AB_THREADS) {
      pthread_t t;
      if (pthread_create(&t, NULL, worker, NULL) == 0) { pthread_detach(t); threads++; }
    }
    pthread_cond_signal(&signal_);
  }
  if (first && i > 0) {
    char s = waiting[i].series2;
    memmove(waiting + 1, waiting, sizeof waiting[0] * (size_t)i);
    snprintf(waiting[0].imdb, sizeof waiting[0].imdb, "%s", id);
    waiting[0].series2 = s;
  }
  pthread_mutex_unlock(&lock);
}

// --- Asking -------------------------------------------------------------------
int about_get(const char *imdb, TitleAbout *out) {
  char id[16];
  const About *a;
  int r = 0;
  memset(out, 0, sizeof *out);
  if (!idOf(imdb, id)) return 0;
  pthread_mutex_lock(&lock);
  readDisk();
  if ((a = find(id)) != NULL) {
    snprintf(out->genres, sizeof out->genres, "%s", a->genres);
    snprintf(out->synopsis, sizeof out->synopsis, "%s", a->synopsis ? a->synopsis : "");
    out->minutes = a->minutes; out->year = a->year; out->rating = a->rating;
    r = a->genres[0] || a->synopsis || a->minutes || a->year;
  }
  pthread_mutex_unlock(&lock);
  return r;
}
unsigned about_gen(void) {
  unsigned r;
  pthread_mutex_lock(&lock);
  r = gen;
  pthread_mutex_unlock(&lock);
  return r;
}

int about_fill(CatItem *c) {
  TitleAbout a;
  int did = 0;
  if (!about_get(c->imdb, &a)) return 0;
  if (!c->synopsis[0] && a.synopsis[0]) { snprintf(c->synopsis, sizeof c->synopsis, "%s", a.synopsis); did = 1; }
  if (a.genres[0] && !strstr(c->genre_name, "\xc2\xb7")) {   // "Movie", or nothing: the catalogs' two genres
    char one[2][40] = { "", "" };
    const char *p = a.genres;
    for (int i = 0; i < 2 && *p; i++) {
      size_t z = strcspn(p, ",");
      snprintf(one[i], sizeof one[i], "%.*s", (int)z, p);
      p += z; p += strspn(p, ", ");
    }
    snprintf(c->genre_name, sizeof c->genre_name, "%s  \xc2\xb7  %s%s%s", i18n(!strcmp(c->kind, "series") ? "TV Show" : "Filme"),
             desc_genre_pt(one[0]), one[1][0] ? "  \xc2\xb7  " : "", one[1][0] ? desc_genre_pt(one[1]) : "");
    did = 1;
  }
  // "2024" alone, or nothing: a line that already says more is the catalog's own.
  if ((!c->meta[0] || strspn(c->meta, "0123456789") == strlen(c->meta)) && (a.minutes || (a.year && !c->meta[0]))) {
    int y = atoi(c->meta);
    if (y <= 0) y = a.year;
    if (y > 0 && a.minutes) snprintf(c->meta, sizeof c->meta, "%d  \xc2\xb7  %d min", y, a.minutes);
    else if (y > 0)         snprintf(c->meta, sizeof c->meta, "%d", y);
    else                    snprintf(c->meta, sizeof c->meta, "%d min", a.minutes);
    did = 1;
  }
  if (c->rating <= 0 && a.rating > 0) { c->rating = a.rating; did = 1; }
  return did;
}
