// Taste map — see map.h. Three parts, in this order in the file:
//   1. pure reading of TMDB's JSON (tested in tests/map.c);
//   2. the crossing, also pure;
//   3. what has state: seeds from the main thread, the TMDB thread and the cache.
#include "map.h"
#include "js.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NV_MAP_PURE
#include "catalog.h"
#include "discovery.h"
#include "progress.h"
#include "saved.h"
#include "data.h"
#include "net.h"
#include <pthread.h>
#endif

#define TMDB_IMG "https://image.tmdb.org/t/p/"

// ---------------------------------------------------------------------------
// 1. LEITURA

// Value of a DEPTH 1 key of the object that starts at `ini`.
// js_text/js_num stop at the first occurrence of the name, and TMDB repeats
// names inside nested objects: in /tv, "vote_average" of
// last_episode_to_air comes BEFORE the root one, and "name" of created_by[] before the
// title. Returns the pointer to the first character of the value.
static const char *valueRoot(const char *ini, const char *end_pos, const char *key2) {
  const char *p = ini;
  size_t k = strlen(key2);
  int prof = 0;
  if (!p) return NULL;
  while (*p && (!end_pos || p < end_pos) && *p != '{') p++;
  if (!*p || (end_pos && p >= end_pos)) return NULL;
  for (; *p && (!end_pos || p < end_pos); p++) {
    char c = *p;
    if (c == '"') {
      const char *s = p + 1, *q = s;
      while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
      if (!*q) return NULL;
      if (prof == 1 && (size_t)(q - s) == k && !memcmp(s, key2, k)) {
        const char *v = q + 1;
        while (*v == ' ' || *v == '\n' || *v == '\r' || *v == '\t') v++;
        if (*v == ':') {
          v++;
          while (*v == ' ' || *v == '\n' || *v == '\r' || *v == '\t') v++;
          return v;
        }
      }
      p = q;
    } else if (c == '{' || c == '[') prof++;
    else if (c == '}' || c == ']') { prof--; if (prof <= 0) return NULL; }
  }
  return NULL;
}

static double numRoot(const char *body_text, const char *key2, double default_) {
  const char *v = valueRoot(body_text, NULL, key2);
  if (!v || !(*v == '-' || (*v >= '0' && *v <= '9'))) return default_;
  return atof(v);
}

// Copies text and replaces what would break the cache (tab, end of line) with a space.
static void copyClears(char *dst, size_t n, const char *src) {
  size_t i;
  if (!dst || !n) return;
  snprintf(dst, n, "%s", src ? src : "");
  for (i = 0; dst[i]; i++)
    if (dst[i] == '\t' || dst[i] == '\n' || dst[i] == '\r') dst[i] = ' ';
}

static void urlImg(char *dst, size_t n, const char *size, const char *path_str) {
  if (path_str && path_str[0] == '/') snprintf(dst, n, TMDB_IMG "%s%s", size, path_str);
}

static int yearOf(const char *data) {
  if (!data || strlen(data) < 4) return 0;
  if (!isdigit((unsigned char)data[0])) return 0;
  return atoi(data) > 1870 ? atoi(data) : 0;
}

// One element of recommendations.results / combined_credits.
static void readWorkList(const char *p, const char *f, MapWork *o, long *gen, int *nGen) {
  char t[160] = "", cam[128] = "", data[16] = "", mt[12] = "";
  memset(o, 0, sizeof *o);
  o->catIndex = -1;
  o->tmdb = (long)js_num(p, f, "id", 0.0);
  js_text(p, f, "media_type", mt, sizeof mt);
  if (!js_text(p, f, "title", t, sizeof t)) js_text(p, f, "name", t, sizeof t);
  copyClears(o->title_text, sizeof o->title_text, t);
  snprintf(o->kind, sizeof o->kind, "%s", !strcmp(mt, "tv") ? "series" : "movie");
  if (!mt[0] && !js_text(p, f, "release_date", data, sizeof data) &&
      js_text(p, f, "first_air_date", data, sizeof data))
    snprintf(o->kind, sizeof o->kind, "series");
  if (!data[0] && !js_text(p, f, "release_date", data, sizeof data))
    js_text(p, f, "first_air_date", data, sizeof data);
  o->year = yearOf(data);
  if (js_text(p, f, "poster_path", cam, sizeof cam)) urlImg(o->poster, sizeof o->poster, "w185", cam);
  cam[0] = 0;
  if (js_text(p, f, "backdrop_path", cam, sizeof cam)) urlImg(o->bg, sizeof o->bg, "w780", cam);
  { char sin[600] = "";
    js_text(p, f, "overview", sin, sizeof sin);
    copyClears(o->synopsis, sizeof o->synopsis, sin); }
  o->rating = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  o->votes = (int)js_num(p, f, "vote_count", 0.0);
  if (gen && nGen) {
    // js_array only delivers object/text elements; genre_ids is numbers.
    const char *g = valueRoot(p, f, "genre_ids");
    *nGen = 0;
    if (g && *g == '[') { g++; while (*g == ' ') g++; } else g = NULL;
    while (g && *nGen < MAP_GEN_MAX && (*g == '-' || isdigit((unsigned char)*g))) {
      gen[(*nGen)++] = atol(g);
      while (*g && *g != ',' && *g != ']') g++;
      if (*g != ',') break;
      g++;
      while (*g == ' ') g++;
    }
  }
}

static void addPerson(MapSeed *s, long id, const char *name_str, const char *photo, int dir) {
  int i;
  if (!name_str || !name_str[0] || s->nPeople >= MAP_PEOPLE_MAX) return;
  for (i = 0; i < s->nPeople; i++) if (s->people[i].id == id) return;
  s->people[s->nPeople].id = id;
  copyClears(s->people[s->nPeople].name_str, sizeof s->people[0].name_str, name_str);
  s->people[s->nPeople].photo[0] = 0;
  urlImg(s->people[s->nPeople].photo, sizeof s->people[0].photo, "w185", photo);
  s->people[s->nPeople].direction = dir;
  s->nPeople++;
}

