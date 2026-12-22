#include "extras.h"
#include "milestone.h"
#include "watched_ep.h"
#include "trakt.h"
#include "net.h"
#include "js.h"
#include "discovery.h"
#include "settings.h"
#include "schedule.h"
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static int  ratingTrakt, votesTrakt;
static int  ratings[EX_NSOURCES];
static char mdbKey[80];
static char dirArtEx[512];

// Provider name in the mdbList api AND name of the brand file in art/marcas.
// The order is the enum's, which is that of the web's renderExternalRatingsRow.
static const char *SOURCE[EX_NSOURCES] = {
  "trakt", "imdb", "tmdb", "tomatoes", "audience", "metacritic", "letterboxd"
};

// THE SCALE CHANGES PER PROVIDER, and not the way it seems. CHECKED on the api
// with tt9737326: imdb=6.2 (0..10), but trakt=66 and tmdb=70 — both in
// PERCENTAGE, along with tomatoes=59, audience=46 and metacritic=53. I had
// assumed trakt and tmdb came in 0..10 like imdb, and the result was "10.0" on
// both (66 x 10 blew past the cap and stuck at the maximum).
//
// We store the RAW value multiplied by 10, so imdb fits in an integer without
// losing the decimal place; whoever draws divides again according to the
// provider.
//
// NOTED DIVERGENCE: the web rescales nothing — formatMdbListRating
// (metaDetailsScreen.js:732) prints the number as it came, so there TMDB shows
// as "70.0" beside an IMDb "6.2". Here TMDB becomes "70%", which is what the
// number actually is.
static int emTenths(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 1000) n = 1000;
  return n;
}

// 1 when the source's rating is a PERCENTAGE; 0 when it is a 0 to 10 rating.
int extras_source_percent(int source2) {
  return source2 != EX_IMDB && source2 != EX_LETTERBOXD;
}

void extras_set_key(const char *key2) {
  if (!key2 || !*key2) return;
  snprintf(mdbKey, sizeof mdbKey, "%s", key2);
  printf("[extras] mdblist: account key\n");
  fflush(stdout);
}

int extras_mdblist_has_key(void) { return mdbKey[0] != 0; }

