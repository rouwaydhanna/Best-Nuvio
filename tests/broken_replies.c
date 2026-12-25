// REPLIES THAT ARRIVE BROKEN. An add-on, Trakt, TMDB or the account may answer
// with half a document, with another document, with an error page, or with a text
// a hundred times longer than anybody expected. Whatever comes, the app may show
// nothing, but it must not read or write one byte outside of what it was given.
//
// Every reader of replies gets every sample in tests/fixtures/replies (its own and
// the others'), and each of them:
//   cut      after every byte, in a block of exactly that size
//   long     with every text stretched to thousands of characters
//   strange  with every number absurd, every value null, every quote escaped
// Compiled with AddressSanitizer and UBSan, which are what notices.
//
//   bash tests/broken_replies.sh          (a new sample: just add the file)
#include "account_lib.h"
#include "addons.h"
#include "arrival.h"
#include "art_fallback.h"
#include "art_sources.h"
#include "collections.h"
#include "data.h"
#include "discovery.h"
#include "guests.h"
#include "history.h"
#include "home_release.h"
#include "intro.h"
#include "js.h"
#include "lists.h"
#include "map.h"
#include "net.h"
#include "person.h"
#include "known_from.h"
#include "settings.h"
#include "showcase.h"
#include "simkl.h"
#include "streams.h"
#include "subtitle.h"
#include "watched_ep.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define N(v) (int)(sizeof(v) / sizeof *(v))
static CatItem items[24];
static CatEp eps[24];

static void rManifest(const char *b) { addons_manifest_read(0, b); }
static void rStreams(const char *b) { Stream *v = NULL; stream_extract(b, "Demo", &v); free(v); }
static void rLibrary(const char *b) { account_lib_read_library(b); }
static void rWatched(const char *b) { account_lib_read_watched(b); }
static void rCollections(const char *b) { col_set_json(b); }
static void rHistory(const char *b) { static HistItem v[8]; int raw; history_read(b, v, N(v), &raw); }
static void rProgress(const char *b) { watched_ep_read_progress("tt0903747", b); }
static void rLists(const char *b) { lst_read_trakt(b, 0); lst_read_trakt(b, 1); }
static void rSimkl(const char *b) {
  static long long ids[24];
  simkl_read_playback(b, items, ids, N(items)); simkl_read_watching(b, items, N(items));
  simkl_read_plantowatch(b, 0, items, N(items)); simkl_read_plantowatch(b, 1, items, N(items));
  lst_read_simkl_items(b, 0, items, N(items)); lst_read_simkl_items(b, 1, items, N(items));
}
static void rMap(const char *b) {
  static MapSeed s; static MapCredits c;
  map_read_detail(b, 0, &s); map_read_detail(b, 1, &s); map_read_credits(b, 0, &c); map_read_credits(b, 1, &c);
}
static void rGuests(const char *b) { static Guest v[GUESTS_MAX]; guests_read(b, v, GUESTS_MAX); }
static void rIntro(const char *b) { IntroSpan v[4]; intro_extract(b, v, N(v)); }
static void rArrival(const char *b) { char d[16], p[24]; int flat; arrival_read_tmdb(b, "US", d, sizeof d, &flat, p, sizeof p); }
static void rHome(const char *b) { int minutes; home_release_read(b, "2026-12-25", &minutes); }
static void rArt(const char *b) {
  char u[120], o[120];
  af_tmdb_bgs(b, "/x.jpg", u, sizeof u, o, sizeof o); af_kitsu_cover(b, 2013, 1, u, sizeof u); af_anilist_banner(b, 2013, u, sizeof u);
}
static void rSeason(const char *b) {
  memset(eps, 0, sizeof eps);
  for (int i = 0; i < N(eps); i++) { eps[i].season = 1; eps[i].episode2 = i + 1; }
  desc_tmdb_enrich_season(b, eps, N(eps), 1, 1, 1); desc_addon_enrich_episodes(b, eps, N(eps)); desc_meta_has_seasons(b);
}
static void rDetails(const char *b) { static ShowcaseDetails d; showcase_details_read(b, 0, "US", &d); showcase_details_read(b, 1, "BR", &d); }
static void rStills(const char *b) { art_fallback_episodes("tt0903747", b); }
static void rPhotos(const char *b) {
  memset(items, 0, sizeof *items); items->nCast = 1; snprintf(items->cast[0].name_str, sizeof items->cast[0].name_str, "Matthew McConaughey");
  desc_match_photos_by_name(items, b);
}
static void rPerson(const char *b) { person_set_json(31547, "Julie Bowen", b); }
static void rCredit(const char *b) { KnownPlace v[8]; known_places_read(b, v, N(v)); }
static void rSettings(const char *b) { settings_apply_blob(b); }
static void rSubtitles(const char *b) {
  SubtitleCue *v = NULL; subtitle_extract(b, &v); free(v);
  v = NULL; subtitle_extract_srt(b, &v); free(v);
  v = NULL; subtitle_extract_ass(b, &v); free(v);
}
// js.c by itself, asking for a key of every kind that the samples have.
static void rJs(const char *b) {
  static const char *keys[] = { "id", "name", "title", "ids", "streams", "videos", "season", "value", "error", "x" };
  char d[40]; const char *e = b + strlen(b);
  for (int i = 0; i < N(keys); i++) {
    js_text(b, NULL, keys[i], d, sizeof d); js_text(b, e, keys[i], d, sizeof d); js_text_lines(b, e, keys[i], d, sizeof d);
    js_num(b, e, keys[i], 0); js_raw(b, e, keys[i], d, sizeof d); js_text_root(b, keys[i], d, sizeof d); js_text_root_em(b, e, keys[i], d, sizeof d);
    for (const char *p = js_array(b, e, keys[i]); p; p = js_next(js_end(p))) js_text(p, js_end(p), "id", d, sizeof d);
  }
  for (const char *p = js_root_array(b); p; p = js_next(js_end(p))) js_text(p, js_end(p), "id", d, sizeof d);
}