int map_read_detail(const char *json, int series2, MapSeed *s) {
  char t[200] = "", cam[128] = "", data[16] = "", imdb[24] = "";
  const char *v, *endV, *p;
  if (!json || !s || json[0] != '{') return 0;
  if (js_text_root(json, series2 ? "name" : "title", t, sizeof t) && t[0])
    copyClears(s->work.title_text, sizeof s->work.title_text, t);
  if (js_text_root(json, "poster_path", cam, sizeof cam))
    urlImg(s->work.poster, sizeof s->work.poster, "w185", cam);
  cam[0] = 0;
  if (js_text_root(json, "backdrop_path", cam, sizeof cam))
    urlImg(s->work.bg, sizeof s->work.bg, "w780", cam);
  { char sin[900] = "";
    if (js_text_root(json, "overview", sin, sizeof sin) && sin[0])
      copyClears(s->work.synopsis, sizeof s->work.synopsis, sin); }
  if (js_text_root(json, series2 ? "first_air_date" : "release_date", data, sizeof data))
    if (yearOf(data)) s->work.year = yearOf(data);
  if (!series2 && js_text_root(json, "imdb_id", imdb, sizeof imdb) && imdb[0])
    snprintf(s->work.imdb, sizeof s->work.imdb, "%s", imdb);
  { double va = numRoot(json, "vote_average", -1.0);
    if (va >= 0) s->work.rating = (int)(va * 10.0 + 0.5);
    s->work.votes = (int)numRoot(json, "vote_count", (double)s->work.votes); }
  { long id = (long)numRoot(json, "id", 0.0); if (id > 0) s->work.tmdb = id; }
  snprintf(s->work.kind, sizeof s->work.kind, "%s", series2 ? "series" : "movie");

  // generos da raiz
  v = valueRoot(json, NULL, "genres");
  if (v && *v == '[') {
    s->nGen = 0;
    endV = js_end(v);
    for (p = v + 1; p && p < endV && *p; ) {
      while (*p && *p != '{' && *p != ']') p++;
      if (*p != '{') break;
      { const char *f = js_end(p);
        if (s->nGen < MAP_GEN_MAX) {
          s->gen[s->nGen].id = (long)js_num(p, f, "id", 0.0);
          js_text(p, f, "name", s->gen[s->nGen].name_str, sizeof s->gen[0].name_str);
          if (s->gen[s->nGen].name_str[0]) s->nGen++;
        }
        p = f ? f + 1 : NULL; }
    }
  }

  // keywords.keywords (filme) ou keywords.results (serie)
  v = valueRoot(json, NULL, "keywords");
  if (v && *v == '{') {
    endV = js_end(v);
    p = js_array(v, endV, series2 ? "results" : "keywords");
    s->nKw = 0;
    while (p && p < endV && s->nKw < MAP_KW_MAX) {
      const char *f = js_end(p);
      s->kw[s->nKw].id = (long)js_num(p, f, "id", 0.0);
      s->kw[s->nKw].name_str[0] = 0;
      js_text(p, f, "name", s->kw[s->nKw].name_str, sizeof s->kw[0].name_str);
      if (s->kw[s->nKw].name_str[0]) s->nKw++;
      p = js_next(f);
    }
  }

  // Directing/creating first: it is the strongest thread between two stories.
  s->nPeople = 0;
  if (series2) {
    v = valueRoot(json, NULL, "created_by");
    if (v && *v == '[') {
      endV = js_end(v);
      for (p = v + 1; p && p < endV && *p; ) {
        while (*p && *p != '{' && *p != ']') p++;
        if (*p != '{') break;
        { const char *f = js_end(p);
          char name_str[80] = "", photo[128] = "";
          js_text(p, f, "name", name_str, sizeof name_str);
          js_text(p, f, "profile_path", photo, sizeof photo);
          addPerson(s, (long)js_num(p, f, "id", 0.0), name_str, photo, 1);
          p = f ? f + 1 : NULL; }
      }
    }
  }
  v = valueRoot(json, NULL, "credits");
  if (v && *v == '{') {
    const char *fc = js_end(v);
    const char *crew = valueRoot(v, fc, "crew");
    const char *cast = valueRoot(v, fc, "cast");
    if (!series2 && crew && *crew == '[') {
      const char *fcr = js_end(crew);
      for (p = crew + 1; p && p < fcr && *p; ) {
        while (*p && *p != '{' && *p != ']') p++;
        if (*p != '{') break;
        { const char *f = js_end(p);
          char job[32] = "";
          js_text(p, f, "job", job, sizeof job);
          if (!strcmp(job, "Director")) {
            char name_str[80] = "", photo[128] = "";
            js_text(p, f, "name", name_str, sizeof name_str);
            js_text(p, f, "profile_path", photo, sizeof photo);
            addPerson(s, (long)js_num(p, f, "id", 0.0), name_str, photo, 1);
          }
          p = f ? f + 1 : NULL; }
      }
    }
    if (cast && *cast == '[') {
      const char *fca = js_end(cast);
      int k = 0;
      for (p = cast + 1; p && p < fca && *p && k < 8; ) {
        while (*p && *p != '{' && *p != ']') p++;
        if (*p != '{') break;
        { const char *f = js_end(p);
          char name_str[80] = "", photo[128] = "";
          js_text(p, f, "name", name_str, sizeof name_str);
          js_text(p, f, "profile_path", photo, sizeof photo);
          addPerson(s, (long)js_num(p, f, "id", 0.0), name_str, photo, 0);
          k++;
          p = f ? f + 1 : NULL; }
      }
    }
  }

  v = valueRoot(json, NULL, "recommendations");
  if (v && *v == '{') {
    endV = js_end(v);
    p = js_array(v, endV, "results");
    s->nRec = 0;
    while (p && p < endV && s->nRec < MAP_REC_MAX) {
      const char *f = js_end(p);
      MapRec *r = &s->rec[s->nRec];
      readWorkList(p, f, &r->o, r->genres, &r->nGen);
      if (r->o.tmdb > 0 && r->o.title_text[0] && r->o.poster[0]) s->nRec++;
      p = js_next(f);
    }
  }
  return s->work.title_text[0] != 0;
}

int map_read_credits(const char *json, int direction, MapCredits *c) {
  const char *arr, *endA, *p;
  if (!json || !c) return 0;
  c->n = 0;
  arr = valueRoot(json, NULL, direction ? "crew" : "cast");
  if (!arr || *arr != '[') return 0;
  endA = js_end(arr);
  for (p = arr + 1; p && p < endA && *p; ) {
    const char *f;
    MapWork o;
    int i, j;
    while (*p && *p != '{' && *p != ']') p++;
    if (*p != '{') break;
    f = js_end(p);
    if (direction) {
      char job[32] = "";
      js_text(p, f, "job", job, sizeof job);
      if (strcmp(job, "Director") && strcmp(job, "Creator")) { p = f ? f + 1 : NULL; continue; }
    }
    readWorkList(p, f, &o, NULL, NULL);
    p = f ? f + 1 : NULL;
    if (o.tmdb <= 0 || !o.poster[0] || o.votes < 50) continue;
    for (i = 0; i < c->n; i++) if (c->works[i].tmdb == o.tmdb) break;
    if (i < c->n) continue;
    // Insertion sorted by votes: what the person did that is most seen comes first.
    for (i = 0; i < c->n && c->works[i].votes >= o.votes; i++) {}
    if (i >= MAP_CRED_MAX) continue;
    if (c->n < MAP_CRED_MAX) c->n++;
    for (j = c->n - 1; j > i; j--) c->works[j] = c->works[j - 1];
    c->works[i] = o;
  }
  return c->n;
}