void extras_load(const char *dirArt) {
  char path_str[600];
  FILE *f;
  snprintf(dirArtEx, sizeof dirArtEx, "%s", dirArt ? dirArt : ".");
  snprintf(path_str, sizeof path_str, "%s/mdblist.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) { printf("[extras] mdblist missing\n"); fflush(stdout); return; }
  if (fgets(mdbKey, sizeof mdbKey, f)) {
    char *end_pos = mdbKey + strlen(mdbKey);
    while (end_pos > mdbKey && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
  }
  fclose(f);
  printf("[extras] mdblist %s\n", mdbKey[0] ? "ok" : "empty"); fflush(stdout);
}

int extras_rating(int source2) {
  // mdblist_show_* hides the source at READ time, not at fetch time: the card
  // disappears on the very first setting change, without waiting for the title
  // to be reopened.
  if (source2 < 0 || source2 >= EX_NSOURCES) return 0;
  if (!settings_mdblist_source(source2)) return 0;
  return ratings[source2];
}
const char *extras_source_brand(int source2) {
  return (source2 >= 0 && source2 < EX_NSOURCES) ? SOURCE[source2] : "";
}

const char *extras_path_brand(int source2) {
  // ABSOLUTE. The texture cache calls IMG_Load with the path as it came, and the
  // app's working directory is not the art folder — with a relative
  // "marcas/x.png" the file simply wasn't found and the card came out without a
  // logo, with no error at all. The catalog already does it this way
  // (catalog.c:79).
  static char cam[600];
  if (source2 < 0 || source2 >= EX_NSOURCES) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArtEx, SOURCE[source2]);
  return cam;
}

// Path of a brand that is NOT a rating source — the Trakt wordmark, today. It
// exists for the same absolute-path reason as above: a relative path makes
// IMG_Load fail silently, and the drawing disappears with no error at all.
const char *extras_path_brand_name(const char *name_str) {
  static char cam[600];
  if (!name_str || !name_str[0]) return "";
  snprintf(cam, sizeof cam, "%s/marcas/%s.png", dirArtEx, name_str);
  return cam;
}
// `nota` is Trakt's user_rating (0..10); 0 when the commenter didn't rate.
// The reference shows "10/10  17 curtidas" in the card's footer, and without the
// rating the footer had only the number of likes — half the information.
static struct { char user[40]; char text[420]; int likes; int rating; } comment[EX_COMMENT_MAX];

// EPISODE COMMENTS, the other side of the "Série | Episódio" selector that the
// reference puts above the cards. They are a DIFFERENT query
// (/shows/<id>/seasons/<t>/episodes/<e>/comments/likes), not a filter of the
// series' list: Trakt keeps the two separate, and an episode comment never
// appears in the series list.
//
// It comes on demand — only when the owner chooses "Episódio" —, because the
// cost is one trip per episode and most visits never switch tabs.
static struct { char user[40]; char text[420]; int likes; int rating; } commentEp[EX_COMMENT_MAX];
static int  nCommentEp;
static int  epTempCurrent, epNumCurrent;    // which episode the list above belongs to
static int  epThreadLive;
static char epShow[24];
static int  epPedTemp, epPedNum;
static int  nComment;
static struct { char title_text[120], year[8], imdb[16], poster[200]; } rel[EX_REL_MAX];
// Watched: one bit per episode, up to 40 episodes in 20 seasons. Fixed vector
// because the query happens in the DRAWING of each card, every frame — a list
// search there would cost more than the answer.
#define EX_VIS_T 20
#define EX_VIS_E 40
static unsigned char watched2[EX_VIS_T][EX_VIS_E];
static int progressReady, nextT, nextE;
// HOW MANY EPISODES HAVE AIRED AND HOW MANY WERE WATCHED, the two numbers at
// the TOP of the /progress/watched response. They are not derivable from the
// `vistos` matrix: it is [EX_VIS_T][EX_VIS_E] and a series larger than that
// falls out of it silently — and Trakt's "aired" already discounts an episode
// that hasn't aired yet, which is precisely the right denominator for a
// percentage.
static int epsShown, epsWatched;
static int  nRel;
static struct { int number; int nEps; struct { int ep, rating; } eps[EX_EP_MAX]; }
            temps[EX_TEMP_MAX];
static int  nTemps;
static char colName[80];
// Tech sheet and trailers: the same /movie/<id> trip as the collection.
static char sheetStatus[32], sheetCountries[160], sheetCert[12], sheetLanc[16];
// ORIGINAL LANGUAGE of the title, from TMDB's `original_language`. It comes in
// the SAME body of /movie/<id> and /tv/<id> that this file already downloads —
// no extra trip. Empty when TMDB doesn't answer, and empty is a state to
// handle, not an error: whoever reads falls back to the earlier behavior.
//
// Cinemeta does NOT have this field. Checked on 17/09 on tt0118799 (La vita e
// bella): it returns `country` = "Italy", which is the PRODUCTION country.
// Deducing language from country is wrong for every co-production and every
// multilingual country, so the deduction doesn't exist here.
static char sheetLangOrig[8];
static int  sheetDur;
// THE SERIES' SCHEDULE — next episode and status, from the SAME /tv/<id> body.
// See schedule.h for why it isn't Trakt. The fields were always in this body; the
// old parse threw them away, as it threw away the movie's status and runtime
// before the tech sheet existed.
static char agStatus[32], agDataNext[16], agDataUlt[16], agNameEp[120];
static int  agTemp, agEp;
static struct { char yt[16], name_str[80], mini[80]; } trailer[EX_TRAILER_MAX];
static int  nTrailer;
// The hero needs a trailer before the person opens the detail page, but loading
// the whole `extras_request` at that point would make credits, sheet, related
// and images compete with the art. We keep a separate queue that queries only
// /videos. The thread is single; new requests replace the pending generation
// and an old response is discarded.
typedef struct { char yt[16]; } HeroTrailer;
static HeroTrailer heroTrailer[EX_TRAILER_MAX];
static int nHeroTrailer;
static char heroTrailerRequest[24];
static int heroTrailerSeries;
static long heroTrailerTmdb;
static unsigned long heroTrailerGer, heroTrailerExecuted;
static int heroTrailerLive, heroTrailerThread_;
static int heroTrailerAttempts;
static time_t heroTrailerAttemptEm;
static pthread_t heroTrailerThread;
static pthread_cond_t heroTrailerCv = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t heroTrailerLock = PTHREAD_MUTEX_INITIALIZER;
// An empty may be a passing failure (timeout, 5xx, Wi-Fi waking up). The same
// title may try again after this interval; a valid result remains idempotent
// and doesn't repeat the trip.
#define HERO_TRAILER_RETRY_S 30
static struct { char title_text[120], year[8]; long tmdb; } col[EX_COL_MAX];
static int  nCol;
// PRODUCTION COMPANIES AND NETWORKS, for the detail page's logo row. On the web
// they are two sections ("Production", "Network"); here they become a single
// list — the network comes first on series, as in the reference's
// renderCompanySections.
// `rede` decides the type of the TMDB source that the OK opens (NETWORK x
// COMPANY).
#define EX_EST_MAX 10
static struct { char name_str[80], logo[220]; long tmdb; int net; }
            studio[EX_EST_MAX];
static int  nStudio;
static long tmdbEmProgress;

static char idRequest[24], idEmProgress[24];
static int  seriesEmProgress, seriesRequest, threadLive;
// TWO PERMANENT THREADS, ONE GENERATION PER REQUEST (19/09).
//
// Before, each opened title created a new thread that made 7 to 9 requests IN
// SERIES — Trakt (progress, ratings, sheet, comments, seasons, related) and
// TMDB (find, sheet with images and videos, collection) — and died. A new
// thread is a new libcurl handle (net.c keeps one per thread), that is, a TLS
// handshake again with Trakt and with TMDB for every title: MEASURED on the
// C9, ~30 s between "basic meta on screen" and the ratings appearing. Now two
// threads stay alive for the whole session, one with the Trakt part and another
// with the TMDB part, running in PARALLEL with warm connections; the last one
// to finish a generation does the related ones (which depend on both) and
// publishes. A new request in the middle only raises the generation: the
// threads abandon what they were doing at the checkpoints (requestStillCurrent)
// and start over.
static pthread_cond_t cvWork = PTHREAD_COND_INITIALIZER;
static int gerRequested, gerDone[2], threadsReady;
static void *loopPart(void *arg);
static long tmdbRequest;
static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void *fetch(void *arg);

static int requestStillCurrent(const char *id) {
  int current;
  pthread_mutex_lock(&lock);
  current = !strcmp(id, idRequest);
  pthread_mutex_unlock(&lock);
  return current;
}

// Trakt returns the rating as a fraction from 0 to 10 with decimals
// ("7.83521"); the rest of the app stores ratings as an integer 0..100, like
// the catalog's `nota` field.
static int to100(double v) {
  int n = (int)(v * 10.0 + 0.5);
  if (n < 0) n = 0;
  if (n > 100) n = 100;
  return n;
}

// A comment may have line breaks and escaped quotes; the drawing is a running
// text box, so everything is swapped for a space. js_text already resolves the
// quote escape and turns \\uXXXX into a space.
static void inALine(char *s) {
  for (; *s; s++) if (*s == '\n' || *s == '\r' || *s == '\t') *s = ' ';
}

// --- TMDB VIDEOS (trailers of the page and of the hero) ---------------------
//
// YouTube id: [A-Za-z0-9_-]{6,15}. It goes into the thumbnail URL and into
// window.open/luna-send; anything else is left out.
static int heroTrailerIdValid(const char *id) {
  size_t n, i;
  if (!id) return 0;
  n = strlen(id);
  if (n < 6 || n > 15) return 0;
  for (i = 0; i < n; i++)
    if (!((id[i] >= 'A' && id[i] <= 'Z') ||
          (id[i] >= 'a' && id[i] <= 'z') ||
          (id[i] >= '0' && id[i] <= '9') || id[i] == '_' || id[i] == '-')) return 0;
  return 1;
}

typedef struct { char yt[16], name_str[80], pub[32]; int weight, order, series2; } VideoTmdb;

// VIDEO LANGUAGES. With `language=pt-BR` alone, TMDB returns in /videos ONLY
// the videos marked as Portuguese — and a series trailer is almost always in
// English or without a language (iso_639_1 null). That was the empty list of
// #123. `include_video_language` widens to the interface language, English and
// those without a language: "pt,en,null"; in English, "en,null".
static void langsOfVideo(const char *lang, char *dst, size_t cap) {
  char iso[3] = "";
  if (lang && ((lang[0] | 32) >= 'a' && (lang[0] | 32) <= 'z') &&
      ((lang[1] | 32) >= 'a' && (lang[1] | 32) <= 'z')) {
    iso[0] = (char)(lang[0] | 32); iso[1] = (char)(lang[1] | 32);
  }
  if (!iso[0] || !strcmp(iso, "en")) snprintf(dst, cap, "en,null");
  else snprintf(dst, cap, "%s,en,null", iso);
}

// URL of the /movie|tv/<id> sheet with the append that the toggles ask for.
// `videos` applies to both types: the series didn't ask for it (the trailers
// row didn't exist in its layout) and was left without a TMDB trailer — on the
// Samsung, where YouTube is the source that is left, without any trailer at
// all (#123).
static void urlSheet(char *dst, size_t cap, int series2, long idT,
                     const char *key2, const char *lang,
                     int dates, int trailers, int more) {
  char append[80] = "", langs[24] = "", extra[48] = "";
  if (!series2 && dates) snprintf(append, sizeof append, "release_dates");
  if (trailers) {
    snprintf(append + strlen(append), sizeof append - strlen(append), "%svideos", append[0] ? "," : "");
    langsOfVideo(lang, langs, sizeof langs);
    snprintf(extra, sizeof extra, "&include_video_language=%s", langs);
  }
  if (more) snprintf(append + strlen(append), sizeof append - strlen(append), "%srecommendations", append[0] ? "," : "");
  snprintf(dst, cap, "%s/%s/%ld?api_key=%s&language=%s%s%s%s",
           "https://api.themoviedb.org/3", series2 ? "tv" : "movie", idT,
           key2, lang, append[0] ? "&append_to_response=" : "", append, extra);
}

// Standalone /videos: the hero's (season 0 = the work's) and the sheet's
// fallback to the most recent season (/tv/<id>/season/<n>/videos).
static void urlVideos(char *dst, size_t cap, int series2, long idT, int temp,
                      const char *key2, const char *lang) {
  char langs[24], sec[24] = "";
  langsOfVideo(lang, langs, sizeof langs);
  if (series2 && temp > 0) snprintf(sec, sizeof sec, "/season/%d", temp);
  snprintf(dst, cap,
           "https://api.themoviedb.org/3/%s/%ld%s/videos?api_key=%s&language=%s"
           "&include_video_language=%s",
           series2 ? "tv" : "movie", idT, sec, key2, lang, langs);
}

// An episode promo is not the series' trailer ("Episode 4 Preview",
// "Episódio 3 | Prévia"). They are left out on series only.
static int nameOfEpisode(const char *nm) {
  static const char *const M[] = { "episode", "episodio", "episódio", NULL };
  char low[80];
  size_t i;
  int k;
  for (i = 0; nm[i] && i + 1 < sizeof low; i++)
    low[i] = (nm[i] >= 'A' && nm[i] <= 'Z') ? (char)(nm[i] | 32) : nm[i];
  low[i] = 0;
  for (k = 0; M[k]; k++) if (strstr(low, M[k])) return 1;
  return 0;
}

// Order: movie — the interface language first, then TMDB's order (the earlier
// behavior, when only the interface language came). Series — the NEWEST first:
// the most recent season's trailer is what is wanted in the hero and in
// autoplay; tie, interface language, then Trailer > Teaser. The type goes in
// each element, and not in a global: the hero's thread and the page's sort at
// the same time.
static int cmpVideo(const void *pa, const void *pb) {
  const VideoTmdb *a = pa, *b = pb;
  int c;
  if (a->series2 && (c = strcmp(b->pub, a->pub)) != 0) return c;
  if (a->weight != b->weight) return b->weight - a->weight;
  return a->order - b->order;
}

// videos.results[] -> YouTube only, Trailer/Teaser only. `v` is the first
// element of results (js_array). Reads ALL of them before cutting at `max`: the
// series' sort needs to see the newest, which TMDB doesn't put first.
#define VIDEOS_READ 40
static int parseVideos(const char *v, int series2, const char *lang,
                         VideoTmdb *out2, int max) {
  VideoTmdb all[VIDEOS_READ];
  char iso[3] = "";
  int n = 0, i;
  if (lang && lang[0] && lang[1]) {
    iso[0] = (char)(lang[0] | 32); iso[1] = (char)(lang[1] | 32);
  }
  while (v && n < VIDEOS_READ) {
    const char *vf = js_end(v);
    char site[24] = "", kind[24] = "", key[16] = "", nm[80] = "", lg[8] = "";
    js_text(v, vf, "site", site, sizeof site);
    js_text(v, vf, "type", kind, sizeof kind);
    js_text(v, vf, "key",  key,  sizeof key);
    js_text(v, vf, "name", nm,   sizeof nm);
    js_text(v, vf, "iso_639_1", lg, sizeof lg);
    if (heroTrailerIdValid(key) && !strcmp(site, "YouTube") &&
        (!strcmp(kind, "Trailer") || !strcmp(kind, "Teaser")) &&
        !(series2 && nameOfEpisode(nm))) {
      VideoTmdb *o = &all[n];
      memset(o, 0, sizeof *o);
      snprintf(o->yt, sizeof o->yt, "%s", key);
      snprintf(o->name_str, sizeof o->name_str, "%s", nm[0] ? nm : "Trailer");
      js_text(v, vf, "published_at", o->pub, sizeof o->pub);
      // weight: 2 interface language, +1 Trailer (series tiebreak).
      o->weight = (iso[0] && !strcmp(lg, iso) ? 2 : 0) +
                (series2 && !strcmp(kind, "Trailer") ? 1 : 0);
      o->order = n;
      o->series2 = series2;
      n++;
    }
    v = js_next(vf);
  }
  qsort(all, (size_t)n, sizeof all[0], cmpVideo);
  if (n > max) n = max;
  for (i = 0; i < n; i++) out2[i] = all[i];
  return n;
}

// The trailers inside the sheet's body (append videos).
static int trailersDaSheet(const char *body_text, const char *end_pos, int series2,
                           const char *lang, VideoTmdb *out2, int max) {
  const char *vid;
  if (!body_text) return 0;
  // `results` appears more than once in the body (release_dates, videos,
  // recommendations); search from the videos block.
  vid = strstr(body_text, "\"videos\"");
  if (!vid) return 0;
  return parseVideos(js_array(vid, end_pos, "results"), series2, lang, out2, max);
}

// Copies to the page's row (call with `trava`).
static void publishTrailers(const VideoTmdb *vt, int nv) {
  int k;
  for (k = 0; k < nv && k < EX_TRAILER_MAX; k++) {
    snprintf(trailer[k].yt,   sizeof trailer[k].yt,   "%s", vt[k].yt);
    snprintf(trailer[k].name_str, sizeof trailer[k].name_str, "%s", vt[k].name_str);
    snprintf(trailer[k].mini, sizeof trailer[k].mini,
             "https://img.youtube.com/vi/%s/hqdefault.jpg", vt[k].yt);
  }
  nTrailer = k;
}

#ifdef NUVIO_TRAILER_TEST
void extras_test_url_sheet(char *dst, unsigned cap, int series2, long id,
                            const char *lang, int trailers) {
  urlSheet(dst, cap, series2, id, "K", lang, 1, trailers, 1);
}
int extras_test_trailers_sheet(const char *body_text, int series2, const char *lang,
                                char yt[][16], int max) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (max > EX_TRAILER_MAX) max = EX_TRAILER_MAX;
  n = trailersDaSheet(body_text, body_text ? body_text + strlen(body_text) : NULL, series2, lang, v, max);
  for (i = 0; i < n; i++) snprintf(yt[i], 16, "%s", v[i].yt);
  return n;
}
#endif