#define R(f, own) { #f, f, own }
static const struct { const char *name_str; void (*read)(const char *); const char *own; } readers[] = {
  R(rJs, "meta streams tmdb_title collections"), R(rManifest, "manifest"), R(rStreams, "streams"), R(rLibrary, "library"),
  R(rWatched, "watched"), R(rCollections, "collections account_collections"), R(rHistory, "trakt_history"),
  R(rProgress, "trakt_progress"), R(rLists, "trakt_lists"), R(rSimkl, "simkl_playback simkl_lists"), R(rMap, "tmdb_title tmdb_person"),
  R(rGuests, "tmdb_season tmdb_title"), R(rIntro, "skip_times"), R(rArrival, "tmdb_title"), R(rHome, "tmdb_title"), R(rArt, "tmdb_title anime_art"),
  R(rSeason, "tmdb_season meta"), R(rStills, "meta tmdb_season"), R(rPhotos, "tmdb_title"),
  R(rDetails, "tmdb_title"), R(rPerson, "tmdb_person"), R(rCredit, "tmdb_credit"), R(rSettings, "settings"), R(rSubtitles, "sample.srt sample.ass sample.vtt"),
};

static long calls;
// A block of exactly this size: one byte past the end is somebody else's.
static void give(int r, const char *b, size_t n) {
  char *own = malloc(n + 1);
  memcpy(own, b, n); own[n] = 0;
  readers[r].read(own); calls++;
  free(own);
}