// ---------------------------------------------------------------------------
// THEMES. TMDB keywords have no translation in the API (they come in English with
// any `language`). The table covers the ones that most often appear in popular movies and
// series; outside it the word does not become a theme — the genre (which is
// translated by TMDB) covers the gap. In English the name comes back through the language table
// (lang_tab.h), like any other text.
static const char *const THEMES[][2] = {
  { "alien", "alien" }, { "alien invasion", "alien invasion" },
  { "alternate history", "alternate history" }, { "amnesia", "amnesia" },
  { "android", "androides" }, { "apocalypse", "apocalipse" },
  { "artificial intelligence (a.i.)", "artificial intelligence (a.i.)" },
  { "assassin", "assassinos" }, { "based on comic", "based on comic" },
  { "based on novel or book", "based on novel or book" },
  { "based on true story", "based on true story" }, { "biography", "biografia" },
  { "black hole", "black hole" }, { "brother brother relationship", "brother brother relationship" },
  { "coming of age", "amadurecimento" }, { "conspiracy", "conspiracy" },
  { "corruption", "corruption" }, { "cyberpunk", "cyberpunk" },
  { "dark comedy", "dark comedy" }, { "detective", "detetives" },
  { "drug cartel", "cartel" }, { "drugs", "drogas" }, { "dystopia", "distopia" },
  { "espionage", "espionagem" }, { "extraterrestrial technology", "extraterrestrial technology" },
  { "family", "family" }, { "father daughter relationship", "father daughter relationship" },
  { "father son relationship", "father son relationship" }, { "friendship", "amizade" },
  { "future", "futuro" }, { "gangster", "gangster" }, { "ghost", "fantasmas" },
  { "heist", "assalto" }, { "hitman", "hitman" },
  { "haunted house", "haunted house" }, { "hacker", "hackers" },
  { "high school", "high school" }, { "investigation", "investigation" },
  { "kidnapping", "sequestro" }, { "loneliness", "loneliness" }, { "love", "amor" },
  { "mafia", "mafia" }, { "magic", "magia" }, { "martial arts", "martial arts" },
  { "memory", "memory" }, { "mental illness", "mental illness" },
  { "mind control", "mind control" }, { "monster", "monstros" },
  { "mother daughter relationship", "mother daughter relationship" }, { "multiverse", "multiverso" },
  { "murder", "assassinato" }, { "mystery", "mystery" }, { "mythology", "mitologia" },
  { "nightmare", "pesadelo" }, { "nuclear war", "nuclear war" },
  { "obsession", "obsession" }, { "parallel world", "parallel world" },
  { "police", "police" }, { "politics", "politics" }, { "post-apocalyptic future", "post-apocalyptic future" },
  { "prison", "prison" }, { "psychopath", "psicopatas" }, { "psychological thriller", "psychological thriller" },
  { "revenge", "revenge" }, { "robot", "robot" }, { "romance", "romance" },
  { "sci-fi", "sci-fi" }, { "secret identity", "secret identity" },
  { "serial killer", "serial killer" }, { "small town", "small town" },
  { "space", "space" }, { "space travel", "space travel" }, { "spy", "spy" },
  { "superhero", "superhero" }, { "supernatural", "sobrenatural" },
  { "survival", "survival" }, { "teenager", "teenager" },
  { "time loop", "time loop" }, { "time travel", "time travel" },
  { "twist ending", "twist ending" }, { "vampire", "vampiros" },
  { "virtual reality", "virtual reality" }, { "war", "guerra" },
  { "witch", "bruxas" }, { "world war ii", "world war ii" },
  { "zombie", "zumbis" }, { "zombie apocalypse", "zombie apocalypse" },
  { "dream", "sonhos" }, { "grief", "luto" }, { "hope", "hope" },
  { "sibling relationship", "brother brother relationship" }, { "cult", "seitas" },
  { "anime", "anime" }, { "based on manga", "based on manga" },
  { "desert", "deserto" }, { "ocean", "oceano" }, { "island", "ilha" },
  { "road trip", "road trip" }, { "chosen one", "chosen one" },
};

const char *map_theme_name(const char *kw) {
  size_t i;
  if (!kw || !kw[0]) return NULL;
  // Always Portuguese: the language table's key IS Portuguese, and whoever
  // draws goes through i18n() like all of the app's text (lang.h).
  for (i = 0; i < sizeof THEMES / sizeof THEMES[0]; i++)
    if (!strcmp(THEMES[i][0], kw)) return THEMES[i][1];
  return NULL;
}

// ---------------------------------------------------------------------------
// 2. CRUZAMENTO

unsigned map_hash_title(const char *t) {
  unsigned h = 2166136261u;
  if (!t) return 0;
  for (; *t; t++) {
    unsigned char c = (unsigned char)*t;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) {
      h ^= c; h *= 16777619u;
    }
  }
  return h;
}

static long long keyWork(const MapWork *o) {
  if (o->tmdb > 0) return (long long)o->tmdb * 2 + (!strcmp(o->kind, "series") ? 1 : 0);
  if (o->catIndex >= 0) return -1 - (long long)o->catIndex;
  return -(long long)map_hash_title(o->title_text) - 100000000LL;
}

static int popcount(unsigned v) { int n = 0; while (v) { n += v & 1u; v >>= 1; } return n; }

typedef struct {
  MapWork o;
  long gen[MAP_GEN_MAX]; int nGen;
  unsigned of;          // sementes que recomendam
  float q;              // qualidade propria
  int used;
} Cand;

#define CAND_MAX (MAP_NO_MAX * MAP_REC_MAX)
static Cand cands[CAND_MAX];

static int genCommon(const MapSeed *s, const long *gen, int nGen) {
  int i, j, n = 0;
  for (i = 0; i < s->nGen; i++)
    for (j = 0; j < nGen; j++) if (s->gen[i].id == gen[j]) { n++; break; }
  return n;
}

// The best link between two seeds. Returns MAPA_ELO_* and fills in the reason.
static int eloOf(const MapSeed *s, int n, int a, int b, char *reason, size_t size) {
  const MapSeed *A = &s[a], *B = &s[b];
  int i, j, best = -1, bestN = 0;
  reason[0] = 0;
  // Theme: the RAREST common word on the map is the most specific.
  for (i = 0; i < A->nKw; i++) {
    const char *name_str = map_theme_name(A->kw[i].name_str);
    if (!name_str) continue;
    for (j = 0; j < B->nKw; j++) if (A->kw[i].id == B->kw[j].id) break;
    if (j >= B->nKw) continue;
    { int k, freq = 0;
      for (k = 0; k < n; k++) {
        int q;
        for (q = 0; q < s[k].nKw; q++) if (s[k].kw[q].id == A->kw[i].id) { freq++; break; }
      }
      if (best < 0 || freq < bestN) { best = i; bestN = freq; } }
  }
  if (best >= 0) {
    snprintf(reason, size, "%s", map_theme_name(A->kw[best].name_str));
    return MAP_ELO_THEME;
  }
  for (i = 0; i < A->nPeople; i++)
    for (j = 0; j < B->nPeople; j++)
      if (A->people[i].id == B->people[j].id) {
        snprintf(reason, size, "%s", A->people[i].name_str);
        return MAP_ELO_PERSON;
      }
  for (i = 0; i < A->nGen; i++)
    for (j = 0; j < B->nGen; j++)
      if (A->gen[i].id == B->gen[j].id) {
        snprintf(reason, size, "%s", A->gen[i].name_str);
        return MAP_ELO_GENRE;
      }
  if (A->work.year && B->work.year && A->work.year / 10 == B->work.year / 10) {
    snprintf(reason, size, "%d", (A->work.year / 10) * 10);
    return MAP_ELO_DECADE;
  }
  return MAP_ELO_NOTHING;
}

typedef struct { int a, b, c; float score; int elo; char reason[64]; } Option;