// `parte` 0 = Trakt, 1 = TMDB/MDBList, 2 = both in series (no thread). The
// related ones and the final publication stay with whoever finishes last
// (relatedEPublish), because they depend on both parts.
static void relatedEPublish(const char *id, int series2, int hasTrakt);
static void *fetch(void *arg) {
  const char *cab[4];
  char aut[200], key2[140], url[200], id[24];
  const char *kind;
  char *body_text;
  int series2;
  long tmdbId;
  int part = (int)(intptr_t)arg;

  pthread_mutex_lock(&lock);
  snprintf(id, sizeof id, "%s", idEmProgress);
  series2 = seriesEmProgress;
  tmdbId = tmdbEmProgress;
  kind = series2 ? "shows" : "movies";
  pthread_mutex_unlock(&lock);

  // TRAKT IS OPTIONAL. The blocks that depend on it (watched, Trakt rating,
  // comments, per-episode ratings, leftover related) run only when there is a
  // session; the TMDB sheet, MDBList and the recommendations don't need it.
  // Before this, an unlinked Trakt killed the whole thread — and with it died
  // the TMDB related ones, which don't query Trakt at all.
  int hasTrakt = trakt_headers(cab, aut, sizeof aut, key2, sizeof key2);
  // HEADERS WITHOUT AN ACCOUNT, for the only block here that doesn't need one.
  // MEASURED on 16/09/2026: `seasons?extended=episodes,full` answers 200 with
  // `trakt-api-key` alone — the token was never needed there, and it was only
  // because it was tied to trakt_headers() that whoever hadn't linked Trakt
  // was left without ANY per-episode rating (the "Avaliações" tab fell back to
  // the movie's cards) and without the audience charts, which read the same
  // list.
  // They are their OWN vectors and not a patch on `cab`: `cab` holds for the
  // rest of the function, which still demands a real token.
  const char *cabPub[3];
  char keyPub[140];
  int hasKey = trakt_headers_public(cabPub, keyPub, sizeof keyPub);

  // WHAT WAS ALREADY WATCHED COMES FIRST.
  //
  // It was LAST, after ratings, comments and a
  // `seasons?extended=episodes,full` that brings the whole series — four trips
  // before the watched mark showed on the episode card. And it is the most
  // visible data on the screen and what decides the primary button's label
  // ("Retomar"/"Próximo"), so it was exactly the last to arrive and the first
  // one the owner notices missing.
  // --- already watched episodes (series only) ---
  if (part != 1 && series2 && hasTrakt) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/progress/watched", id);
    body_text = net_download_with(url, 20, cab);
    if (body_text) {
      unsigned char new_one[EX_VIS_T][EX_VIS_E];
      const char *p = js_array(body_text, NULL, "seasons");
      // THE TWO COUNTERS COME FROM THE HEADER, before the array — and it has to be
      // before, REALLY: "completed" reappears as a BOOLEAN in each episode, and
      // searching the whole body would find the first episode's instead of the
      // total. js_num over the slice that ends where the array begins solves it.
      int disp = 0, vist = 0;
      { const char *cab = strstr(body_text, "\"seasons\"");
        const char *endCab = cab ? cab : body_text + strlen(body_text);
        disp = (int)js_num(body_text, endCab, "aired", 0.0);
        vist = (int)js_num(body_text, endCab, "completed", 0.0); }
      memset(new_one, 0, sizeof new_one);
      while (p) {
        const char *f = js_end(p);
        int t = (int)js_num(p, f, "number", -1.0);
        // THE MATRIX'S CAP MUST NOT PRUNE THE MAP. This `if` was
        // `t >= 0 && t < EX_VIS_T` and wrapped the whole loop: a series with 21
        // seasons silently lost the 21st. The [20][40] matrix remains limited —
        // it is a fixed vector —, but vistoep stores by key and has no reason to
        // inherit its limit.
        if (t >= 0) {
          const char *q = js_array(p, f, "episodes");
          while (q) {
            const char *qf = js_end(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            // "completed" is a boolean; js_num doesn't read true/false, so the reading
            // is by text — that is how the first version marked everything as
            // not watched with no error at all.
            const char *c = strstr(q, "\"completed\"");
            int watched = 0;
            if (c && c < qf) { const char *v = c + 12;
                               while (*v == ' ' || *v == ':') v++;
                               watched = (*v == 't'); }
            if (watched && t < EX_VIS_T && en > 0 && en < EX_VIS_E) new_one[t][en] = 1;
            // THE UNCAPPED MAP receives the whole episode, watched or not. The matrix
            // above only stores the "yes" and doesn't distinguish "didn't watch"
            // from "don't know"; vistoep does, and the batch-marking actions rely on
            // that. The matrix stays because extras_ep_watched has a caller in the
            // drawing, and swapping both in the same step would be too much.
            if (en > 0) watched_ep_set(id, t, en, watched);
            q = js_next(qf);
          }
        }
        p = js_next(f);
      }
      // ONE LINE, and it exists because silence can't be diagnosed. This is the
      // only point that fills the map of watched episodes; without the log, "the
      // mark doesn't show in the list" doesn't distinguish an empty response from
      // a wrong parser from a blown cap. It was exactly that doubt that cost three
      // deploys on the day the map was born.
      printf("[watched_ep] %s: %d episodes in the map (%d watched)\n",
             id, watched_ep_known(id) ? watched_ep_n() : 0, watched_ep_count(id));
      fflush(stdout);
      int pt = 0, pe = 0;
      const char *next = strstr(body_text, "\"next_episode\"");
      if (next && (next = strchr(next, ':'))) {
        next++;
        while (*next == ' ' || *next == '\n' || *next == '\r' || *next == '\t') next++;
        if (*next == '{') {
          const char *end_pos = js_end(next);
          pt = (int)js_num(next, end_pos, "season", 0);
          pe = (int)js_num(next, end_pos, "number", 0);
        }
      }
      int valid = strstr(body_text, "\"seasons\"") != NULL;
      free(body_text);
      pthread_mutex_lock(&lock);
      if (!strcmp(id, idRequest) && valid) {
        memcpy(watched2, new_one, sizeof watched2);
        nextT = pt; nextE = pe; progressReady = 1;
        epsShown = disp; epsWatched = vist;
      }
      pthread_mutex_unlock(&lock);
    }
  }

  // The user already opened another title. Don't spend several optional trips on
  // a screen that no longer exists; hand the thread to the pending request.
  if (!requestStillCurrent(id)) return NULL;

  // --- nota ---
  if (part != 1 && hasTrakt) {
  snprintf(url, sizeof url, "https://api.trakt.tv/%s/%s/ratings", kind, id);
  body_text = net_download_with(url, 12, cab);
  if (body_text) {
    int n = to100(js_num(body_text, NULL, "rating", 0.0));
    int v = (int)js_num(body_text, NULL, "votes", 0.0);
    free(body_text);
    pthread_mutex_lock(&lock);
    if (!strcmp(id, idRequest)) {
      ratingTrakt = n; votesTrakt = v;
      // Without an mdbList key this is the ONLY Trakt rating we'll have; with a
      // key, the next step overwrites it with the one mdbList returns, which is
      // the same source the web shows.
      // ratingTrakt is in 0..100 (Trakt's api returns 0..10). In the vector the
      // scale is "raw x 10" and the trakt source is a percentage, so 6.7 -> 67%
      // -> 670. Without this conversion the card showed 6.7% when there was no
      // mdbList.
      if (!ratings[EX_TRAKT]) ratings[EX_TRAKT] = n * 10;
    }
    pthread_mutex_unlock(&lock);
  }
  }

  // --- series status (Trakt; TMDB already brought its own in the sheet) ---
  if (part != 1 && series2 && hasTrakt && requestStillCurrent(id)) {
    snprintf(url,sizeof url,"https://api.trakt.tv/shows/%s?extended=full",id);
    body_text=net_download_with(url,8,cab);
    if(body_text) {
      char state[32]="";
      js_text(body_text,NULL,"status",state,sizeof state);
      free(body_text);
      pthread_mutex_lock(&lock);
      if(!strcmp(id,idRequest)) snprintf(sheetStatus,sizeof sheetStatus,"%s",state);
      pthread_mutex_unlock(&lock);
    }
  }

  //
  // One POST per provider, as the web does (fetchProviderRating): the api
  // accepts "ids" in batch but only one provider per call. They are seven short
  // calls; the thread is already its own, so it doesn't get in the way of the
  // drawing.
  // mdblist_enabled cuts the QUERY — the ratings the app has on its own (Trakt
  // direct, the catalog's IMDb) don't depend on this key.
  if (part != 0 && mdbKey[0] && settings_mdblist_on()) {
    const char *cabJ[3];
    char kj[64];
    char bodyPost[80];
    int k;
    snprintf(kj, sizeof kj, "content-type: application/json");
    cabJ[0] = kj; cabJ[1] = NULL; cabJ[2] = NULL;
    snprintf(bodyPost, sizeof bodyPost,
             "{\"ids\":[\"%s\"],\"provider\":\"imdb\"}", id);
    for (k = 0; k < EX_NSOURCES; k++) {
      char u[300], *rp;
      snprintf(u, sizeof u, "https://api.mdblist.com/rating/%s/%s?apikey=%s",
               series2 ? "show" : "movie", SOURCE[k], mdbKey);
      rp = net_post(u, 12, cabJ, bodyPost);
      if (!rp) continue;
      { double v = js_num(rp, NULL, "rating", -1.0);
        free(rp);
        if (v >= 0.0) {
          int c = emTenths(v);
          pthread_mutex_lock(&lock);
          if (!strcmp(id, idRequest)) ratings[k] = c;
          pthread_mutex_unlock(&lock);
        } }
    }
  }

  // --- comments, most liked first ---
  if (part != 1 && hasTrakt) {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/comments/likes?limit=%d", kind, id,
           EX_COMMENT_MAX);
  body_text = net_download_with(url, 12, cab);
  if (body_text) {
    struct { char u[40]; char t[420]; int c; int rating; } found[EX_COMMENT_MAX];
    int n = 0;
    // p+1 and not js_next: js_next receives the END of the previous element, and
    // here there is no previous one yet. With js_next the first item was skipped
    // and, in a three-item response, garbage was left over — both lists came
    // out empty.
    const char *p = strchr(body_text, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_COMMENT_MAX) {
      const char *f = js_end(p);
      found[n].u[0] = found[n].t[0] = 0;
      js_text(p, f, "comment", found[n].t, sizeof found[n].t);
      // "username" is inside the `user` object; js_text scans the whole range and
      // the only occurrence of that key in the item is this one.
      js_text(p, f, "username", found[n].u, sizeof found[n].u);
      found[n].c = (int)js_num(p, f, "likes", 0.0);
      found[n].rating = (int)js_num(p, f, "user_rating", 0.0);
      inALine(found[n].t);
      if (found[n].t[0]) n++;
      p = js_next(f);
    }
    free(body_text);
    pthread_mutex_lock(&lock);
    if (!strcmp(id, idRequest)) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(comment[k].user, sizeof comment[k].user, "%s", found[k].u);
        snprintf(comment[k].text, sizeof comment[k].text, "%s", found[k].t);
        comment[k].likes = found[k].c;
        comment[k].rating = found[k].rating;
      }
      nComment = n;
    }
    pthread_mutex_unlock(&lock);
  }
  }

  // --- per-episode ratings, series only ---
  // WITHOUT AN ACCOUNT TOO. See the cabPub note up above: the application's key
  // is enough for this call, so the condition is "there is some credential",
  // and not "there is a token". With a token the header is still the complete
  // one — there is no reason to ask anonymously for someone who is logged in.
  if (part != 1 && series2 && (hasTrakt || hasKey)) {
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/seasons?extended=episodes,full", id);
    body_text = net_download_with(url, 20, hasTrakt ? cab : cabPub);
    if (body_text) {
      int nt = 0;
      const char *p = strchr(body_text, '[');
      p = p ? p + 1 : NULL;
      while (p && nt < EX_TEMP_MAX) {
        const char *f = js_end(p);
        int num = (int)js_num(p, f, "number", -1.0);
        // Season 0 is "specials"; the web filters `value > 0`.
        if (num > 0) {
          const char *q = js_array(p, f, "episodes");
          int ne = 0;
          while (q && ne < EX_EP_MAX) {
            const char *qf = js_end(q);
            int en = (int)js_num(q, qf, "number", -1.0);
            double r = js_num(q, qf, "rating", 0.0);
            if (en > 0) {
              temps[nt].eps[ne].ep = en;
              temps[nt].eps[ne].rating = (int)(r * 10.0 + 0.5);
              ne++;
            }
            q = js_next(qf);
          }
          if (ne > 0) { temps[nt].number = num; temps[nt].nEps = ne; nt++; }
        }
        p = js_next(f);
      }
      free(body_text);
      pthread_mutex_lock(&lock);
      if (!strcmp(id, idRequest)) nTemps = nt;
      pthread_mutex_unlock(&lock);
    }
  }

  // --- TMDB: sheet, trailers, companies, recommendations (movie AND series) ---
  //
  // Before, only the movie came in here — the series was left without the
  // network logos, without TMDB's "Mais como este" and without anything from the
  // append. What changes per type: the endpoint (movie x tv), the /find
  // (movie_results x tv_results) and the append's extras (release_dates only
  // exists on movies; on series the rating is content_ratings, and there is no
  // place to show it yet — Detalhes is movie-only).
  if (part != 0) {
    const char *key2 = desc_key_tmdb();
    long idCol = 0, idT = tmdbId;
    char name_str[80] = "";
    int tNums[EX_TEMP_MAX], nTNum = 0;
    int ultTemp = 0;   // > 0: trailer fallback to this season
    // The TMDB id only stays in the catalog AFTER the cast enrichment; on the
    // FIRST opening of a title it is still 0, and the tab wouldn't show up
    // precisely on the visit when the owner is looking. /find resolves it on the
    // spot.
    if (key2[0] && idT <= 0) {
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", id, key2);
      body_text = net_download(url, 15);
      if (body_text) {
        const char *v = js_array(body_text, NULL, series2 ? "tv_results" : "movie_results");
        if (v) idT = (long)js_num(v, js_end(v), "id", 0.0);
        free(body_text);
      }
    }
    // Don't fetch when NOTHING is on that comes out of this trip: saves the
    // request when the owner turned off sheet, trailers, companies and
    // recommendations all at once — each one's toggle already says it isn't
    // worth going.
    // THE SERIES NOW ALWAYS ASKS, and the movie stays under the toggles.
    //
    // This body brings `status`, `next_episode_to_air` and `last_episode_to_air`,
    // which are the series' SCHEDULE — base information of the page, of the same
    // standing as status and runtime on the movie, and not an optional extra.
    // Tying it to "Produtoras"/"Redes"/"Mais como este"/"Episodios" would make
    // the premiere date vanish because of a toggle that talks about something
    // else.
    //
    // WHAT THIS COSTS, stated in full: in the default configuration, NOTHING —
    // the four toggles come on and the request already happened. For whoever
    // turned off all four, it is one GET /tv/<id> per opened series that didn't
    // exist before.
    if (key2[0] && idT > 0 &&
        (series2 ||
         (settings_tmdb_sheet() || settings_tmdb_dates() ||
          settings_tmdb_trailers() || settings_tmdb_col() ||
          settings_tmdb_prod()))) {
      // `append_to_response` makes TMDB return extras INSIDE this same
      // body. The set follows the account toggles: release_dates answers to
      // tmdb_use_release_dates, videos to tmdb_use_trailers, recommendations to
      // tmdb_use_more_like_this. The body always carries status, runtime and the
      // producers/networks — reading them costs no extra trip.
      urlSheet(url, sizeof url, series2, idT, key2, desc_tmdb_lang(),
               settings_tmdb_dates(), settings_tmdb_trailers(), settings_tmdb_more());
      body_text = net_download(url, 15);
      if (body_text) {
        // The sheet below writes several global fields. Hold the same lock
        // used by extras_request so that a title switch does not clear the
        // fields in the middle of the parse and then receive half of the old sheet.
        pthread_mutex_lock(&lock);
        if (strcmp(id, idRequest)) {
          pthread_mutex_unlock(&lock);
          free(body_text);
          return NULL;
        }
        const char *endC = body_text + strlen(body_text);
        // One line, in the body that is already at hand. See the note on
        // sheetLangOrig.
        js_text(body_text, endC, "original_language",
                 sheetLangOrig, sizeof sheetLangOrig);
        // --- SERIES SCHEDULE (no extra trips) -----------------------------
        //
        // `status`, `next_episode_to_air` and `last_episode_to_air` were already
        // in this body and were being discarded. They are the three fields the
        // title screen and the calendar need to say WHEN the next episode
        // airs — or to say the series has ended, instead of inventing a
        // date. See schedule.h.
        //
        // `null` is a legitimate value for both blocks: an ended series has no
        // next episode. The guard compares the position of the "null" with that of
        // the first key; without it, the search for '{' would jump to the next
        // object in the body and the ended series would inherit the date of something else.
        if (series2) {
          const char *b = strstr(body_text, "\"next_episode_to_air\"");
          agTemp = agEp = 0;
          agDataNext[0] = agNameEp[0] = agDataUlt[0] = 0;
          js_text(body_text, endC, "status", agStatus, sizeof agStatus);
          if (b) {
            const char *o = strchr(b, '{');
            const char *null = strstr(b, "null");
            if (o && (!null || null > o)) {
              const char *of = js_end(o);
              agTemp = (int)js_num(o, of, "season_number", 0.0);
              agEp   = (int)js_num(o, of, "episode_number", 0.0);
              js_text(o, of, "air_date", agDataNext, sizeof agDataNext);
              js_text(o, of, "name", agNameEp, sizeof agNameEp);
            }
          }
          b = strstr(body_text, "\"last_episode_to_air\"");
          if (b) {
            const char *o = strchr(b, '{');
            const char *null = strstr(b, "null");
            if (o && (!null || null > o))
              js_text(o, js_end(o), "air_date", agDataUlt, sizeof agDataUlt);
          }
        }
        if (!series2) {
          const char *b = strstr(body_text, "\"belongs_to_collection\"");
          if (b) {
            const char *o = strchr(b, '{');
            if (o) { const char *of = js_end(o);
                     idCol = (long)js_num(o, of, "id", 0.0);
                     js_text(o, of, "name", name_str, sizeof name_str); }
          }
        }

        // --- technical sheet (movies only: a series has no Details section) ---
        if (!series2 && settings_tmdb_sheet()) {
        js_text(body_text, endC, "status", sheetStatus, sizeof sheetStatus);
        js_text(body_text, endC, "release_date", sheetLanc, sizeof sheetLanc);
        sheetDur = (int)js_num(body_text, endC, "runtime", 0.0);

        // production_countries is an array of objects; joins the names with
        // a comma, as the reference shows ("United States of America,
        // Canada"). Stops appending when the field fills up, instead of cutting
        // a name in half.
        { const char *p2 = js_array(body_text, endC, "production_countries");
          sheetCountries[0] = 0;
          while (p2) {
            char pn[80] = "";
            const char *pf = js_end(p2);
            js_text(p2, pf, "name", pn, sizeof pn);
            if (pn[0]) {
              size_t used = strlen(sheetCountries);
              size_t fits  = sizeof sheetCountries - used;
              size_t wants  = strlen(pn) + (used ? 2 : 0) + 1;
              if (wants > fits) break;
              snprintf(sheetCountries + used, fits, "%s%s", used ? ", " : "", pn);
            }
            p2 = js_next(pf);
          } }
        }

        // Age rating: release_dates.results[] has one block per country,
        // and each block has release_dates[] with `certification`. We prefer BR;
        // failing that, US; failing both, the first non-empty one that shows up.
        // Many countries carry the key with an EMPTY string, and accepting the first
        // occurrence without looking at the content filled the badge with nothing.
        if (!series2 && settings_tmdb_dates())
        { const char *res = js_array(body_text, endC, "results");
          char br[12] = "", us[12] = "", qq[12] = "";
          while (res) {
            const char *rf = js_end(res);
            char country[8] = "", c[12] = "";
            js_text(res, rf, "iso_3166_1", country, sizeof country);
            { const char *d = js_array(res, rf, "release_dates");
              while (d && !c[0]) {
                const char *df = js_end(d);
                js_text(d, df, "certification", c, sizeof c);
                d = js_next(df);
              } }
            if (c[0]) {
              if      (!strcmp(country, "BR")) snprintf(br, sizeof br, "%s", c);
              else if (!strcmp(country, "US")) snprintf(us, sizeof us, "%s", c);
              else if (!qq[0])              snprintf(qq, sizeof qq, "%s", c);
            }
            res = js_next(rf);
          }
          snprintf(sheetCert, sizeof sheetCert, "%s",
                   br[0] ? br : us[0] ? us : qq); }

        // Trailers: videos.results[] (trailersDaSheet).
        if (settings_tmdb_trailers())
        { VideoTmdb vt[EX_TRAILER_MAX];
          int nv = trailersDaSheet(body_text, endC, series2, desc_tmdb_lang(),
                                      vt, EX_TRAILER_MAX);
          publishTrailers(vt, nv);
          // Series with no video on the title: the fallback below tries the most
          // recent season. `seasons` comes in the same body; season 0 is Specials.
          if (series2 && !nv) {
            const char *p2 = js_array(body_text, endC, "seasons");
            while (p2) {
              const char *pf = js_end(p2);
              int sn = (int)js_num(p2, pf, "season_number", -1.0);
              if (sn > ultTemp) ultTemp = sn;
              p2 = js_next(pf);
            }
          } }

        // PRODUCERS AND NETWORKS — the row of logos on the detail page. On the web
        // (renderCompanySections) there are two sections, network first for a series;
        // here there is a single list, same order. The toggle separates the two: turning off
        // "Produtoras" (Producers) does not drop the series' networks.
        { int ne = 0, step;
          static const char *FIELD[2] = { "production_companies", "networks" };
          // Series: networks first, like the web; movie: producers only (/movie
          // has no networks field).
          for (step = 0; step < 2; step++) {
            int net = (step == 1);
            const char *p2;
            if (!series2 && net) break;
            if (net && !settings_tmdb_networks()) continue;
            if (!net && !settings_tmdb_prod()) continue;
            p2 = js_array(body_text, endC, FIELD[step]);
            while (p2 && ne < EX_EST_MAX) {
              const char *pf = js_end(p2);
              char nm[80] = "", lg[220] = "", lp[160] = "";
              long tid;
              js_text(p2, pf, "name", nm, sizeof nm);
              tid = (long)js_num(p2, pf, "id", 0.0);
              // logo_path is usually .svg — the package's SDL_image cannot decode it.
              // Keep it only when it is raster (png/jpg); the card falls back to the name.
              if (js_text(p2, pf, "logo_path", lp, sizeof lp) &&
                  lp[0] == '/' && !strstr(lp, ".svg"))
                snprintf(lg, sizeof lg,
                         "https://image.tmdb.org/t/p/w185%s", lp);
              if (nm[0] || tid > 0) {
                snprintf(studio[ne].name_str, sizeof studio[ne].name_str, "%s", nm);
                snprintf(studio[ne].logo, sizeof studio[ne].logo, "%s", lg);
                studio[ne].tmdb = tid;
                studio[ne].net = net;
                ne++;
              }
              p2 = js_next(pf);
            }
          }
          nStudio = ne; }

        // TMDB's "MORE LIKE THIS" — recommendations.results[]. Fills rel[]
        // with the TMDB id (no imdb yet); the detail page opens by the prefix
        // "tmdb:", as the actor credit already does. Trakt remains the
        // answer when this append fails or comes back empty — see the guard
        // `!nRel` in the related-titles query right below.
        if (settings_tmdb_more()) {
          const char *rec = strstr(body_text, "\"recommendations\"");
          const char *p2 = rec ? js_array(rec, endC, "results") : NULL;
          int nr = 0;
          while (p2 && nr < EX_REL_MAX) {
            const char *pf = js_end(p2);
            char t[120] = "", dt[16] = "", pp[200] = "";
            long tid;
            js_text(p2, pf, series2 ? "name" : "title", t, sizeof t);
            js_text(p2, pf, series2 ? "first_air_date" : "release_date",
                     dt, sizeof dt);
            if (js_text(p2, pf, "poster_path", pp, sizeof pp) && pp[0] == '/') {
              char url2[230];
              snprintf(url2, sizeof url2,
                       "https://image.tmdb.org/t/p/w342%s", pp);
              snprintf(pp, sizeof pp, "%s", url2);
            } else pp[0] = 0;
            tid = (long)js_num(p2, pf, "id", 0.0);
            if (t[0] && tid > 0) {
              snprintf(rel[nr].title_text, sizeof rel[nr].title_text, "%s", t);
              if (strlen(dt) >= 4) { memcpy(rel[nr].year, dt, 4); rel[nr].year[4] = 0; }
              else rel[nr].year[0] = 0;
              // The "tmdb:" marker is what detail.c checks on OK — the item has
              // no imdb until the title is opened.
              snprintf(rel[nr].imdb, sizeof rel[nr].imdb, "tmdb:%ld", tid);
              snprintf(rel[nr].poster, sizeof rel[nr].poster, "%s", pp);
              nr++;
            }
            p2 = js_next(pf);
          }
          nRel = nr;
        }

        // Declared seasons — the list of numbers that the episode enrichment
        // (below, outside the body) will request one by one.
        if (series2 && settings_tmdb_eps())
        { const char *p2 = js_array(body_text, endC, "seasons");
          while (p2 && nTNum < EX_TEMP_MAX) {
            const char *pf = js_end(p2);
            int sn = (int)js_num(p2, pf, "season_number", -1.0);
            if (sn > 0) tNums[nTNum++] = sn;
            p2 = js_next(pf);
          } }

        pthread_mutex_unlock(&lock);
        free(body_text);
        // OUTSIDE THE LOCK on purpose: schedule_register writes to disk and has
        // its own lock. Holding this module's lock during a file write
        // would make drawing wait for the disk on the main thread.
        if (series2 && (agStatus[0] || agDataNext[0]))
          schedule_register(id, NULL, NULL, agStatus, agTemp, agEp, agNameEp,
                           agDataNext, agDataUlt);
        // TRAILER OF THE MOST RECENT SEASON, when the title has none
        // (#123). One extra GET only in that case; the season trailer belongs to the
        // series, not to an episode.
        if (ultTemp > 0 && requestStillCurrent(id)) {
          char *cs;
          urlVideos(url, sizeof url, 1, idT, ultTemp, key2, desc_tmdb_lang());
          cs = net_download(url, 15);
          if (cs) {
            VideoTmdb vt[EX_TRAILER_MAX];
            int nv = parseVideos(js_array(cs, NULL, "results"), 1,
                                      desc_tmdb_lang(), vt, EX_TRAILER_MAX);
            pthread_mutex_lock(&lock);
            if (!strcmp(id, idRequest) && !nTrailer) {
              publishTrailers(vt, nv);
            }
            pthread_mutex_unlock(&lock);
            free(cs);
          }
        }
      }
    }

    // TMDB EPISODE RATINGS — one request per season, like the web's
    // fetchEpisodeEnrichment. The votes go into temps[], filling in what
    // Trakt lacks (rating 0 or missing episode); the per-episode ratings row
    // does not need to know where they came from.
    if (series2 && settings_tmdb_eps() && idT > 0) {
      int sn[EX_TEMP_MAX], nsn = 0, t2;
      // Union of the seasons Trakt already gave with those TMDB declared.
      for (t2 = 0; t2 < nTemps && nsn < EX_TEMP_MAX; t2++)
        sn[nsn++] = temps[t2].number;
      for (t2 = 0; t2 < nTNum && nsn < EX_TEMP_MAX; t2++) {
        int k, has = 0;
        for (k = 0; k < nsn; k++) if (sn[k] == tNums[t2]) has = 1;
        if (!has) sn[nsn++] = tNums[t2];
      }
      for (t2 = 0; t2 < nsn; t2++) {
        // A season Trakt already gave COMPLETE (all episodes with a rating)
        // does not need a trip to TMDB — it was the longest tail of the chain:
        // a 12-season series made 12 GETs to fill no gap at all.
        { int t3, complete = 0, e3;
          pthread_mutex_lock(&lock);
          for (t3 = 0; t3 < nTemps; t3++)
            if (temps[t3].number == sn[t2]) break;
          if (t3 < nTemps && temps[t3].nEps > 0) {
            complete = 1;
            for (e3 = 0; e3 < temps[t3].nEps; e3++)
              if (!temps[t3].eps[e3].rating) { complete = 0; break; }
          }
          pthread_mutex_unlock(&lock);
          if (complete) continue; }
        snprintf(url, sizeof url,
                 "%s/tv/%ld/season/%d?api_key=%s&language=%s",
                 "https://api.themoviedb.org/3", idT, sn[t2], key2,
                 desc_tmdb_lang());
        body_text = net_download(url, 15);
        if (!body_text) continue;
        { struct { int ep, rating; } eps[EX_EP_MAX];
          int ne = 0;
          const char *p2 = js_array(body_text, NULL, "episodes");
          while (p2 && ne < EX_EP_MAX) {
            const char *pf = js_end(p2);
            int en = (int)js_num(p2, pf, "episode_number", -1.0);
            double r = js_num(p2, pf, "vote_average", 0.0);
            if (en > 0 && r > 0.0) {
              eps[ne].ep = en;
              eps[ne].rating = (int)(r * 10.0 + 0.5);
              ne++;
            }
            p2 = js_next(pf);
          }
          free(body_text);
          if (!ne) continue;
          pthread_mutex_lock(&lock);
          if (!strcmp(id, idRequest)) {
            int t3;
            for (t3 = 0; t3 < nTemps; t3++)
              if (temps[t3].number == sn[t2]) break;
            if (t3 == nTemps && nTemps < EX_TEMP_MAX) {
              temps[t3].number = sn[t2];
              temps[t3].nEps = 0;
              nTemps++;
            }
            if (t3 < nTemps) {
              int e2;
              for (e2 = 0; e2 < ne; e2++) {
                int k;
                for (k = 0; k < temps[t3].nEps; k++)
                  if (temps[t3].eps[k].ep == eps[e2].ep) break;
                if (k < temps[t3].nEps) {
                  // A Trakt rating of 0 gets TMDB's; a real rating
                  // stays — Trakt's reflects the community the app already uses.
                  if (!temps[t3].eps[k].rating)
                    temps[t3].eps[k].rating = eps[e2].rating;
                } else if (temps[t3].nEps < EX_EP_MAX) {
                  temps[t3].eps[k].ep = eps[e2].ep;
                  temps[t3].eps[k].rating = eps[e2].rating;
                  temps[t3].nEps++;
                }
              }
            }
          }
          pthread_mutex_unlock(&lock);
        }
      }
    }
    if (!series2 && settings_tmdb_col() && idCol > 0) {
      snprintf(url, sizeof url, "%s/collection/%ld?api_key=%s&language=%s",
               "https://api.themoviedb.org/3", idCol, key2, desc_tmdb_lang());
      body_text = net_download(url, 15);
      if (body_text) {
        struct { char t[120], a[8]; long id; } ach[EX_COL_MAX];
        int nc = 0;
        const char *p = js_array(body_text, NULL, "parts");
        while (p && nc < EX_COL_MAX) {
          const char *f = js_end(p);
          char data[16] = "";
          ach[nc].t[0] = ach[nc].a[0] = 0;
          js_text(p, f, "title", ach[nc].t, sizeof ach[nc].t);
          js_text(p, f, "release_date", data, sizeof data);
          if (strlen(data) >= 4) { memcpy(ach[nc].a, data, 4); ach[nc].a[4] = 0; }
          ach[nc].id = (long)js_num(p, f, "id", 0.0);
          if (ach[nc].t[0] && ach[nc].id > 0) nc++;
          p = js_next(f);
        }
        free(body_text);
        pthread_mutex_lock(&lock);
        if (!strcmp(id, idRequest)) {
          int k;
          snprintf(colName, sizeof colName, "%s", name_str);
          for (k = 0; k < nc; k++) {
            snprintf(col[k].title_text, sizeof col[k].title_text, "%s", ach[k].t);
            snprintf(col[k].year, sizeof col[k].year, "%s", ach[k].a);
            col[k].tmdb = ach[k].id;
          }
          nCol = nc;
        }
        pthread_mutex_unlock(&lock);
      }
    }
  }

  milestone(part == 0 ? "extras: parte trakt pronta" : part == 1 ? "extras: parte tmdb pronta" : "extras: partes prontas");
  // The two parts in series (no threads): the related titles come right here.
  if (part == 2) relatedEPublish(id, series2, hasTrakt);
  return NULL;
}