// The same document with its texts, numbers or values replaced.
enum { LONG_TEXT, HUGE_NUMBERS, MINUS, NULLS, ESCAPES, NESTED, KINDS };
static char *changed(const char *b, int kind, size_t *n) {
  size_t cap = strlen(b) * 40 + 400000, k = 0; char *o = malloc(cap); int value = 0;
  for (const char *p = b; *p && k + 9000 < cap;) {
    if (*p == '"') {
      const char *q = p + 1;
      while (*q && *q != '"') q += *q == '\\' && q[1] ? 2 : 1;
      if (*q) q++;
      int isValue = value && *q != ':';
      if (isValue && kind == NULLS) k += (size_t)sprintf(o + k, "null");
      else if (isValue && kind == NESTED) k += (size_t)sprintf(o + k, "[[{\"id\":[]}],{}]");
      else if (isValue && kind == ESCAPES) k += (size_t)sprintf(o + k, "\"\\u00e9\\ud83d\\\\\\\"\\ud83d\\ude00\\u12\\n\"");
      else {
        memcpy(o + k, p, (size_t)(q - p)); k += (size_t)(q - p);
        if (isValue && kind == LONG_TEXT && k > 1) { k--; for (int i = 0; i < 700; i++) { memcpy(o + k, "\xc3\xa9 long", 7); k += 7; } o[k++] = '"'; }
      }
      p = q; value = 0; continue;
    }
    if (value && ((*p >= '0' && *p <= '9') || *p == '-') && (kind == HUGE_NUMBERS || kind == MINUS || kind == NULLS)) {
      while ((*p >= '0' && *p <= '9') || *p == '-' || *p == '.') p++;
      k += (size_t)sprintf(o + k, kind == HUGE_NUMBERS ? "99999999999999999999e30" : kind == MINUS ? "-2147483649" : "null");
      value = 0; continue;
    }
    if (*p == ':' || *p == '[') value = 1; else if (*p == '{') value = 0;
    o[k++] = *p++;
  }
  o[k] = 0; *n = k; return o;
}

int main(int argc, char **argv) {
  static struct { char name_str[64]; char *body; size_t n; } s[64];
  int n = 0; DIR *d; struct dirent *e;
  if (argc < 2 || !(d = opendir(argv[1]))) { puts("broken_replies FOLDER"); return 2; }
  data_start(NULL); settings_dir(data_dir()); net_prepare();
  while ((e = readdir(d)) && n < N(s)) {
    char path_str[600]; FILE *f; long size;
    if (e->d_name[0] == '.') continue;
    snprintf(path_str, sizeof path_str, "%s/%s", argv[1], e->d_name);
    if (!(f = fopen(path_str, "rb"))) continue;
    fseek(f, 0, SEEK_END); size = ftell(f); rewind(f);
    s[n].body = malloc((size_t)size + 1); s[n].n = fread(s[n].body, 1, (size_t)size, f); s[n].body[s[n].n] = 0; fclose(f);
    snprintf(s[n].name_str, sizeof s[n].name_str, "%s", e->d_name);
    { char *dot = strstr(s[n].name_str, ".json"); if (dot) *dot = 0; }
    n++;
  }
  closedir(d);
  { AddonRemote one = {0}; snprintf(one.name_str, sizeof one.name_str, "Demo"); snprintf(one.url, sizeof one.url, "https://addon.invalid/manifest.json"); one.active = 1; addons_set_list(&one, 1); }
  for (int r = 0; r < N(readers); r++) {
    long before = calls; int own = 0;
    for (int i = 0; i < n; i++) {
      char spaced[80], list[120]; int mine;
      snprintf(spaced, sizeof spaced, " %s ", s[i].name_str); snprintf(list, sizeof list, " %s ", readers[r].own);
      mine = strstr(list, spaced) != NULL; own += mine;
      fprintf(stderr, "%s, %s: cut\n", readers[r].name_str, s[i].name_str);
      for (size_t k = mine ? 0 : (size_t)(i % 7); k <= s[i].n; k += mine ? 1 : 7) give(r, s[i].body, k);
      for (int kind = 0; kind < KINDS; kind++) {
        size_t m; char *c = changed(s[i].body, kind, &m);
        fprintf(stderr, "%s, %s: change %d\n", readers[r].name_str, s[i].name_str, kind);
        give(r, c, m);
        for (size_t k = 0; mine && k < 60; k++) give(r, c, m * k / 60);
        free(c);
      }
    }
    if (!own) { printf("FAILED: %s has no sample of its own (%s)\n", readers[r].name_str, readers[r].own); return 1; }
    printf("ok  %-12s %6ld broken replies\n", readers[r].name_str + 1, calls - before);
  }
  printf("PASS: %ld broken replies read without touching a byte outside of them\n", calls);
  fflush(stdout); _exit(0);
}