void map_cross(const MapSeed *s, int n, const MapCredits *cred,
                 int nCred, const unsigned *watched2, int nWatched, Map *m) {
  static Option ops[MAP_NO_MAX * MAP_NO_MAX * 3];
  int nc = 0, nOps = 0, i, j, k;
  int useNo[MAP_NO_MAX];
  unsigned rev = m->revision;
  memset(m, 0, sizeof *m);
  m->revision = rev;
  if (n > MAP_NO_MAX) n = MAP_NO_MAX;
  m->nNo = n;
  m->state = n > 0 ? MAP_LOCAL : MAP_EMPTY;
  for (i = 0; i < n; i++) {
    m->no[i] = s[i].work;
    m->noOrigin[i] = s[i].origin;
    if (s[i].when) m->state = MAP_CROSSED;
  }

  // Candidates: the union of the recommendations, with the mask of who recommended.
  for (i = 0; i < n; i++)
    for (j = 0; j < s[i].nRec; j++) {
      const MapRec *r = &s[i].rec[j];
      long long ch = keyWork(&r->o);
      unsigned h = map_hash_title(r->o.title_text);
      int v;
      for (v = 0; v < n; v++)
        if (keyWork(&s[v].work) == ch || map_hash_title(s[v].work.title_text) == h) break;
      if (v < n) continue;
      for (v = 0; v < nWatched; v++) if (watched2[v] == h) break;
      if (v < nWatched) continue;
      for (k = 0; k < nc; k++) if (keyWork(&cands[k].o) == ch) break;
      if (k == nc) {
        if (nc >= CAND_MAX) continue;
        memset(&cands[nc], 0, sizeof cands[nc]);
        cands[nc].o = r->o;
        memcpy(cands[nc].gen, r->genres, sizeof r->genres);
        cands[nc].nGen = r->nGen;
        // Rating is worth more than popularity, but a 9.0 with 12 votes is not a
        // 9.0: votes enter with logarithmic weight and a cap.
        cands[nc].q = r->o.rating / 10.0f +
                      (r->o.votes > 0 ? fminf(logf((float)r->o.votes + 1.0f), 9.0f) * 0.45f : 1.5f);
        nc++;
      }
      cands[k].of |= 1u << i;
    }

  // Bridges. For each pair, the three best stories that cross both.
  for (i = 0; i < n; i++)
    for (j = (n == 1 ? i : i + 1); j < n; j++) {
      char reason[64];
      int elo = eloOf(s, n, i, j, reason, sizeof reason);
      float forceElo = elo == MAP_ELO_THEME ? 4.0f : elo == MAP_ELO_PERSON ? 5.0f :
                       elo == MAP_ELO_GENRE ? 1.5f : elo == MAP_ELO_DECADE ? 0.5f : 0.0f;
      int best_ones[3] = { -1, -1, -1 };
      float ratings[3] = { -1e9f, -1e9f, -1e9f };
      for (k = 0; k < nc; k++) {
        unsigned bi = 1u << i, bj = 1u << j;
        float sc;
        int g;
        if (!(cands[k].of & (bi | bj))) continue;
        sc = cands[k].q + forceElo;
        if ((cands[k].of & bi) && (cands[k].of & bj) && i != j) sc += 12.0f;
        else sc += 4.0f;
        g = genCommon(&s[i], cands[k].gen, cands[k].nGen) +
            (i != j ? genCommon(&s[j], cands[k].gen, cands[k].nGen) : 0);
        sc += (float)(g > 3 ? 3 : g) * 1.5f;
        sc += popcount(cands[k].of) * 0.8f;
        { int p;
          for (p = 0; p < 3; p++) if (sc > ratings[p]) {
            int q;
            for (q = 2; q > p; q--) { ratings[q] = ratings[q - 1]; best_ones[q] = best_ones[q - 1]; }
            ratings[p] = sc; best_ones[p] = k; break;
          } }
      }
      for (k = 0; k < 3; k++) {
        if (best_ones[k] < 0 || nOps >= (int)(sizeof ops / sizeof ops[0])) continue;
        ops[nOps].a = i; ops[nOps].b = j; ops[nOps].c = best_ones[k];
        ops[nOps].score = ratings[k];
        ops[nOps].elo = ((cands[best_ones[k]].of & (1u << i)) &&
                         (cands[best_ones[k]].of & (1u << j)) && i != j && elo == MAP_ELO_NOTHING)
                        ? MAP_ELO_DOUBLE : elo;
        snprintf(ops[nOps].reason, sizeof ops[nOps].reason, "%s", reason);
        nOps++;
      }
    }
  // Ordena por forca (insercao: sao no maximo 84 opcoes).
  for (i = 1; i < nOps; i++) {
    Option t = ops[i];
    for (j = i; j > 0 && ops[j - 1].score < t.score; j--) ops[j] = ops[j - 1];
    ops[j] = t;
  }
  memset(useNo, 0, sizeof useNo);
  { int step;
    // First pass spreads (each seed in at most 2 bridges); the
    // second accepts repeats so the map is not left with a single bridge.
    for (step = 0; step < 2 && m->nBridges < MAP_BRIDGE_MAX; step++)
      for (i = 0; i < nOps && m->nBridges < MAP_BRIDGE_MAX; i++) {
        Option *o = &ops[i];
        int lim = step ? 4 : 2, q;
        if (cands[o->c].used) continue;
        if (useNo[o->a] >= lim || useNo[o->b] >= lim) continue;
        for (q = 0; q < m->nBridges; q++)
          if ((m->bridges[q].a == o->a && m->bridges[q].b == o->b)) break;
        if (q < m->nBridges && !step) continue;
        cands[o->c].used = 1;
        useNo[o->a]++; if (o->b != o->a) useNo[o->b]++;
        m->bridges[m->nBridges].a = o->a;
        m->bridges[m->nBridges].b = o->b;
        m->bridges[m->nBridges].work = cands[o->c].o;
        m->bridges[m->nBridges].elo = o->elo;
        m->bridges[m->nBridges].force = (int)o->score;
        snprintf(m->bridges[m->nBridges].reason, sizeof m->bridges[0].reason, "%s", o->reason);
        m->nBridges++;
      }
  }

  // Threads: people who appear in two or more seeds.
  { static struct { long id; int n, dir; unsigned mask; int si, gi; } g[64];
    int ng = 0;
    for (i = 0; i < n; i++)
      for (j = 0; j < s[i].nPeople; j++) {
        const MapPerson *p = &s[i].people[j];
        for (k = 0; k < ng; k++) if (g[k].id == p->id) break;
        if (k == ng) {
          if (ng >= 64) continue;
          g[ng].id = p->id; g[ng].n = 0; g[ng].dir = p->direction; g[ng].mask = 0;
          g[ng].si = i; g[ng].gi = j; ng++;
        }
        if (!(g[k].mask & (1u << i))) { g[k].mask |= 1u << i; g[k].n++; }
        if (p->direction) g[k].dir = 1;
      }
    while (m->nThreads < MAP_THREAD_MAX) {
      int best = -1;
      for (k = 0; k < ng; k++) {
        if (g[k].n < 2) continue;
        if (best < 0 || g[k].n > g[best].n ||
            (g[k].n == g[best].n && g[k].dir > g[best].dir)) best = k;
      }
      if (best < 0) break;
      { MapThread *f = &m->threads[m->nThreads];
        const MapPerson *p = &s[g[best].si].people[g[best].gi];
        f->id = p->id;
        snprintf(f->name_str, sizeof f->name_str, "%s", p->name_str);
        snprintf(f->photo, sizeof f->photo, "%s", p->photo);
        f->direction = g[best].dir;
        for (i = 0; i < n; i++) if (g[best].mask & (1u << i)) f->seeds[f->n++] = i;
        // The person's next work: from TMDB's credits when they arrived; otherwise
        // a catalog candidate that already cites the same name.
        for (k = 0; k < nCred && !f->hasNext; k++) {
          int q;
          if (cred[k].person != f->id) continue;
          for (q = 0; q < cred[k].n && !f->hasNext; q++) {
            long long ch = keyWork(&cred[k].works[q]);
            unsigned h = map_hash_title(cred[k].works[q].title_text);
            int v, watched = 0;
            for (v = 0; v < n; v++)
              if (keyWork(&s[v].work) == ch || map_hash_title(s[v].work.title_text) == h) watched = 1;
            for (v = 0; v < nWatched; v++) if (watched2[v] == h) watched = 1;
            for (v = 0; v < m->nBridges; v++) if (keyWork(&m->bridges[v].work) == ch) watched = 1;
            if (!watched) { f->next = cred[k].works[q]; f->hasNext = 1; }
          }
        }
        m->nThreads++; }
      g[best].n = 0;
    }
  }

  // Themes: words that return in more than one seed, then genres.
  { static struct { long id; char name_str[48]; int n; unsigned mask; } t[96];
    int nt = 0, phase;
    for (phase = 0; phase < 2; phase++) {
      nt = 0;
      for (i = 0; i < n; i++) {
        int total = phase ? s[i].nGen : s[i].nKw;
        for (j = 0; j < total; j++) {
          const MapTag *e = phase ? &s[i].gen[j] : &s[i].kw[j];
          const char *name_str = phase ? e->name_str : map_theme_name(e->name_str);
          if (!name_str) continue;
          for (k = 0; k < nt; k++) if (t[k].id == e->id) break;
          if (k == nt) {
            if (nt >= 96) continue;
            t[nt].id = e->id; t[nt].n = 0; t[nt].mask = 0;
            snprintf(t[nt].name_str, sizeof t[nt].name_str, "%s", name_str); nt++;
          }
          if (!(t[k].mask & (1u << i))) { t[k].mask |= 1u << i; t[k].n++; }
        }
      }
      while (m->nThemes < MAP_THEME_MAX) {
        int best = -1, dup;
        for (k = 0; k < nt; k++)
          if (t[k].n >= 2 && (best < 0 || t[k].n > t[best].n)) best = k;
        if (best < 0) break;
        for (dup = 0, j = 0; j < m->nThemes; j++)
          if (!strcmp(m->themes[j].name_str, t[best].name_str) || m->themes[j].mask == t[best].mask) dup = 1;
        if (!dup) {
          snprintf(m->themes[m->nThemes].name_str, sizeof m->themes[0].name_str, "%s", t[best].name_str);
          m->themes[m->nThemes].n = t[best].n;
          m->themes[m->nThemes].mask = t[best].mask;
          m->nThemes++;
        }
        t[best].n = 0;
      }
    }
  }

  // Luck: the rest of the candidates, by the same taste.
  { int chosen = 0;
    while (chosen < MAP_LUCK_MAX) {
      int best = -1;
      float bs = -1e9f;
      for (k = 0; k < nc; k++) {
        float sc;
        if (cands[k].used) continue;
        sc = cands[k].q + popcount(cands[k].of) * 2.5f;
        if (sc > bs) { bs = sc; best = k; }
      }
      if (best < 0) break;
      cands[best].used = 1;
      m->luck[chosen++] = cands[best].o;
    }
    m->nLuck = chosen; }

  m->yearMin = 9999; m->yearMax = 0;
  for (i = 0; i < n; i++) if (s[i].work.year) {
    if (s[i].work.year < m->yearMin) m->yearMin = s[i].work.year;
    if (s[i].work.year > m->yearMax) m->yearMax = s[i].work.year;
  }
  for (i = 0; i < m->nBridges; i++) if (m->bridges[i].work.year) {
    if (m->bridges[i].work.year < m->yearMin) m->yearMin = m->bridges[i].work.year;
    if (m->bridges[i].work.year > m->yearMax) m->yearMax = m->bridges[i].work.year;
  }
  if (m->yearMax == 0) m->yearMin = 0;
}