static void relatedEPublish(const char *id, int series2, int hasTrakt) {
  const char *cab[4];
  char aut[200], key2[140], url[200];
  const char *kind = series2 ? "shows" : "movies";
  char *body_text;
  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) hasTrakt = 0;
  // Related titles are optional and may cost one more trip. If the user
  // has already opened another title, don't even start.
  if (!requestStillCurrent(id)) return;

  // --- related ---
  // "More like this": when TMDB has already filled rel[] through the
  // recommendations append (tmdb_use_more_like_this), Trakt is not queried —
  // the web makes the same choice (TMDB first, Trakt as the leftover).
  // When the append failed or came back empty, Trakt answers as usual.
  if (nRel == 0 && hasTrakt)
  {
  snprintf(url, sizeof url,
           "https://api.trakt.tv/%s/%s/related?limit=%d&extended=images",
           kind, id, EX_REL_MAX);
  body_text = net_download_with(url, 15, cab);
  if (body_text) {
    struct { char t[120], a[8], i[16], po[200]; } found[EX_REL_MAX];
    int n = 0;
    // p+1 and not js_next: js_next takes the END of the previous element, and here
    // there is no previous one yet. With js_next the first item was skipped and, in a
    // three-item response, garbage was left over — both lists came back empty.
    const char *p = strchr(body_text, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_REL_MAX) {
      const char *f = js_end(p);
      double year;
      found[n].t[0] = found[n].i[0] = 0;
      js_text(p, f, "title", found[n].t, sizeof found[n].t);
      js_text(p, f, "imdb", found[n].i, sizeof found[n].i);
      // Searching for "poster" in the whole item grabs the WRONG field: Trakt sends
      // `"colors":{"poster":["#D8D5CB",...]}` BEFORE
      // `"images":{"poster":[...]}`, and the first version's log showed
      // `poster=https://#D8D5CB` — the average color of the art, not the art. The search
      // starts inside the `images` object.
      { const char *img = strstr(p, "\"images\"");
        const char *v = (img && img < f) ? js_array(img, f, "poster") : NULL;
        found[n].po[0] = 0;
        if (v && *v == '"') {
          const char *e = strchr(v + 1, '"');
          size_t k = e ? (size_t)(e - v - 1) : 0;
          // Trakt returns the path WITHOUT a scheme ("media.trakt.tv/..."); without
          // https the texture cache treats it as a local file and finds nothing.
          if (k > 0 && k + 9 < sizeof found[n].po) {
            memcpy(found[n].po, "https://", 8);
            memcpy(found[n].po + 8, v + 1, k);
            found[n].po[8 + k] = 0;
            // .webp OUT. MEASURED on the TV: this package's SDL_image has no WebP
            // and every Trakt poster arrives as `...jpg.webp` — 19 lines of
            // "decode falhou (Unsupported image format)" in a single startup, and
            // the symptom on screen was the empty card in the related titles, both on the
            // title page and at the end of playback.
            //
            // The server keeps the ORIGINAL under the same path without the suffix:
            // checked with curl, `...jpg.webp` returns image/webp and `...jpg`
            // returns image/jpeg of the same art bytes. Stripping five
            // characters costs less than shipping libwebp in the package.
            { size_t t = strlen(found[n].po);
              if (t > 5 && !strcmp(found[n].po + t - 5, ".webp"))
                found[n].po[t - 5] = 0; }
          }
        } }
      year = js_num(p, f, "year", 0.0);
      if (year > 1800.0) snprintf(found[n].a, sizeof found[n].a, "%d", (int)year);
      else found[n].a[0] = 0;
      if (found[n].t[0] && found[n].i[0]) n++;
      p = js_next(f);
    }
    free(body_text);
    pthread_mutex_lock(&lock);
    if (!strcmp(id, idRequest)) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(rel[k].title_text, sizeof rel[k].title_text, "%s", found[k].t);
        snprintf(rel[k].year, sizeof rel[k].year, "%s", found[k].a);
        snprintf(rel[k].imdb, sizeof rel[k].imdb, "%s", found[k].i);
        snprintf(rel[k].poster, sizeof rel[k].poster, "%s", found[k].po);
      }
      nRel = n;
    }
    pthread_mutex_unlock(&lock);
  }
  }

  { int k, q = 0;
    for (k = 0; k < EX_NSOURCES; k++) if (ratings[k]) q++;
    printf("[extras] %s -> ratings=%d/%d comments=%d rel=%d seasons=%d\n", id, q,
           EX_NSOURCES, nComment, nRel, nTemps); }
  printf("[extras] colecao \"%s\" -> %d | rel[0] poster=%s\n", colName, nCol,
         nRel ? rel[0].poster : "(none)"); fflush(stdout);
  fflush(stdout);
  milestone("extras: publicados");
}

// THE LOOP OF EACH PERMANENT THREAD. Waits for a new generation, does its part,
// marks it done; whoever closes the generation (both parts done and no newer
// one requested) does the related titles and releases `threadLive`.
static void *loopPart(void *arg) {
  int part = (int)(intptr_t)arg;
  pthread_mutex_lock(&lock);
  for (;;) {
    int g, series2, hasTrakt;
    char id[24];
    while (gerDone[part] == gerRequested) pthread_cond_wait(&cvWork, &lock);
    g = gerRequested;
    snprintf(id, sizeof id, "%s", idEmProgress);
    series2 = seriesEmProgress;
    pthread_mutex_unlock(&lock);
    fetch((void *)(intptr_t)part);
    pthread_mutex_lock(&lock);
    gerDone[part] = g;
    if (gerDone[0] == g && gerDone[1] == g && g == gerRequested) {
      pthread_mutex_unlock(&lock);
      { const char *cab[4]; char aut[200], key2[140];
        hasTrakt = trakt_headers(cab, aut, sizeof aut, key2, sizeof key2); }
      relatedEPublish(id, series2, hasTrakt);
      pthread_mutex_lock(&lock);
      if (g == gerRequested) threadLive = 0;
    }
  }
  return NULL;
}

// CLEARS WHAT THE SCREEN SHOWS, with the lock. It is what every new request does before
// fetching — and what a request that WILL NOT FETCH must also do.
static void resetPublished(void) {
  ratingTrakt = votesTrakt = nComment = nRel = nTemps = nCol = 0;
  colName[0] = 0;
  nTrailer = sheetDur = nStudio = 0;
  sheetStatus[0] = sheetCountries[0] = sheetCert[0] = sheetLanc[0] = 0;
  sheetLangOrig[0] = 0;
  agStatus[0] = agDataNext[0] = agDataUlt[0] = agNameEp[0] = 0;
  agTemp = agEp = 0;
  memset(watched2, 0, sizeof watched2);
  progressReady = nextT = nextE = 0;
  epsShown = epsWatched = 0;
  memset(ratings, 0, sizeof ratings);
}