#ifndef NV_MAP_PURE
// ---------------------------------------------------------------------------
// 3. ESTADO

#define CACHE_NAME   "explorar-mapa.txt"
#define CACHE_MAX    16
#define CACHE_DAYS   7
#define WATCHED_MAX   96

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// map_cross uses static vectors (they fit in WebAssembly's main thread,
// which has a short stack); this lock guarantees one crossing at a time.
static pthread_mutex_t lockLayout = PTHREAD_MUTEX_INITIALIZER;
static Map published;
static unsigned revisionPub = 1;
static int threadLive;
static unsigned signatureDone;   // seeds of the last crossing via TMDB

// Thread input: copy of the seeds, made on the main thread.
static MapSeed noWork[MAP_NO_MAX];
static int nNoWork;
static unsigned watchedWork[WATCHED_MAX];
static int nWatchedWork;
static char keyTmdb[96];
static char langTmdb[12];

static void publish(const MapSeed *s, int n, const MapCredits *cred, int nCred,
                     const unsigned *watched2, int nWatched, int loading) {
  static Map new_one;          // assembled outside the lock: drawing only waits for the copy
  static MapSeed vis[MAP_NO_MAX];
  int i, k = 0;
  pthread_mutex_lock(&lockLayout);
  // A seed that only has the id (TMDB has not answered yet) does not become a star
  // without a name: it stays out of this portrait and enters the next one.
  for (i = 0; i < n && k < MAP_NO_MAX; i++) if (s[i].work.title_text[0]) vis[k++] = s[i];
  new_one.revision = 0;
  map_cross(vis, k, cred, nCred, watched2, nWatched, &new_one);
  new_one.loading = loading;
  pthread_mutex_lock(&lock);
  new_one.revision = ++revisionPub;
  published = new_one;
  pthread_mutex_unlock(&lock);
  pthread_mutex_unlock(&lockLayout);
}

int map_copy(Map *dst, unsigned *revision) {
  int copied = 0;
  if (!dst || !revision) return 0;
  pthread_mutex_lock(&lock);
  if (published.revision != *revision) {
    *dst = published;
    *revision = published.revision;
    copied = 1;
  }
  pthread_mutex_unlock(&lock);
  return copied;
}

void map_publish_test(const MapSeed *s, int n, const MapCredits *c, int nc) {
  publish(s, n, c, nc, NULL, 0, 0);
}

void map_forget(void) {
  pthread_mutex_lock(&lock);
  memset(&published, 0, sizeof published);
  published.revision = ++revisionPub;
  signatureDone = 0;
  pthread_mutex_unlock(&lock);
  data_erase(CACHE_NAME);
}

// --- seeds from what the app already has -----------------------------------

static int yearOfMeta(const char *meta) {
  const char *p = meta;
  if (!p) return 0;
  while (*p) {
    if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) &&
        isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) {
      int a = atoi(p);
      if (a > 1870 && a < 2100) return a;
    }
    p++;
  }
  return 0;
}

static long hashName(const char *s) { return -(long)(map_hash_title(s) & 0x3fffffff) - 1; }

// "Filme  ·  Ação  ·  Drama": the first piece is the type, the rest are genres.
static void genresLocal(const char *g, MapSeed *s) {
  char buf[160], *p, *tok;
  int first = 1;
  snprintf(buf, sizeof buf, "%s", g ? g : "");
  p = buf;
  s->nGen = 0;
  while (p && *p && s->nGen < MAP_GEN_MAX) {
    char *sep = strstr(p, "\xc2\xb7");
    if (sep) *sep = 0;
    tok = p;
    while (*tok == ' ') tok++;
    { size_t k = strlen(tok); while (k && tok[k - 1] == ' ') tok[--k] = 0; }
    if (tok[0] && !first) {
      s->gen[s->nGen].id = hashName(tok);
      snprintf(s->gen[s->nGen].name_str, sizeof s->gen[0].name_str, "%s", tok);
      s->nGen++;
    }
    first = 0;
    p = sep ? sep + 2 : NULL;
  }
}

static void workOfItem(const CatItem *ci, int idx_, MapWork *o) {
  memset(o, 0, sizeof *o);
  snprintf(o->imdb, sizeof o->imdb, "%s", !strncmp(ci->imdb, "tt", 2) ? ci->imdb : "");
  if (!strncmp(ci->imdb, "tmdb:", 5)) o->tmdb = atol(ci->imdb + 5);
  snprintf(o->kind, sizeof o->kind, "%s", !strcmp(ci->kind, "series") ? "series" : "movie");
  copyClears(o->title_text, sizeof o->title_text, ci->title_text);
  snprintf(o->poster, sizeof o->poster, "%s", ci->poster[0] ? ci->poster : ci->backdrop);
  snprintf(o->bg, sizeof o->bg, "%s", ci->backdrop);
  copyClears(o->synopsis, sizeof o->synopsis, ci->synopsis);
  o->year = yearOfMeta(ci->meta);
  o->rating = ci->rating;
  o->catIndex = idx_;
}