// A title with no id these sources know: nothing to fetch, and NOTHING TO SHOW.
//
// ISSUE #60: "trailers of one movie show up on another; recommendations, studios
// and sheet too". A title with no imdb (own-catalog item, id "kitsu:",
// "xperience:"...) made this function return on the first line WITHOUT clearing what
// the previous title left published — and the detail page drew the trailers, the
// "More like this", the producers and the sheet of the movie opened before. With the thread
// still running, an empty idRequest makes each publishing block (strcmp with
// idRequest) refuse whatever arrives.
static void forgetRequest(void) {
  pthread_mutex_lock(&lock);
  idRequest[0] = 0;
  resetPublished();
  pthread_mutex_unlock(&lock);
}

// THE LAST TITLES' TABS, kept whole. Back from a title opened out of "More like
// this" returns to the page it came from (the trail in detail.c), and without
// this that page came back bare and filled in again over a second or two.
// Watched marks are not kept: the visit in between may have changed them. The
// network answers as always and overwrites this.
#define EX_KEPT_LIST(X) X(ratingTrakt) X(votesTrakt) X(nComment) X(comment) \
  X(nRel) X(rel) X(nTemps) X(temps) X(nCol) X(col) X(colName) \
  X(nTrailer) X(trailer) X(nStudio) X(studio) X(ratings) \
  X(sheetStatus) X(sheetCountries) X(sheetCert) X(sheetLanc) X(sheetLangOrig) X(sheetDur) \
  X(agStatus) X(agDataNext) X(agDataUlt) X(agNameEp) X(agTemp) X(agEp)
#define EX_KEPT_FIELD(v) char v##_[sizeof v];
#define EX_KEPT_SAVE(v)  memcpy(k->v##_, &v, sizeof v);
#define EX_KEPT_LOAD(v)  memcpy(&v, k->v##_, sizeof v);
#define EX_KEPT_MAX 6
typedef struct { char id[24]; int series2; unsigned use; EX_KEPT_LIST(EX_KEPT_FIELD) } ExKept;
static ExKept kept[EX_KEPT_MAX];
static unsigned keptClock;
// Both with the lock held.
static void keptSave(void) {
  ExKept *k = &kept[0];
  int i;
  if (!idRequest[0] || threadLive) return;   // half an answer is not worth keeping
  for (i = 0; i < EX_KEPT_MAX; i++) {
    if (!strcmp(kept[i].id, idRequest) && kept[i].series2 == seriesRequest) { k = &kept[i]; break; }
    if (kept[i].use < k->use) k = &kept[i];
  }
  snprintf(k->id, sizeof k->id, "%s", idRequest);
  k->series2 = seriesRequest;
  k->use = ++keptClock;
  EX_KEPT_LIST(EX_KEPT_SAVE)
}
static void keptLoad(void) {
  int i;
  for (i = 0; i < EX_KEPT_MAX; i++) {
    ExKept *k = &kept[i];
    if (!k->id[0] || strcmp(k->id, idRequest) || k->series2 != seriesRequest) continue;
    k->use = ++keptClock;
    EX_KEPT_LIST(EX_KEPT_LOAD)
    return;
  }
}