static void seedOfItem(const CatItem *ci, int idx_, int origin, MapSeed *s) {
  int i;
  memset(s, 0, sizeof *s);
  workOfItem(ci, idx_, &s->work);
  s->origin = origin;
  genresLocal(ci->genre_name, s);
  if (ci->direction[0]) {
    char buf[128], *p, *q;
    snprintf(buf, sizeof buf, "%s", ci->direction);
    for (p = buf; p && *p; p = q) {
      q = strchr(p, ',');
      if (q) *q++ = 0;
      while (*p == ' ') p++;
      if (*p) addPerson(s, hashName(p), p, NULL, 1);
    }
  }
  for (i = 0; i < ci->nCast && i < 6; i++)
    addPerson(s, ci->cast[i].tmdb > 0 ? ci->cast[i].tmdb : hashName(ci->cast[i].name_str),
              ci->cast[i].name_str, NULL, 0);
  // elenco[].foto is already a ready URL; addPerson expects a TMDB path.
  for (i = 0; i < s->nPeople; i++) {
    int k;
    for (k = 0; k < ci->nCast; k++)
      if (!strcmp(ci->cast[k].name_str, s->people[i].name_str))
        snprintf(s->people[i].photo, sizeof s->people[i].photo, "%s", ci->cast[k].photo);
  }
}

static int itemByImdb(const char *imdb) {
  int i, n = cat_n();
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < n; i++) {
    const CatItem *ci = cat_item(i);
    if (ci && !strcmp(ci->imdb, imdb)) return i;
  }
  return -1;
}

static int alreadyHas(const MapSeed *s, int n, const char *imdb, const char *title_text) {
  int i;
  unsigned h = map_hash_title(title_text);
  for (i = 0; i < n; i++) {
    if (imdb && imdb[0] && !strcmp(s[i].work.imdb, imdb)) return 1;
    if (title_text && title_text[0] && map_hash_title(s[i].work.title_text) == h) return 1;
  }
  return 0;
}

static int punctuationItem(const CatItem *ci) {
  int p = 0;
  if (!ci->poster[0]) return -1;
  p += ci->rating;
  if (ci->synopsis[0]) p += 10;
  if (ci->genre_name[0]) p += 10;
  return p;
}

static int collect(MapSeed *s, int max, unsigned *watched2, int *nWatched,
                   int withTmdb) {
  static ProgLog regs[PROG_MAX];
  int n = 0, i, total, nr;
  total = cat_n();
  *nWatched = 0;

  // 1) what the person watched last, in the order of local progress
  nr = prog_read(regs, PROG_MAX);
  for (i = 0; i < nr && n < max; i++) {
    const char *id = regs[i].contentId;
    int idx, origin;
    if (strncmp(id, "tt", 2) && strncmp(id, "tmdb:", 5)) continue;
    if (alreadyHas(s, n, id, NULL)) continue;
    origin = (regs[i].durSec > 0 && regs[i].posSec / regs[i].durSec >= 0.9)
             ? MAP_ORIGIN_WATCHED : MAP_ORIGIN_PROGRESS;
    idx = itemByImdb(id);
    if (idx >= 0) {
      const CatItem *ci = cat_item(idx);
      if (!ci || alreadyHas(s, n, NULL, ci->title_text)) continue;
      seedOfItem(ci, idx, origin, &s[n++]);
    } else if (withTmdb && !strncmp(id, "tt", 2)) {
      // Outside the catalog: only the id. The TMDB thread resolves title and art; without
      // it there is nothing to draw and the seed does not even enter (withTmdb = 0).
      memset(&s[n], 0, sizeof s[n]);
      snprintf(s[n].work.imdb, sizeof s[n].work.imdb, "%s", id);
      snprintf(s[n].work.kind, sizeof s[n].work.kind, "%s",
               !strcmp(regs[i].kind, "series") ? "series" : "movie");
      s[n].work.catIndex = -1;
      s[n].origin = origin;
      n++;
    }
  }
  // 2) catalog: what has progress or is on the list
  for (i = 0; i < total && n < max; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->title_text[0] || !(ci->progress > 0 || ci->inList)) continue;
    if (alreadyHas(s, n, ci->imdb, ci->title_text)) continue;
    seedOfItem(ci, i, ci->progress >= 90 ? MAP_ORIGIN_WATCHED :
                  ci->progress > 0 ? MAP_ORIGIN_PROGRESS : MAP_ORIGIN_LIST, &s[n++]);
  }
  // 3) salvos locais
  for (i = 0; i < saved_n() && n < max; i++) {
    const SavedItem *sv = saved_item(i);
    int idx;
    if (!sv || alreadyHas(s, n, sv->id, sv->title_text)) continue;
    idx = itemByImdb(sv->id);
    if (idx >= 0) { seedOfItem(cat_item(idx), idx, MAP_ORIGIN_LIST, &s[n++]); continue; }
    memset(&s[n], 0, sizeof s[n]);
    snprintf(s[n].work.imdb, sizeof s[n].work.imdb, "%s", sv->id);
    snprintf(s[n].work.kind, sizeof s[n].work.kind, "%s", sv->kind);
    copyClears(s[n].work.title_text, sizeof s[n].work.title_text, sv->title_text);
    snprintf(s[n].work.poster, sizeof s[n].work.poster, "%s", sv->poster);
    s[n].work.year = yearOfMeta(sv->meta);
    s[n].work.rating = sv->rating;
    s[n].work.catIndex = -1;
    s[n].origin = MAP_ORIGIN_LIST;
    n++;
  }
  // 4) not enough history: the strongest the catalog has
  while (n < 4 && n < max) {
    int best = -1, mp = -1;
    for (i = 0; i < total; i++) {
      const CatItem *ci = cat_item(i);
      int p;
      if (!ci || !ci->title_text[0] || alreadyHas(s, n, ci->imdb, ci->title_text)) continue;
      p = punctuationItem(ci);
      if (p > mp) { mp = p; best = i; }
    }
    if (best < 0) break;
    seedOfItem(cat_item(best), best, MAP_ORIGIN_HIGH, &s[n++]);
  }
  // What the person already started never comes back as a suggestion.
  for (i = 0; i < total && *nWatched < WATCHED_MAX; i++) {
    const CatItem *ci = cat_item(i);
    if (ci && ci->progress > 0) watched2[(*nWatched)++] = map_hash_title(ci->title_text);
  }
  return n;
}

// Local fallback: each seed "recommends" what the catalog has with the same
// genres. It is the same crossing, only with the catalog in TMDB's role.
static void recommendOfCatalog(MapSeed *s, int n) {
  int i, k, total = cat_n();
  for (i = 0; i < n; i++) {
    s[i].nRec = 0;
    for (k = 0; k < total && s[i].nRec < MAP_REC_MAX; k++) {
      const CatItem *ci = cat_item(k);
      static MapSeed tmp;
      int g, h, common = 0;
      if (!ci || !ci->title_text[0] || !ci->poster[0] || ci->progress > 0) continue;
      if (alreadyHas(s, n, ci->imdb, ci->title_text)) continue;
      genresLocal(ci->genre_name, &tmp);
      for (g = 0; g < tmp.nGen; g++)
        for (h = 0; h < s[i].nGen; h++) if (tmp.gen[g].id == s[i].gen[h].id) common++;
      if (!common) continue;
      workOfItem(ci, k, &s[i].rec[s[i].nRec].o);
      s[i].rec[s[i].nRec].nGen = tmp.nGen;
      for (g = 0; g < tmp.nGen; g++) s[i].rec[s[i].nRec].genres[g] = tmp.gen[g].id;
      s[i].nRec++;
    }
  }
}

static unsigned signature(const MapSeed *s, int n) {
  unsigned h = 2166136261u;
  int i;
  for (i = 0; i < n; i++) {
    h ^= map_hash_title(s[i].work.imdb[0] ? s[i].work.imdb : s[i].work.title_text);
    h *= 16777619u;
  }
  return h ? h : 1;
}

// --- disk cache ---------------------------------------------------------------
//
// One line per fact, fields separated by TAB (the texts already arrive without TAB thanks to
// copyClears). S opens a seed; G/K/P/R belong to the last S; C holds a
// person credit. Text and not binary because data_write_light is text-based and
// because it survives any struct change.

typedef struct { MapSeed *s; int n; MapCredits *c; int nc; } Cache;

static char *field(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else *p = NULL;
  return ini;
}