void extras_request(const char *imdb, int series2, long tmdbId) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) { forgetRequest(); return; }
  // With no online source there is nothing to fetch: Trakt supplies watched, rating,
  // comments and related in abundance; the TMDB key supplies the sheet,
  // producers and "More like this"; MDBList supplies the per-source ratings.
  // Before, the test was only trakt_active — and an account without Trakt lost even
  // what does not depend on it.
  if (!trakt_active() && !desc_key_tmdb()[0] &&
      !(mdbKey[0] && settings_mdblist_on())) { forgetRequest(); return; }
  // The catalog field may come with an episode ("tt9737326:2:1"), which is the
  // format source addons use. Trakt only knows the TITLE id —
  // with the suffix it answers 404 and the three tabs were empty for every series.
  dp = strchr(imdb, ':');
  if (dp) { size_t n = (size_t)(dp - imdb);
            if (n >= sizeof id) n = sizeof id - 1;
            memcpy(id, imdb, n); id[n] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  imdb = id;
  pthread_mutex_lock(&lock);
  // The same id with a DIFFERENT type is another request: a title of uncertain type
  // ("anime") opens as a movie and /meta resolves it as a series — then the extras
  // must be redone via /tv and /shows (detail.c re-requests).
  if (!strcmp(idRequest, imdb) && seriesRequest == series2) {
    pthread_mutex_unlock(&lock); return; }
  keptSave();
  snprintf(idRequest, sizeof idRequest, "%s", imdb);
  seriesRequest = series2;
  tmdbRequest = tmdbId;
  resetPublished();
  keptLoad();
  snprintf(idEmProgress, sizeof idEmProgress, "%s", imdb);
  seriesEmProgress = series2;
  tmdbEmProgress = tmdbId;
  if (!threadsReady) {
    pthread_t t;
    int k, ok = 1;
    for (k = 0; k < 2 && ok; k++)
      if (pthread_create(&t, NULL, loopPart, (void *)(intptr_t)k) == 0) pthread_detach(t);
      else ok = 0;
    threadsReady = ok ? 1 : -1;
  }
  threadLive = 1;
  gerRequested++;
  pthread_cond_broadcast(&cvWork);
  pthread_mutex_unlock(&lock);
  if (threadsReady < 0) {
    // No threads: the two parts in series on a throwaway thread, as before.
    if (pthread_create(&thread, NULL, fetch, (void *)(intptr_t)2) == 0) pthread_detach(thread);
    else { pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock); }
  }
}

int extras_rating_trakt(void)  { return ratingTrakt; }
int extras_votes_trakt(void) { return votesTrakt; }

int extras_n_comments(void) { return nComment; }
const char *extras_comment_user(int i) {
  return (i >= 0 && i < nComment) ? comment[i].user : "";
}
const char *extras_comment_text(int i) {
  return (i >= 0 && i < nComment) ? comment[i].text : "";
}
int extras_comment_likes(int i) {
  return (i >= 0 && i < nComment) ? comment[i].likes : 0;
}

// --- comentarios do EPISODIO --------------------------------------------------

static void *fetchEpComment(void *arg) {
  const char *cab[4];
  char aut[200], key2[140], url[260], show[24];
  char *body_text;
  int t, e;
  (void)arg;

  pthread_mutex_lock(&lock);
  snprintf(show, sizeof show, "%s", epShow);
  t = epPedTemp; e = epPedNum;
  pthread_mutex_unlock(&lock);

  if (!trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)) {
    pthread_mutex_lock(&lock); epThreadLive = 0; pthread_mutex_unlock(&lock);
    return NULL;
  }
  snprintf(url, sizeof url,
           "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/comments/likes?limit=%d",
           show, t, e, EX_COMMENT_MAX);
  body_text = net_download_with(url, 12, cab);
  if (body_text) {
    struct { char u[40]; char t[420]; int c; int rating; } found[EX_COMMENT_MAX];
    int n = 0;
    // p+1 and not js_next, for the same reason as the series list: there is no
    // previous element yet to start from.
    const char *p = strchr(body_text, '[');
    p = p ? p + 1 : NULL;
    while (p && n < EX_COMMENT_MAX) {
      const char *f = js_end(p);
      found[n].u[0] = found[n].t[0] = 0;
      js_text(p, f, "comment", found[n].t, sizeof found[n].t);
      js_text(p, f, "username", found[n].u, sizeof found[n].u);
      found[n].c = (int)js_num(p, f, "likes", 0.0);
      found[n].rating = (int)js_num(p, f, "user_rating", 0.0);
      inALine(found[n].t);
      if (found[n].t[0]) n++;
      p = js_next(f);
    }
    free(body_text);
    pthread_mutex_lock(&lock);
    // Only publish if the owner is still on the same episode: switching episodes
    // while this comes back would make the old list appear under the new label.
    if (t == epPedTemp && e == epPedNum) {
      int k;
      for (k = 0; k < n; k++) {
        snprintf(commentEp[k].user, sizeof commentEp[k].user, "%s", found[k].u);
        snprintf(commentEp[k].text, sizeof commentEp[k].text, "%s", found[k].t);
        commentEp[k].likes = found[k].c;
        commentEp[k].rating = found[k].rating;
      }
      nCommentEp = n;
      epTempCurrent = t; epNumCurrent = e;
    }
    pthread_mutex_unlock(&lock);
  } else {
    // Failed: mark the episode as answered (empty list) for the same
    // reason as the test in extras_request_comments_ep — otherwise it would be a
    // request per frame until the network came back.
    pthread_mutex_lock(&lock);
    if (t == epPedTemp && e == epPedNum) { epTempCurrent = t; epNumCurrent = e; }
    pthread_mutex_unlock(&lock);
  }
  pthread_mutex_lock(&lock); epThreadLive = 0; pthread_mutex_unlock(&lock);
  return NULL;
}

void extras_request_comments_ep(const char *imdbSeries, int season, int episode2) {
  pthread_t f;
  if (!imdbSeries || !imdbSeries[0] || season <= 0 || episode2 <= 0) return;
  pthread_mutex_lock(&lock);
  // Same episode already loaded (or in flight): don't repeat the trip.
  // Without the `nCommentEp > 0` that used to be here: an episode with NO comments
  // (t/e published, empty list) was requested again on every frame, one thread
  // per frame against Trakt, for as long as focus stayed on the section.
  if (epThreadLive || (season == epTempCurrent && episode2 == epNumCurrent)) {
    pthread_mutex_unlock(&lock);
    return;
  }
  // The id may come as "tt123:2:4" from the episode list; Trakt wants only the
  // series.
  { const char *dp;
    snprintf(epShow, sizeof epShow, "%s", imdbSeries);
    dp = strchr(epShow, ':');
    if (dp) *(char *)dp = 0; }
  epPedTemp = season; epPedNum = episode2;
  nCommentEp = 0;                 // clear: the old list belongs to another episode
  epTempCurrent = epNumCurrent = 0;
  epThreadLive = 1;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&f, NULL, fetchEpComment, NULL) != 0) {
    pthread_mutex_lock(&lock); epThreadLive = 0; pthread_mutex_unlock(&lock);
  } else {
    pthread_detach(f);
  }
}

int extras_n_comments_ep(void) { return nCommentEp; }
int extras_comments_ep_loading(void) { return epThreadLive; }

// The extras thread is still running. It separates "hasn't arrived yet" from
// "there are none", which are the same empty list — without it the movie page showed
// a hole where the recommendations will go, until they arrived.
int extras_loading(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = threadLive;
  pthread_mutex_unlock(&lock);
  return v;
}
const char *extras_comment_ep_user(int i) {
  return (i >= 0 && i < nCommentEp) ? commentEp[i].user : "";
}
const char *extras_comment_ep_text(int i) {
  return (i >= 0 && i < nCommentEp) ? commentEp[i].text : "";
}
int extras_comment_ep_likes(int i) {
  return (i >= 0 && i < nCommentEp) ? commentEp[i].likes : 0;
}
int extras_comment_ep_rating(int i) {
  return (i >= 0 && i < nCommentEp) ? commentEp[i].rating : 0;
}

int extras_comment_rating(int i) {
  return (i >= 0 && i < nComment) ? comment[i].rating : 0;
}

const char *extras_sheet_status(void)        { return sheetStatus; }
const char *extras_schedule_status(void)       { return agStatus; }
const char *extras_schedule_data(void)         { return agDataNext; }
const char *extras_schedule_data_last(void)  { return agDataUlt; }
const char *extras_schedule_name_ep(void)      { return agNameEp; }
int         extras_schedule_season(void)    { return agTemp; }
int         extras_schedule_episode(void)     { return agEp; }
int         extras_sheet_duration(void)       { return sheetDur; }
const char *extras_sheet_countries(void)        { return sheetCountries; }
const char *extras_sheet_rating(void) { return sheetCert; }
const char *extras_sheet_release(void)    { return sheetLanc; }

int extras_n_trailers(void) { return nTrailer; }
const char *extras_trailer_yt(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].yt : "";
}
const char *extras_trailer_name(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].name_str : "";
}
const char *extras_trailer_thumbnail(int i) {
  return (i >= 0 && i < nTrailer) ? trailer[i].mini : "";
}

static void normalizeHeroId(const char *imdb, char *dst, size_t cap) {
  const char *p;
  size_t n;
  if (!dst || !cap) return;
  dst[0] = 0;
  if (!imdb || imdb[0] != 't' || !strncmp(imdb, "tmdb:", 5)) return;
  p = strchr(imdb, ':');
  n = p ? (size_t)(p - imdb) : strlen(imdb);
  if (n >= cap) n = cap - 1;
  memcpy(dst, imdb, n);
  dst[n] = 0;
}

// The response is the same selection (and the same order) used by the page's
// extras: parseVideos. The hero only stores the id.
static int parseHeroVideos(const char *body_text, int series2, const char *lang,
                             HeroTrailer *out2) {
  VideoTmdb v[EX_TRAILER_MAX];
  int n, i;
  if (!body_text || !out2) return 0;
  n = parseVideos(js_array(body_text, NULL, "results"), series2, lang, v, EX_TRAILER_MAX);
  for (i = 0; i < n; i++) snprintf(out2[i].yt, sizeof out2[i].yt, "%s", v[i].yt);
  return n;
}