static void readWorkFields(char **p, MapWork *o) {
  o->tmdb = atol(field(p));
  snprintf(o->kind, sizeof o->kind, "%s", field(p));
  o->year = atoi(field(p));
  o->rating = atoi(field(p));
  o->votes = atoi(field(p));
  snprintf(o->title_text, sizeof o->title_text, "%s", field(p));
  snprintf(o->poster, sizeof o->poster, "%s", field(p));
  snprintf(o->bg, sizeof o->bg, "%s", field(p));
  snprintf(o->synopsis, sizeof o->synopsis, "%s", field(p));
  o->catIndex = -1;
}

static void cacheRead(Cache *c) {
  char *txt = data_read(CACHE_NAME), *line, *next;
  MapSeed *current = NULL;
  MapCredits *cr = NULL;
  c->n = c->nc = 0;
  if (!txt) return;
  if (strncmp(txt, "NVMAPA 1\n", 9)) { free(txt); return; }
  for (line = txt + 9; line && *line; line = next) {
    char *p;
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    p = line + 2;
    if (line[1] != '\t') continue;
    if (line[0] == 'S' && c->n < CACHE_MAX) {
      current = &c->s[c->n++];
      memset(current, 0, sizeof *current);
      snprintf(current->work.imdb, sizeof current->work.imdb, "%s", field(&p));
      current->when = atoll(field(&p));
      readWorkFields(&p, &current->work);
    } else if (line[0] == 'G' && current && current->nGen < MAP_GEN_MAX) {
      current->gen[current->nGen].id = atol(field(&p));
      snprintf(current->gen[current->nGen].name_str, sizeof current->gen[0].name_str, "%s", field(&p));
      current->nGen++;
    } else if (line[0] == 'K' && current && current->nKw < MAP_KW_MAX) {
      current->kw[current->nKw].id = atol(field(&p));
      snprintf(current->kw[current->nKw].name_str, sizeof current->kw[0].name_str, "%s", field(&p));
      current->nKw++;
    } else if (line[0] == 'P' && current && current->nPeople < MAP_PEOPLE_MAX) {
      MapPerson *g = &current->people[current->nPeople++];
      g->id = atol(field(&p));
      g->direction = atoi(field(&p));
      snprintf(g->name_str, sizeof g->name_str, "%s", field(&p));
      snprintf(g->photo, sizeof g->photo, "%s", field(&p));
    } else if (line[0] == 'R' && current && current->nRec < MAP_REC_MAX) {
      MapRec *r = &current->rec[current->nRec++];
      char *gs;
      memset(r, 0, sizeof *r);
      gs = field(&p);
      while (*gs && r->nGen < MAP_GEN_MAX) {
        r->genres[r->nGen++] = atol(gs);
        while (*gs && *gs != ',') gs++;
        if (*gs == ',') gs++;
      }
      readWorkFields(&p, &r->o);
    } else if (line[0] == 'C') {
      long pid = atol(field(&p));
      if (!cr || cr->person != pid) {
        if (c->nc >= CACHE_MAX) continue;
        cr = &c->c[c->nc++];
        memset(cr, 0, sizeof *cr);
        cr->person = pid;
      }
      if (cr->n < MAP_CRED_MAX) readWorkFields(&p, &cr->works[cr->n++]);
    }
  }
  free(txt);
}

static size_t writeWork(char *b, size_t n, const MapWork *o) {
  return (size_t)snprintf(b, n, "%ld\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%s\n",
                          o->tmdb, o->kind, o->year, o->rating, o->votes,
                          o->title_text, o->poster, o->bg, o->synopsis);
}

static void cacheWrite(const Cache *c) {
  size_t cap = 64 * 1024 + (size_t)c->n * 24 * 1024, k = 0;
  char *b = malloc(cap);
  int i, j;
  if (!b) return;
  k += (size_t)snprintf(b + k, cap - k, "NVMAPA 1\n");
#define SPACE (k + 2048 < cap)
  for (i = 0; i < c->n && SPACE; i++) {
    const MapSeed *s = &c->s[i];
    if (!s->when) continue;
    k += (size_t)snprintf(b + k, cap - k, "S\t%s\t%lld\t", s->work.imdb, s->when);
    k += writeWork(b + k, cap - k, &s->work);
    for (j = 0; j < s->nGen && SPACE; j++)
      k += (size_t)snprintf(b + k, cap - k, "G\t%ld\t%s\n", s->gen[j].id, s->gen[j].name_str);
    for (j = 0; j < s->nKw && SPACE; j++)
      k += (size_t)snprintf(b + k, cap - k, "K\t%ld\t%s\n", s->kw[j].id, s->kw[j].name_str);
    for (j = 0; j < s->nPeople && SPACE; j++)
      k += (size_t)snprintf(b + k, cap - k, "P\t%ld\t%d\t%s\t%s\n", s->people[j].id,
                            s->people[j].direction, s->people[j].name_str, s->people[j].photo);
    for (j = 0; j < s->nRec && SPACE; j++) {
      int g;
      k += (size_t)snprintf(b + k, cap - k, "R\t");
      for (g = 0; g < s->rec[j].nGen; g++)
        k += (size_t)snprintf(b + k, cap - k, "%s%ld", g ? "," : "", s->rec[j].genres[g]);
      k += (size_t)snprintf(b + k, cap - k, "\t");
      k += writeWork(b + k, cap - k, &s->rec[j].o);
    }
  }
  for (i = 0; i < c->nc && SPACE; i++)
    for (j = 0; j < c->c[i].n && SPACE; j++) {
      k += (size_t)snprintf(b + k, cap - k, "C\t%ld\t", c->c[i].person);
      k += writeWork(b + k, cap - k, &c->c[i].works[j]);
    }
#undef SPACE
  data_write_light(CACHE_NAME, b);
  free(b);
}

// --- o fio ---------------------------------------------------------------------

static long resolveTmdb(const char *imdb, char *kind, size_t nKind) {
  char url[400], *body_text;
  long id = 0;
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id&language=%s",
           imdb, keyTmdb, langTmdb);
  body_text = net_download(url, 15);
  if (!body_text) return 0;
  { const char *p = js_array(body_text, NULL, "movie_results");
    if (p && *p == '{') { id = (long)js_num(p, js_end(p), "id", 0.0); snprintf(kind, nKind, "movie"); } }
  if (!id) {
    const char *p = js_array(body_text, NULL, "tv_results");
    if (p && *p == '{') { id = (long)js_num(p, js_end(p), "id", 0.0); snprintf(kind, nKind, "series"); }
  }
  free(body_text);
  return id;
}

static int readOfTmdb(MapSeed *s) {
  char url[500], *body_text;
  int series2, ok;
  if (!s->work.tmdb && s->work.imdb[0]) {
    char kind[8] = "";
    s->work.tmdb = resolveTmdb(s->work.imdb, kind, sizeof kind);
    if (kind[0]) snprintf(s->work.kind, sizeof s->work.kind, "%s", kind);
  }
  if (!s->work.tmdb) return 0;
  series2 = !strcmp(s->work.kind, "series");
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/%s/%ld?api_key=%s&language=%s"
           "&append_to_response=keywords,credits,recommendations",
           series2 ? "tv" : "movie", s->work.tmdb, keyTmdb, langTmdb);
  body_text = net_download(url, 20);
  if (!body_text) return 0;
  {
    // The read replaces the local data (genres with TMDB id, people
    // with real id). The catalog's title and poster stay if TMDB does not have them.
    static MapSeed was_read;   // 18 KB: off the thread's stack
    was_read = *s;
    was_read.nGen = was_read.nKw = was_read.nPeople = was_read.nRec = 0;
    ok = map_read_detail(body_text, series2, &was_read);
    if (ok) { was_read.when = (long long)time(NULL); *s = was_read; }
  }
  free(body_text);
  return ok;
}