#ifdef NUVIO_TRAILER_TEST
// Small test hook for the parser used by the real worker. The normal target
// does not export this helper; the harness compiles with NUVIO_TRAILER_TEST and so
// exercises the same site/type/key filter without simulating the JSON in JavaScript.
int extras_hero_trailer_parse(const char *body_text, char *dst, unsigned cap) {
  HeroTrailer found[EX_TRAILER_MAX];
  int n = parseHeroVideos(body_text, 0, "", found);
  if (dst && cap) {
    dst[0] = 0;
    if (n > 0) snprintf(dst, cap, "%s", found[0].yt);
  }
  return n;
}
int extras_test_hero_series(const char *body_text, const char *lang, char *dst, unsigned cap) {
  HeroTrailer found[EX_TRAILER_MAX];
  int n = parseHeroVideos(body_text, 1, lang, found);
  dst[0] = 0;
  if (n > 0) snprintf(dst, cap, "%s", found[0].yt);
  return n;
}
void extras_test_url_hero(char *dst, unsigned cap, int series2, long id, const char *lang) {
  urlVideos(dst, cap, series2, id, 0, "K", lang);
}
#endif

static void *loopHeroTrailer(void *ignored) {
  (void)ignored;
  for (;;) {
    char id[24], key2[140], url[640];
    int series2;
    long tmdb;
    unsigned long ger;
    HeroTrailer found[EX_TRAILER_MAX];
    int n = 0;
    pthread_mutex_lock(&heroTrailerLock);
    while (heroTrailerExecuted == heroTrailerGer)
      pthread_cond_wait(&heroTrailerCv, &heroTrailerLock);
    ger = heroTrailerGer;
    snprintf(id, sizeof id, "%s", heroTrailerRequest);
    series2 = heroTrailerSeries;
    tmdb = heroTrailerTmdb;
    heroTrailerExecuted = ger;
    pthread_mutex_unlock(&heroTrailerLock);

    snprintf(key2, sizeof key2, "%s", desc_key_tmdb());
    if (key2[0]) {
      long idT = tmdb;
      if (idT <= 0) {
        snprintf(url, sizeof url,
                 "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id",
                 id, key2);
        { char *body_text = net_download(url, 4);
          if (body_text) {
            const char *v = js_array(body_text, NULL, series2 ? "tv_results" : "movie_results");
            if (v) idT = (long)js_num(v, js_end(v), "id", 0.0);
            free(body_text);
          } }
      }
      if (idT > 0) {
        urlVideos(url, sizeof url, series2, idT, 0, key2, desc_tmdb_lang());
        { char *body_text = net_download(url, 4);
          if (body_text) {
            n = parseHeroVideos(body_text, series2, desc_tmdb_lang(), found);
            free(body_text);
          } }
      }
    }

    pthread_mutex_lock(&heroTrailerLock);
    // The person may have changed the featured title during net_download. In that case
    // do not publish even an empty result: the new request keeps being
    // processed in the next cycle of the same thread.
    if (ger == heroTrailerGer && !strcmp(id, heroTrailerRequest)) {
      int i;
      nHeroTrailer = n;
      for (i = 0; i < n; i++) heroTrailer[i] = found[i];
      heroTrailerLive = 0;
    }
    pthread_mutex_unlock(&heroTrailerLock);
  }
  return NULL;
}

void extras_hero_trailer_request(const char *imdb, int series2, long tmdbId) {
  char id[24];
  time_t now = time(NULL);
  normalizeHeroId(imdb, id, sizeof id);
  if (!id[0] || !desc_key_tmdb()[0] || !settings_tmdb_trailers()) return;
  pthread_mutex_lock(&heroTrailerLock);
  if (!strcmp(heroTrailerRequest, id) && heroTrailerSeries == series2 &&
      heroTrailerTmdb == tmdbId) {
    if (heroTrailerLive || nHeroTrailer > 0 ||
        now - heroTrailerAttemptEm < HERO_TRAILER_RETRY_S) {
      pthread_mutex_unlock(&heroTrailerLock);
      return;
    }
  } else {
    heroTrailerAttempts = 0;
  }
  snprintf(heroTrailerRequest, sizeof heroTrailerRequest, "%s", id);
  heroTrailerSeries = series2;
  heroTrailerTmdb = tmdbId;
  nHeroTrailer = 0;
  heroTrailerLive = 1;
  heroTrailerAttempts++;
  heroTrailerAttemptEm = now;
  heroTrailerGer++;
  if (!heroTrailerThread_) {
    if (pthread_create(&heroTrailerThread, NULL, loopHeroTrailer, NULL) == 0) {
      pthread_detach(heroTrailerThread);
      heroTrailerThread_ = 1;
    } else {
      heroTrailerLive = 0;
      pthread_mutex_unlock(&heroTrailerLock);
      return;
    }
  }
  pthread_cond_signal(&heroTrailerCv);
  pthread_mutex_unlock(&heroTrailerLock);
}

int extras_hero_trailer_get(const char *imdb, char *dst, unsigned cap) {
  char id[24];
  int ok = 0;
  if (dst && cap) dst[0] = 0;
  normalizeHeroId(imdb, id, sizeof id);
  if (!id[0] || !dst || cap < 2) return 0;
  pthread_mutex_lock(&heroTrailerLock);
  if (!strcmp(heroTrailerRequest, id) && !heroTrailerLive &&
      heroTrailerExecuted == heroTrailerGer && nHeroTrailer > 0) {
    snprintf(dst, cap, "%s", heroTrailer[0].yt);
    ok = 1;
  }
  pthread_mutex_unlock(&heroTrailerLock);
  return ok;
}

// Opens the trailer in the platform's native app. The app has no embedded
// YouTube player; instead of promising and not delivering, it hands the video to the
// component each platform already has: the webOS browser (via luna-send)
// or the desktop browser (open). On Samsung, nothing (see below).
void extras_trailer_open(int i) {
  const char *yt = extras_trailer_yt(i);
  if (!yt[0]) return;
  char url[128];
  snprintf(url, sizeof url, "https://www.youtube.com/watch?v=%s", yt);
#if defined(__EMSCRIPTEN__)
  // SAMSUNG: no longer opens anything (#136). On the wgt, window.open replaced the
  // app's own page with youtube.com/watch — the video played, but
  // Back had no Nuvio left to go back to. The Samsung trailer
  // plays inside the app (detail.c, SEC_TRAILERS); reaching here is a defect
  // of the caller, and gets logged.
  printf("[trailer] extras_trailer_open on Samsung ignored (%s)\n", url);
  fflush(stdout);
#elif defined(__ANDROID__)
  SDL_OpenURL(url);
#elif defined(__APPLE__)
  char cmd[160];
  snprintf(cmd, sizeof cmd, "open '%s'", url);
  system(cmd);
#else
  // webOS: luna-send launches the browser with the URL. The app runs as root and
  // /usr/bin/luna-send is accessible inside the jail.
  char cmd[512];
  snprintf(cmd, sizeof cmd,
    "luna-send -n 1 luna://com.webos.applicationManager/launch "
    "'{\"id\":\"com.webos.app.browser\",\"params\":{\"target\":\"%s\"}}'",
    url);
  system(cmd);
#endif
}

const char *extras_collection_name(void) { return colName; }
int extras_n_collection(void) { return nCol; }
const char *extras_collection_title(int i) {
  return (i >= 0 && i < nCol) ? col[i].title_text : "";
}
const char *extras_collection_year(int i) {
  return (i >= 0 && i < nCol) ? col[i].year : "";
}
long extras_collection_tmdb(int i) { return (i >= 0 && i < nCol) ? col[i].tmdb : 0; }

// PRODUCERS/NETWORKS — see the declaration of `estudio` up above.
int extras_n_studios(void) { return nStudio; }
// The original language of the title that is in the sheet, or "" when unknown.
const char *extras_lang_original(void) { return sheetLangOrig; }

const char *extras_studio_name(int i) {
  return (i >= 0 && i < nStudio) ? studio[i].name_str : "";
}
const char *extras_studio_logo(int i) {
  return (i >= 0 && i < nStudio) ? studio[i].logo : "";
}
long extras_studio_tmdb(int i) {
  return (i >= 0 && i < nStudio) ? studio[i].tmdb : 0;
}
int extras_studio_net(int i) {
  return (i >= 0 && i < nStudio) ? studio[i].net : 0;
}

int extras_n_seasons(void) { return nTemps; }
int extras_season_number(int t) {
  return (t >= 0 && t < nTemps) ? temps[t].number : 0;
}
int extras_n_eps(int t) { return (t >= 0 && t < nTemps) ? temps[t].nEps : 0; }
int extras_ep_number(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].ep : 0;
}
int extras_ep_rating(int t, int i) {
  return (t >= 0 && t < nTemps && i >= 0 && i < temps[t].nEps) ? temps[t].eps[i].rating : 0;
}

int extras_n_related(void) { return nRel; }
const char *extras_related_title(int i) {
  return (i >= 0 && i < nRel) ? rel[i].title_text : "";
}
const char *extras_related_year(int i) {
  return (i >= 0 && i < nRel) ? rel[i].year : "";
}
const char *extras_related_imdb(int i) {
  return (i >= 0 && i < nRel) ? rel[i].imdb : "";
}
const char *extras_related_poster(int i) {
  return (i >= 0 && i < nRel) ? rel[i].poster : "";
}

int extras_ep_watched(int season, int episode2) {
  if (season < 0 || season >= EX_VIS_T) return 0;
  if (episode2 < 0 || episode2 >= EX_VIS_E) return 0;
  pthread_mutex_lock(&lock);
  int watched = watched2[season][episode2];
  pthread_mutex_unlock(&lock);
  return watched;
}

int extras_progress_ready(void) {
  pthread_mutex_lock(&lock);
  int ready = progressReady;
  pthread_mutex_unlock(&lock);
  return ready;
}
// Returns 1 only when the history arrived AND the series has an aired episode. Zero
// aired is not "0% watched": it is a series that has not premiered yet, and 0% there would be
// a statement about nothing.
int extras_progress_series(int *watchedEp, int *shown) {
  int ready, v, e;
  pthread_mutex_lock(&lock);
  ready = progressReady; v = epsWatched; e = epsShown;
  pthread_mutex_unlock(&lock);
  if (!ready || e <= 0) return 0;
  if (v > e) v = e;      // Trakt counts rewatches; the percentage does not exceed 100
  if (watchedEp) *watchedEp = v;
  if (shown) *shown = e;
  return 1;
}

int extras_next_episode(int *t, int *e) {
  pthread_mutex_lock(&lock);
  int ok = progressReady && nextT > 0 && nextE > 0;
  if (ok) { *t = nextT; *e = nextE; }
  pthread_mutex_unlock(&lock);
  return ok;
}