static int readCredits(long person, int direction, MapCredits *c) {
  char url[400], *body_text;
  int n;
  if (person <= 0) return 0;
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/person/%ld/combined_credits?api_key=%s&language=%s",
           person, keyTmdb, langTmdb);
  body_text = net_download(url, 20);
  if (!body_text) return 0;
  n = map_read_credits(body_text, direction, c);
  c->person = person;
  free(body_text);
  return n;
}

static void *work(void *arg) {
  static MapSeed no[MAP_NO_MAX];
  static unsigned watched2[WATCHED_MAX];
  static MapCredits cred[MAP_THREAD_MAX];
  Cache cache;
  int n, nv, i, k, nCred = 0;
  long long now = (long long)time(NULL);
  (void)arg;

  pthread_mutex_lock(&lock);
  n = nNoWork; nv = nWatchedWork;
  memcpy(no, noWork, sizeof no);
  memcpy(watched2, watchedWork, sizeof watched2);
  pthread_mutex_unlock(&lock);

  cache.s = calloc(CACHE_MAX, sizeof *cache.s);
  cache.c = calloc(CACHE_MAX, sizeof *cache.c);
  if (!cache.s || !cache.c) {
    free(cache.s); free(cache.c);
    pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    return NULL;
  }
  cacheRead(&cache);

  for (i = 0; i < n; i++) {
    int found = 0;
    for (k = 0; k < cache.n; k++) {
      MapSeed *c = &cache.s[k];
      if (!c->when || now - c->when > CACHE_DAYS * 86400LL) continue;
      if ((no[i].work.imdb[0] && !strcmp(c->work.imdb, no[i].work.imdb)) ||
          (no[i].work.tmdb && c->work.tmdb == no[i].work.tmdb)) {
        int origin = no[i].origin, idx = no[i].work.catIndex;
        MapWork local = no[i].work;
        no[i] = *c;
        no[i].origin = origin;
        no[i].work.catIndex = idx;
        if (local.imdb[0]) snprintf(no[i].work.imdb, sizeof no[i].work.imdb, "%s", local.imdb);
        if (!no[i].work.poster[0]) snprintf(no[i].work.poster, sizeof no[i].work.poster, "%s", local.poster);
        found = 1;
        break;
      }
    }
    if (!found) {
      readOfTmdb(&no[i]);
      // The map grows as data arrives: every two seeds the drawing gains
      // new stars instead of waiting for all eight.
      if (i % 2 == 1) publish(no, n, NULL, 0, watched2, nv, 1);
    }
  }
  // Seeds that not even TMDB resolved (no title) are dropped.
  for (i = k = 0; i < n; i++) if (no[i].work.title_text[0]) no[k++] = no[i];
  n = k;

  // Threads: the credits of the people who cross the map.
  { static Map proof;
    proof.revision = 0;
    pthread_mutex_lock(&lockLayout);
    map_cross(no, n, NULL, 0, watched2, nv, &proof);
    pthread_mutex_unlock(&lockLayout);
    for (i = 0; i < proof.nThreads && nCred < MAP_THREAD_MAX; i++) {
      long pid = proof.threads[i].id;
      int found = 0;
      if (pid <= 0) continue;
      for (k = 0; k < cache.nc; k++)
        if (cache.c[k].person == pid && cache.c[k].n > 0) { cred[nCred++] = cache.c[k]; found = 1; break; }
      if (!found && readCredits(pid, proof.threads[i].direction, &cred[nCred])) nCred++;
    } }

  publish(no, n, cred, nCred, watched2, nv, 0);

  // Rewrites: today's seeds first, then what the cache already had and
  // is still valid (a seed that dropped out today may come back tomorrow).
  { Cache new_one;
    new_one.s = calloc(CACHE_MAX, sizeof *new_one.s);
    new_one.c = calloc(CACHE_MAX, sizeof *new_one.c);
    if (new_one.s && new_one.c) {
      new_one.n = new_one.nc = 0;
      for (i = 0; i < n && new_one.n < CACHE_MAX; i++) if (no[i].when) new_one.s[new_one.n++] = no[i];
      for (k = 0; k < cache.n && new_one.n < CACHE_MAX; k++) {
        if (now - cache.s[k].when > CACHE_DAYS * 86400LL) continue;
        for (i = 0; i < new_one.n; i++) if (new_one.s[i].work.tmdb == cache.s[k].work.tmdb) break;
        if (i == new_one.n) new_one.s[new_one.n++] = cache.s[k];
      }
      for (i = 0; i < nCred && new_one.nc < CACHE_MAX; i++) new_one.c[new_one.nc++] = cred[i];
      for (k = 0; k < cache.nc && new_one.nc < CACHE_MAX; k++) {
        for (i = 0; i < new_one.nc; i++) if (new_one.c[i].person == cache.c[k].person) break;
        if (i == new_one.nc) new_one.c[new_one.nc++] = cache.c[k];
      }
      cacheWrite(&new_one);
    }
    free(new_one.s); free(new_one.c); }

  free(cache.s); free(cache.c);
  printf("[map] %d seeds crossed, %d credits\n", n, nCred); fflush(stdout);
  pthread_mutex_lock(&lock);
  threadLive = 0;
  pthread_mutex_unlock(&lock);
  return NULL;
}

void map_request(void) {
  static MapSeed no[MAP_NO_MAX];
  static unsigned watched2[WATCHED_MAX];
  const char *key2 = desc_key_tmdb();
  int n, nv, withTmdb;
  unsigned ass;
  if (!key2 || !key2[0]) key2 = desc_key_tmdb_fallback();
  withTmdb = key2 && key2[0];

  n = collect(no, MAP_NO_MAX, watched2, &nv, withTmdb);
  ass = signature(no, n);

  pthread_mutex_lock(&lock);
  if (threadLive || (withTmdb && ass == signatureDone && published.state == MAP_CROSSED)) {
    // Already crossed for these seeds (or crossing): nothing to redo.
    pthread_mutex_unlock(&lock);
    return;
  }
  pthread_mutex_unlock(&lock);

  // Immediate local portrait. With TMDB, seeds without a title (id only) stay
  // out of it: they appear when the thread resolves.
  { static MapSeed vis[MAP_NO_MAX];
    int i, k = 0;
    for (i = 0; i < n; i++) if (no[i].work.title_text[0]) vis[k++] = no[i];
    recommendOfCatalog(vis, k);
    publish(vis, k, NULL, 0, watched2, nv, withTmdb && n > 0); }

  if (!withTmdb || n == 0) return;
  pthread_mutex_lock(&lock);
  memcpy(noWork, no, sizeof noWork);
  nNoWork = n;
  memcpy(watchedWork, watched2, sizeof watchedWork);
  nWatchedWork = nv;
  snprintf(keyTmdb, sizeof keyTmdb, "%s", key2);
  snprintf(langTmdb, sizeof langTmdb, "%s", desc_tmdb_lang());
  signatureDone = ass;
  threadLive = 1;
  pthread_mutex_unlock(&lock);
  { pthread_t thread;
    pthread_attr_t at;
    pthread_attr_init(&at);
    // Explicit stack: WebAssembly's default is small. The thread's big vectors
    // are static; the stack only carries the parser and the URLs.
    pthread_attr_setstacksize(&at, 256 * 1024);
    if (pthread_create(&thread, &at, work, NULL) != 0) {
      // Without the thread, the local portrait stays — but without the eternal "cruzando" ("crossing").
      pthread_mutex_lock(&lock);
      threadLive = 0; signatureDone = 0;
      published.loading = 0; published.revision = ++revisionPub;
      pthread_mutex_unlock(&lock);
    } else pthread_detach(thread);
    pthread_attr_destroy(&at); }
}
#endif
