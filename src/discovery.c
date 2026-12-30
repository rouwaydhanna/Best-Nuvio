#include "watch_service.h"
#include "discovery.h"
#include "lang.h"
#include "settings.h"
#include "cat_order.h"
#include "cat_quota.h"
#include "rows.h"
#include "home_state.h"
#include "session.h"
#include "profiles.h"
#include "collections.h"
#include "milestone.h"
#include <SDL2/SDL.h>
#include "catalog.h"
#include "series_alias.h"
#include "addons.h"
#include "net.h"
#include "cloud.h"
#include "cw_order.h"
#include "js.h"
#include "air_date.h"
#include "trakt.h"
#include "simkl.h"
#include "progress.h"
#include "art_fallback.h"
#include "art_metahub.h"
#include <stdint.h>   /* uintptr_t: a geracao viaja no argumento do fio */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#define CINEMETA "https://v3-cinemeta.strem.io"
#define TMDB     "https://api.themoviedb.org/3"

// "2026-07-29" -> "July 29, 2026". The web's format, which uses
// `toLocaleDateString(undefined, {month:"long", day:"numeric", year:"numeric"})`
// (metaDetailsScreen.js:1387); the numeric format that was here before was the
// port's invention. Input that doesn't match the ISO pattern comes out as it
// came, not
// empty: better to show the raw date than swallow the data.
static pthread_mutex_t lancLock = PTHREAD_MUTEX_INITIALIZER;
static char lancImdb[64], lancData[16];
void desc_release(const char *imdb, char *dst, size_t size) {
  char base[64];
  if (!dst || !size) return;
  dst[0] = 0;
  if (!imdb || !imdb[0]) return;
  snprintf(base, sizeof base, "%s", imdb);
  { char *dp = strchr(base, ':'); if (dp) *dp = 0; }
  pthread_mutex_lock(&lancLock);
  if (!strcmp(base, lancImdb)) snprintf(dst, size, "%s", lancData);
  pthread_mutex_unlock(&lancLock);
}

void desc_data_long(const char *iso, char *dst, size_t size) {
  static const char *MONTH[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (!iso || !dst || size == 0) { if (dst && size) dst[0] = 0; return; }
  if (strlen(iso) >= 10 && iso[4] == '-') {
    int month = (iso[5] - '0') * 10 + (iso[6] - '0');
    int day = (iso[8] - '0') * 10 + (iso[9] - '0');
    if (month >= 1 && month <= 12) {
      snprintf(dst, size, i18n("%d %s %c%c%c%c"),
               day, i18n(MONTH[month - 1]), iso[0], iso[1], iso[2], iso[3]);
      return;
    }
    snprintf(dst, size, "%c%c%c%c", iso[0], iso[1], iso[2], iso[3]);
    return;
  }
  snprintf(dst, size, "%s", iso);
}


// TMDB key, in art/tmdb.txt. The owner's SECRET (came from the web app's
// dist/nuvio.env.js) — don't commit. Without it the cast stays names only.
static char tmdbKey[64];
static char dirArtDesc[512];

void desc_tmdb_set(const char *key2) {
  if (!key2 || !*key2) return;
  // Every call here is API v3 (?api_key=). The account may carry a v4 token
  // (JWT "eyJ...", ~200 characters): put in api_key it gives 401 on everything
  // — MEASURED on the TV — and doesn't even fit in the field. The package key
  // stays.
  if (strlen(key2) != 32 || !strncmp(key2, "eyJ", 3)) { printf("[desc] tmdb: account key is not v3, ignored\n"); return; }
  snprintf(tmdbKey, sizeof tmdbKey, "%s", key2);
  printf("[desc] tmdb: account key\n");
  fflush(stdout);
}

void desc_tmdb(const char *dirArt) {
  char path_str[600];
  FILE *f;
  snprintf(dirArtDesc, sizeof dirArtDesc, "%s", dirArt ? dirArt : ".");
  // The PACKAGE key, as the web does (local.properties' TMDB_API_KEY becomes
  // config.js in the build). Without it, whoever didn't store their own key in
  // the account got no cast, info, collection or ratings — and almost nobody
  // stores one. The account's, when present, still wins (desc_tmdb_set comes
  // later).
#ifdef NV_TMDB_API_KEY
  if (!tmdbKey[0] && sizeof(NV_TMDB_API_KEY) > 1) { snprintf(tmdbKey, sizeof tmdbKey, "%s", NV_TMDB_API_KEY); printf("[desc] tmdb: package key\n"); }
#endif
  snprintf(path_str, sizeof path_str, "%s/tmdb.txt", dirArt ? dirArt : ".");
  f = fopen(path_str, "r");
  if (!f) return;
  if (fgets(tmdbKey, sizeof tmdbKey, f)) {
    char *end_pos = tmdbKey + strlen(tmdbKey);
    while (end_pos > tmdbKey && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
  }
  fclose(f);
  printf("[desc] tmdb %s\n", tmdbKey[0] ? "ok" : "missing");
}

// TMDB's SINGLE GATE. Every request to api.themoviedb.org goes through here, so
// the account's "tmdb_enabled" (Settings -> Integrations) cuts EVERYTHING at
// once — cast with photos, info, trailers, collection, see-all collection
// sources — without each consumer asking again. "" makes every key `if` drop
// out.
const char *desc_key_tmdb(void) {
  return settings_tmdb_on() ? tmdbKey : "";
}
// THE ART FALLBACK IS NOT AN INTEGRATION (#67, 20/09/2026): the "TMDB" setting
// turns on cast, info, ratings — enrichment. The fallback only fetches the SAME
// image metahub didn't deliver, and people coming from the web app have that
// setting off by default (there it's opt-in): with the fallback behind the
// setting, the reporter's library still had no posters after 1.3.2. Raw key,
// not through the setting.
const char *desc_key_tmdb_fallback(void) { return tmdbKey; }

// strstr that does NOT go past `fim`. The BR region object ends before the
// other regions in TMDB's answer; looking for rent/buy in the whole body would
// pick another region's provider when BR had none.
// Genre name in Portuguese. Cinemeta ALWAYS returns genres in English, and they
// showed raw in a Portuguese UI — "Filme · Action · Adventure" next to a
// translated "Programa de TV". It's not taste: it's an i18n bug visible on
// every row and every detail page.
//
// A table and not a lookup: Stremio's genre set is closed and small, and a
// network trip per title to translate two words would be absurd. A genre
// outside the table comes out as it came — English is better than a hole.
const char *desc_genre_pt(const char *g) {
  // English UI: Cinemeta's genre IS already English, and translating to
  // Portuguese only to have no way back would be the bug in reverse.
  if (settings_lang_english()) return g;
  static const struct { const char *en, *pt; } T[] = {
    { "Action",      "Action" },          { "Adventure",   "Adventure" },
    { "Animation",   "Animation" },      { "Biography",   "Biography" },
    { "Comedy",      "Comedy" },       { "Crime",       "Crime" },
    { "Documentary", "Documentary" },  { "Drama",       "Drama" },
    { "Family",      "Family" },       { "Fantasy",     "Fantasy" },
    { "Film-Noir",   "Noir" },          { "Game-Show",   "Game show" },
    { "History",     "History" },      { "Horror",      "Horror" },
    { "Music",       "Music" },        { "Musical",     "Musical" },
    { "Mystery",     "Mystery" },      { "News",        "News" },
    { "Reality-TV",  "Reality" },       { "Romance",     "Romance" },
    { "Sci-Fi",      "Science Fiction" },
    { "Science Fiction", "Science Fiction" },
    { "Short",       "Short" },         { "Sport",       "Sport" },
    { "Talk-Show",   "Talk show" },     { "Thriller",    "Thriller" },
    { "War",         "War" },        { "Western",     "Western" },
    { "Kids",        "Kids" },      { "Soap",        "Novela" },
    { "Adult",       "Adulto" },
  };
  size_t i;
  if (!g || !*g) return "";
  for (i = 0; i < sizeof T / sizeof *T; i++)
    if (!strcasecmp(g, T[i].en)) return T[i].pt;
  return g;
}

static const char *until(const char *ini, const char *end_pos, const char *needle) {
  size_t n = strlen(needle);
  for (; ini && ini + n <= end_pos; ini++)
    if (*ini == needle[0] && memcmp(ini, needle, n) == 0) return ini;
  return NULL;
}

// The texture decoder only handles raster (png/jpg/webp/gif); an .svg path
// downloads and dies with "answer is not an image". The suffix is enough: TMDB
// and addons send a clean file name, without a query.
static int ehSvg(const char *s) {
  size_t n = s ? strlen(s) : 0;
  return n > 4 && !strcmp(s + n - 4, ".svg");
}

// First provider of the `chave` array within [ini,fim): name and logo in TMDB's
// w92 format. flatrate/rent/buy are provider arrays; the first is the main one
// in practice (TMDB orders by local relevance).
static int providerBetween(const char *ini, const char *end_pos, const char *key2,
                         char *name_str, size_t nName, char *logo, size_t nLogo) {
  const char *k = until(ini, end_pos, key2);
  const char *item = k ? strchr(k, '{') : NULL;
  if (!item || item >= end_pos) return 0;
  const char *fi = js_end(item);
  if (fi > end_pos) fi = end_pos;
  char path_str[128] = "";
  if (!js_text(item, fi, "provider_name", name_str, nName)) return 0;
  if (js_text(item, fi, "logo_path", path_str, sizeof path_str) &&
      path_str[0] == '/' && !ehSvg(path_str))
    snprintf(logo, nLogo, "https://image.tmdb.org/t/p/w92%s", path_str);
  return 1;
}

// CAST PHOTOS ARE ART, NOT ENRICHMENT (Roro, 2026-12-08: no cast pictures on
// the title page or in the player). The full TMDB credits path below only ran
// with the TMDB integration AND its "Cast" option on, which accounts coming
// from the web app have off, so every cast row was a placeholder icon. Like
// the art fallback (desc_key_tmdb_fallback), the photo is fetched anyway and
// attached by NAME to the people the catalog already listed: no new names, no
// reordering, and the character name only where the catalog had none.
// HTML entities in names ("Ed O&apos;Neill": Cinemeta's cast comes
// HTML-escaped). Decodes the named ones people's names use and numeric
// &#NN; / &#xHH; (as UTF-8), in place. Anything else stays as written.
// Names compared for the photo match: entities decoded, case and the
// apostrophe/period/hyphen/space differences TMDB and Cinemeta disagree on
// ("O'Neill" vs "O’Neill", "J.K." vs "J. K.") ignored. ASCII letters only
// fold case; accented bytes must match, which they do between the two.
static void keyName(const char *name_str, char *out, size_t size) {
  char tmp[128];
  size_t k = 0;
  const unsigned char *p;
  snprintf(tmp, sizeof tmp, "%s", name_str);
  desc_undo_entities(tmp);
  for (p = (const unsigned char *)tmp; *p && k + 1 < size; p++) {
    if (*p == '\'' || *p == '.' || *p == '-' || *p == ' ') continue;
    if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x98 || p[2] == 0x99)) { p += 2; continue; }  // ‘ ’
    out[k++] = (char)(*p < 0x80 ? tolower(*p) : *p);
  }
  out[k] = 0;
}

void desc_match_photos_by_name(CatItem *d, const char *body_text) {
  const char *p = js_array(body_text, NULL, "cast");
  int matched = 0, new_ones = 0, k;
  for (k = 0; k < d->nCast; k++) desc_undo_entities(d->cast[k].name_str);
  while (p) {
    const char *f = js_end(p);
    char name_str[64] = "", role[64] = "", path_str[128] = "", cn[64], ck[64];
    js_text(p, f, "name", name_str, sizeof name_str);
    keyName(name_str, cn, sizeof cn);
    for (k = 0; name_str[0] && k < d->nCast; k++) {
      keyName(d->cast[k].name_str, ck, sizeof ck);
      if (strcmp(ck, cn)) continue;
      if (!d->cast[k].photo[0] &&
          js_text(p, f, "profile_path", path_str, sizeof path_str) && path_str[0] == '/') {
        snprintf(d->cast[k].photo, sizeof d->cast[k].photo,
                 "https://image.tmdb.org/t/p/w185%s", path_str);
        matched++;
      }
      if (!d->cast[k].role[0] && js_text(p, f, "character", role, sizeof role))
        snprintf(d->cast[k].role, sizeof d->cast[k].role, "%s", role);
      if (!d->cast[k].tmdb) d->cast[k].tmdb = (long)js_num(p, f, "id", 0.0);
      break;
    }
    // Not in the catalog's short list (Cinemeta stops at 3-5 names): a new
    // person, in TMDB's billing order, up to the array's size.
    if (name_str[0] && k == d->nCast && d->nCast < CAT_CAST_MAX) {
      CatItem *e = d;
      int n = e->nCast;
      memset(&e->cast[n], 0, sizeof e->cast[n]);
      snprintf(e->cast[n].name_str, sizeof e->cast[n].name_str, "%s", name_str);
      if (js_text(p, f, "character", role, sizeof role))
        snprintf(e->cast[n].role, sizeof e->cast[n].role, "%s", role);
      if (js_text(p, f, "profile_path", path_str, sizeof path_str) && path_str[0] == '/')
        snprintf(e->cast[n].photo, sizeof e->cast[n].photo, "https://image.tmdb.org/t/p/w185%s", path_str);
      e->cast[n].tmdb = (long)js_num(p, f, "id", 0.0);
      e->nCast++; new_ones++;
    }
    p = js_next(f);
  }
  printf("[cast] %d photos matched by name, %d names from TMDB\n", matched, new_ones);
}

static void photosSoByName(CatItem *d, const char *imdbSeries, int series2, long idTmdb) {
  const char *key2 = desc_key_tmdb_fallback();
  char url[400], *body_text;
  if (!key2[0]) return;
  if (!idTmdb && !strncmp(imdbSeries, "tt", 2)) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             TMDB, imdbSeries, key2);
    body_text = net_download(url, 20);
    if (!body_text) return;
    { const char *p = js_array(body_text, NULL, series2 ? "tv_results" : "movie_results");
      if (p) idTmdb = (long)js_num(p, js_end(p), "id", 0); }
    free(body_text);
  }
  if (!idTmdb) return;
  d->tmdb = idTmdb;
  // Series: aggregate_credits covers every season's regulars; plain credits
  // is only the latest season, and a name from season 1 would find nobody.
  snprintf(url, sizeof url, "%s/%s/%ld/%s?api_key=%s", TMDB, series2 ? "tv" : "movie",
           idTmdb, series2 ? "aggregate_credits" : "credits", key2);
  body_text = net_download(url, 20);
  if (body_text) { desc_match_photos_by_name(d, body_text); free(body_text); }
}

// Fills the cast's photo and character. Cinemeta gives only the NAME; the
// character and portrait come from TMDB, which needs two trips: find its id
// from the IMDb id and only then ask for the credits.
// AN EMPTY CAST STILL ASKS (Roro, 2026-12-23: no cast on "Ray Gunn"). Cinemeta's
// entry for a new film may be the stub from when it was announced, with
// `cast: []`, and TMDB already has everybody: the whole list then comes from there.
static void photosOfCast(CatItem *d, const char *imdbSeries, int series2) {
  char url[400], *body_text;
  const char *key2;
  long idTmdb = 0;
  char logoBefore[512];
  logoBefore[0] = 0;
  if (d->logo[0]) snprintf(logoBefore, sizeof logoBefore, "%s", d->logo);
  for (int k = 0; k < d->nCast; k++) desc_undo_entities(d->cast[k].name_str);
  key2 = desc_key_tmdb();            // "" with the integration off
  if (!key2[0]) { photosSoByName(d, imdbSeries, series2, d->tmdb); return; }
  idTmdb = d->tmdb;
  if (!idTmdb) {
    snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id",
             TMDB, imdbSeries, key2);
    body_text = net_download(url, 20);
    if (!body_text) return;
    { const char *vet = series2 ? "tv_results" : "movie_results";
      const char *p = js_array(body_text, NULL, vet);
      if (p) idTmdb = (long)js_num(p, js_end(p), "id", 0); }
    free(body_text);
  }
  if (!idTmdb) return;
  d->tmdb = idTmdb;

  // TITLE AND SYNOPSIS IN THE UI LANGUAGE.
  //
  // The title the screen showed came from the addon CATALOG — Cinemeta and
  // friends answer in English and have no language parameter. So: the app in
  // Portuguese, with TMDB set to Portuguese, showed "Motor City" and the
  // synopsis in English, and no setting could change it because there was no
  // path. That's issue #8. Here there is one: the TMDB id was just resolved
  // above, so localizing costs ONE more request in a function that already does
  // three — and it runs once per title OPENED, on its own thread, not per Home
  // card.
  //
  // js_text_root and not js_text: in a /tv answer "name" appears inside
  // created_by[], genres[], networks[] and seasons[], and the first ones come
  // BEFORE the root "name" in the order TMDB emits — the raw read would bring a
  // GENRE instead of the series title. Same with "overview" and the seasons.
  //
  // AN EMPTY FIELD DOESN'T REPLACE: TMDB answers 200 with "" in title and
  // synopsis when nobody translated that movie, and swapping English for empty
  // would leave the screen WITHOUT a title. A missing translation keeps showing
  // the original, which is the honest behaviour.
  // "Title and synopsis" is `tmdb_use_basic_info`: off, the text stays the
  // addon catalog's — and the cast (just below) follows `tmdb_use_credits`.
  // "Localized art" (`tmdb_use_artwork`) comes in the SAME request via
  // append_to_response=images: the title logo in the configured language
  // replaces the catalog's, which is almost always Cinemeta's English one.
  if (settings_tmdb_basic() || settings_tmdb_art()) {
    char incImg[64] = "";
    if (settings_tmdb_art())
      // include_image_language takes the list; "%.2s" of "pt-BR" gives "pt".
      snprintf(incImg, sizeof incImg,
               "&append_to_response=images&include_image_language=%.2s,null,en",
               desc_tmdb_lang());
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s%s",
             TMDB, series2 ? "tv" : "movie", idTmdb, key2, desc_tmdb_lang(),
             incImg);
    body_text = net_download(url, 20);
    if (body_text) {
      // Keeps TMDB's own backdrop as a separate variant. The catalog still owns
      // the effective art by default; the hero choice can ask for this origin
      // without another query.
      { char bg[160] = "";
        if (js_text_root(body_text, "backdrop_path", bg, sizeof bg) &&
            bg[0] == '/')
          snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
                   "https://image.tmdb.org/t/p/w1280%s", bg); }
      if (settings_tmdb_basic()) {
        char t[160], sin[900];
        if (js_text_root(body_text, series2 ? "name" : "title", t, sizeof t) && t[0])
          snprintf(d->title_text, sizeof d->title_text, "%s", t);
        if (js_text_root(body_text, "overview", sin, sizeof sin) && sin[0])
          snprintf(d->synopsis, sizeof d->synopsis, "%s", sin);
      }
      if (settings_tmdb_art()) {
        // images.logos[]: prefers the configured language's; failing that, the
        // language-less one (iso_639_1 null reads as "") or English. Empty
        // doesn't replace — same rule as the title, a logo that didn't come
        // doesn't erase the current one. SVG DOESN'T REPLACE EITHER: TMDB has
        // .svg logos and the decoder only handles raster — an svg file_path
        // stored in d->logo becomes "answer is not an image" in tex and the
        // title stays without the art forever (the FAILED is remembered). Seen
        // in the TV log on 21/09 with /f91b8uWsSaeGRYCj8k73uIFj9pu.svg.
        const char *im = strstr(body_text, "\"images\"");
        const char *imObj = im ? strchr(im, '{') : NULL;
        const char *imEnd = imObj ? js_end(imObj) : NULL;
        const char *p = (imObj && imEnd) ? js_array(imObj, imEnd, "logos")
                                         : NULL;
        char base[3] = "", local[160] = "", neutral[160] = "", en[160] = "";
        snprintf(base, sizeof base, "%.2s", desc_tmdb_lang());
        while (p) {
          const char *f = js_end(p);
          char iso[8] = "", fp[160] = "";
          js_text(p, f, "iso_639_1", iso, sizeof iso);
          js_text(p, f, "file_path", fp, sizeof fp);
          if (fp[0] == '/' && !ehSvg(fp)) {
            if      (!strcmp(iso, base)) snprintf(local,  sizeof local,  "%s", fp);
            else if (!iso[0] && !neutral[0]) snprintf(neutral, sizeof neutral, "%s", fp);
            else if (!strcmp(iso, "en") && !en[0]) snprintf(en, sizeof en, "%s", fp);
          }
          p = js_next(f);
        }
        { const char *esc = local[0] ? local : neutral[0] ? neutral : en;
          if (esc[0])
            snprintf(d->logo, sizeof d->logo,
                     "https://image.tmdb.org/t/p/w500%s", esc); }
        // CLEANS WHAT WAS ALREADY POISONED: a catalog cache item may have come
        // in with an .svg logo (from this function before the filter, or from
        // an addon that sends svg in `logo` — see ofMeta). No possible use,
        // out.
        if (ehSvg(d->logo)) d->logo[0] = 0;
        if (d->logo[0] && d->poster[0] && !strcmp(d->logo, d->poster) &&
            logoBefore[0] && strcmp(logoBefore, d->poster))
          snprintf(d->logo, sizeof d->logo, "%s", logoBefore);
        else if (!d->logo[0] && logoBefore[0] && !ehSvg(logoBefore))
          snprintf(d->logo, sizeof d->logo, "%s", logoBefore);
      }
      free(body_text);
    }
  }

  // Cast with photos. The `free` lives INSIDE the if
  // because watch/providers just below doesn't depend on it.
  if (settings_tmdb_on()) {
    snprintf(url, sizeof url, "%s/%s/%ld/credits?api_key=%s",
             TMDB, series2 ? "tv" : "movie", idTmdb, key2);
    body_text = net_download(url, 20);
    if (body_text) {
      const char *p = js_array(body_text, NULL, "cast");
      int k = 0;
      while (p && k < d->nCast) {
        const char *f = js_end(p);
        char pathPhoto[128] = "", own[64] = "";
        // The name comes from the same entry as the photo. Cinemeta's order is not
        // always TMDB's, and then a name stood under somebody else's face.
        if (js_text(p, f, "name", own, sizeof own) && own[0])
          snprintf(d->cast[k].name_str, sizeof d->cast[k].name_str, "%s", own);
        d->cast[k].photo[0] = 0;
        js_text(p, f, "character", d->cast[k].role, sizeof d->cast[k].role);
        d->cast[k].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_text(p, f, "profile_path", pathPhoto, sizeof pathPhoto) &&
            pathPhoto[0] == '/')
          snprintf(d->cast[k].photo, sizeof d->cast[k].photo,
                   "https://image.tmdb.org/t/p/w185%s", pathPhoto);
        k++;
        p = js_next(f);
      }
      // AND THE LIST GROWS: Cinemeta stops at 3-5 names in `cast` and that's
      // what the row showed (issue #94: "only 3 people in the cast"). `p` is
      // already at the entry after the last enriched one; from here each TMDB
      // cast entry becomes a NEW NAME, up to the array ceiling. Without TMDB on
      // this block doesn't even run — nothing changes for those who didn't
      // configure it.
      while (p && d->nCast < CAT_CAST_MAX) {
        const char *f = js_end(p);
        int k2 = d->nCast;
        char pathPhoto[128] = "";
        js_text(p, f, "name", d->cast[k2].name_str, sizeof d->cast[k2].name_str);
        js_text(p, f, "character", d->cast[k2].role, sizeof d->cast[k2].role);
        d->cast[k2].tmdb = (long)js_num(p, f, "id", 0.0);
        if (js_text(p, f, "profile_path", pathPhoto, sizeof pathPhoto) &&
            pathPhoto[0] == '/')
          snprintf(d->cast[k2].photo, sizeof d->cast[k2].photo,
                   "https://image.tmdb.org/t/p/w185%s", pathPhoto);
        // An entry with no name doesn't become a person in the row: skip
        // without counting.
        if (d->cast[k2].name_str[0]) d->nCast++;
        p = js_next(f);
      }
      free(body_text);
    }
  } else photosSoByName(d, imdbSeries, series2, idTmdb);   // photos even without the Cast option

  // Where to watch. The provLogo/provName fields existed in CatItem and were
  // NEVER filled on the dynamic path — the streaming badge was empty on every
  // title. TMDB answers per region; BR is the owner's.
  snprintf(url, sizeof url, "%s/%s/%ld/watch/providers?api_key=%s",
           TMDB, series2 ? "tv" : "movie", idTmdb, key2);
  body_text = net_download(url, 20);
  if (body_text) {
    const char *br = strstr(body_text, "\"BR\"");
    if (br) {
      const char *brObj = strchr(br, '{');
      const char *brEnd = brObj ? js_end(brObj) : NULL;
      if (brObj && brEnd && brEnd > brObj) {
        // flatrate = included in the subscription; rent = rental; buy =
        // purchase. If the title isn't streaming here, the badge stays empty ON
        // PURPOSE, instead of advertising rental as if it were catalog.
        providerBetween(brObj, brEnd, "\"flatrate\"",
                      d->provName, sizeof d->provName,
                      d->provLogo, sizeof d->provLogo);
        providerBetween(brObj, brEnd, "\"rent\"",
                      d->rentName, sizeof d->rentName,
                      d->rentLogo, sizeof d->rentLogo);
        providerBetween(brObj, brEnd, "\"buy\"",
                      d->compName, sizeof d->compName,
                      d->compLogo, sizeof d->compLogo);
      }
    }
    free(body_text);
  }
}

// THE DESCRIPTION OF AN OUTDATED ENTRY (Ray Gunn, 2026-12-23). The Cinemeta
// entry that lists nobody was written when the film was announced, and so was its
// text ("a passion project of Bird's that he's being trying to make"). It gives way to
// TMDB's, also with "Title and synopsis" off: that option is about good texts. Only
// when the text on screen IS that entry's: another addon's stays. `was` is the text
// from before photosOfCast, which may have brought TMDB's already.
static void synopsisOfStub(CatItem *d, const char *meta, const char *was, int series2) {
  char theirs[sizeof d->synopsis] = "", text[sizeof d->synopsis], url[400], *body_text;
  const char *m = strstr(meta, "\"meta\""), *obj = m ? strchr(m, '{') : NULL;
  const char *key2 = desc_key_tmdb_fallback();
  if (!obj || !key2[0] || d->tmdb <= 0 || strcmp(d->synopsis, was)) return;
  js_text_root_em(obj, js_end(obj), "description", theirs, sizeof theirs);
  if (was[0] && strcmp(was, theirs)) return;
  snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s",
           TMDB, series2 ? "tv" : "movie", d->tmdb, key2, desc_tmdb_lang());
  body_text = net_download(url, 20);
  if (!body_text) return;
  if (js_text_root(body_text, "overview", text, sizeof text) && text[0]) {
    snprintf(d->synopsis, sizeof d->synopsis, "%s", text);
    printf("[desc] %s: description from TMDB\n", d->title_text);
  }
  free(body_text);
}

// Defined further on, with the rest of the Stremio meta parsing; declared here
// because search, just below, builds CatItem from the same answer.
static int ofMeta(const char *ini, const char *end_pos, const char *kind, CatItem *d);

// --- SEARCH BY TITLE ---------------------------------------------------------
//
// The search screen only filtered what was already in memory (a strstr over the
// Home rows), so searching for something outside the first ~12 lines of each
// catalog found nothing — and the owner saw that as "it's not searching
// everything". It was true: there was no network query at all.
//
// The Stremio protocol exposes search on the same catalog endpoint, with the
// filter
// in the path: <base>/catalog/<type>/<id>/search=<term>.json. Targets come from
// the account addons' manifests; Cinemeta only goes in without a catalog addon.
//
// Runs on ITS OWN THREAD because it blocks (two trips), and the search screen
// can't freeze between keys.
static char     searchTerm[96];     // term ALREADY QUERIED
static char     searchRequest[96];    // term the threads should query
static pthread_mutex_t searchLock = PTHREAD_MUTEX_INITIALIZER;

// Escapes the term to fit in a URL path. Without this a space or accent breaks
// the request, and "the invite" — two words, the normal case — would never
// reach the server.
static void urlEscape(const char *s, char *dst, size_t size) {
  static const char *HEX = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[o++] = (char)c;
    } else {
      dst[o++] = '%'; dst[o++] = HEX[c >> 4]; dst[o++] = HEX[c & 15];
    }
  }
  dst[o] = 0;
}

static int readSearch(const char *kind, const char *term, CatItem *out2,
                    int max) {
  char url[500], esc[300];
  char *body_text;
  const char *p;
  int n = 0;
  urlEscape(term, esc, sizeof esc);
  snprintf(url, sizeof url, "%s/catalog/%s/top/search=%s.json",
           CINEMETA, kind, esc);
  body_text = net_download(url, 20);
  if (!body_text) return 0;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max) {
    const char *f = js_end(p);
    if (ofMeta(p, f, kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

// --- SEARCH TARGETS ----------------------------------------------------------
//
// A "target" is a catalog that accepts search. Cinemeta's 2 only go in when
// there's no active catalog addon; the rest come from the installed manifests.
// On the owner's addons there are 8: Xperience (movie/series), AIOStreams TMDB
// and TVDB (movie/series each) and Akashi TV (movie/series).
//
// Before, only Cinemeta was queried, and that's what the owner saw as "it's not
// searching all catalogs" — because it really wasn't.
#define SEARCH_TARGETS  16
#define SEARCH_BY_TARGET 12          // one row per target, 12 fit on screen
#define SEARCH_THREADS    3            // how many targets in flight at once

typedef struct {
  // addons_base() aceita ate 599 bytes (URLs configuradas podem conter token).
  char base[600];
  char kind[8];
  char id[96];
  char title_text[96];
  char addon[64];
} TargetSearch;

static TargetSearch targets[SEARCH_TARGETS];
static int       nTargets;

// Result PER TARGET, with the generation it was obtained in. Storing per target
// (and not in a single list) is what allows one row per catalog, with its
// origin, and lets the screen show the first to answer without waiting for the
// slowest.
static struct {
  CatItem items[SEARCH_BY_TARGET];
  int     n;
  int     gen;
} resTarget[SEARCH_TARGETS];

static int  gen;            // bumps on every new term
static int  nextTarget;        // fila de trabalho: proximo indice a consultar
static int  threadsLive;

static int hasAddonCatalog(void) {
  for (int i = 0; i < addons_n(); i++)
    if (addons_has_catalog(i)) return 1;
  return 0;
}

// Called only with searchLock. The Cinemeta marker stays in the first two
// positions, so it can leave when the manifest reveals there's an addon.
static void searchCinemetaAdd(void) {
  const char *tt[2] = { "movie", "series" };
  const char *rot[2] = { "Movies", "TV Shows" };
  if (nTargets > SEARCH_TARGETS - 2) return;
  memmove(targets + 2, targets, sizeof *targets * (size_t)nTargets);
  nTargets += 2;
  for (int i = 0; i < 2; i++) {
    TargetSearch *a = &targets[i];
    snprintf(a->base, sizeof a->base, "%s", CINEMETA);
    snprintf(a->kind, sizeof a->kind, "%s", tt[i]);
    snprintf(a->id, sizeof a->id, "%s", "top");
    snprintf(a->title_text, sizeof a->title_text, "%s", rot[i]);
    snprintf(a->addon, sizeof a->addon, "%s", "Cinemeta");
  }
}

static void searchTargetsInvalidate(void) {
  gen++;
  searchRequest[0] = searchTerm[0] = 0;
  nextTarget = 0;
  memset(resTarget, 0, sizeof resTarget);
}

// The capability stays optimistic until addons_manifest_read. Check again after
// the manifests so a streams-only addon doesn't suppress the fallback.
static void searchCinemetaReconcile(int catalogDeclared) {
  pthread_mutex_lock(&searchLock);
  int has = nTargets >= 2 && !strcmp(targets[0].addon, "Cinemeta") &&
            !strcmp(targets[1].addon, "Cinemeta");
  // Some manifests declare catalogs[] without listing "catalog" in resources.
  // The effective list and the searchable targets also count as a catalog
  // addon.
  int should = !(catalogDeclared || hasAddonCatalog() ||
               nTargets > (has ? 2 : 0));
  if (should != has) {
    if (should) searchCinemetaAdd();
    else {
      memmove(targets, targets + 2, sizeof *targets * (size_t)(nTargets - 2));
      nTargets -= 2;
    }
    searchTargetsInvalidate();
  }
  pthread_mutex_unlock(&searchLock);
}

void desc_targets_search_reset(void) {
  pthread_mutex_lock(&searchLock);
  // Whoever is already on the search screen must discard the old list's answer
  // and query the new targets for the same term.
  searchTargetsInvalidate();
  // Cinemeta is only a fallback for an account with no active catalog addon.
  // With Xperience (or another catalog), search belongs to the installed
  // addons; including Cinemeta mixed its results with theirs and suggested an
  // origin the user didn't choose.
  nTargets = 0;
  if (!hasAddonCatalog()) searchCinemetaAdd();
  pthread_mutex_unlock(&searchLock);
}

void desc_target_search(const char *base, const char *kind, const char *id,
                     const char *title_text, const char *addon) {
  pthread_mutex_lock(&searchLock);
  for (int i = 0; i < nTargets; i++)
    if (!strcmp(targets[i].base, base ? base : "") &&
        !strcmp(targets[i].kind, kind ? kind : "") &&
        !strcmp(targets[i].id, id ? id : "")) {
      pthread_mutex_unlock(&searchLock);
      return;
    }
  // A truncated URL would make all of this addon's searches fail silently.
  if (!base || strlen(base) >= sizeof targets[0].base) {
    pthread_mutex_unlock(&searchLock);
    return;
  }
  // A real catalog replaces the fallback immediately, even while manifests
  // load. Don't mix Cinemeta with the account's addon.
  if (nTargets >= 2 && !strcmp(targets[0].addon, "Cinemeta") &&
      !strcmp(targets[1].addon, "Cinemeta")) {
    memmove(targets, targets + 2, sizeof *targets * (size_t)(nTargets - 2));
    nTargets -= 2;
  }
  if (nTargets < SEARCH_TARGETS) {
    TargetSearch *a = &targets[nTargets++];
    snprintf(a->base,   sizeof a->base,   "%s", base ? base : "");
    snprintf(a->kind,   sizeof a->kind,   "%s", kind ? kind : "");
    snprintf(a->id,     sizeof a->id,     "%s", id ? id : "");
    snprintf(a->title_text, sizeof a->title_text, "%s", title_text ? title_text : "");
    snprintf(a->addon,  sizeof a->addon,  "%s", addon ? addon : "");
    searchTargetsInvalidate();
  }
  pthread_mutex_unlock(&searchLock);
}

// Consulta UM alvo. Devolve quantos itens leu.
static int queryTarget(const TargetSearch *a, const char *term,
                         CatItem *out2, int max) {
  char url[1200], esc[300];
  char *body_text;
  const char *p;
  int n = 0;
  urlEscape(term, esc, sizeof esc);
  if (snprintf(url, sizeof url, "%s/catalog/%s/%s/search=%s.json",
               a->base, a->kind, a->id, esc) >= (int)sizeof url)
    return 0;
  // 6 s per target, like the web (SEARCH_CATALOG_TIMEOUT 6500). A slow addon
  // doesn't
  // freeze the screen: its row only appears when it arrives, and the others are
  // already there.
  body_text = net_download(url, 6);
  if (!body_text) return 0;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max) {
    const char *f = js_end(p);
    if (ofMeta(p, f, a->kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

static void *threadSearch(void *arg) {
  (void)arg;
  for (;;) {
    TargetSearch a;
    char term[96];
    int my, g;
    CatItem found[SEARCH_BY_TARGET];
    int n;

    pthread_mutex_lock(&searchLock);
    if (nextTarget >= nTargets || !searchRequest[0]) {
      threadsLive--;
      pthread_mutex_unlock(&searchLock);
      return NULL;
    }
    my = nextTarget++;
    a = targets[my];
    g = gen;
    snprintf(term, sizeof term, "%s", searchRequest);
    pthread_mutex_unlock(&searchLock);

    n = queryTarget(&a, term, found, SEARCH_BY_TARGET);

    pthread_mutex_lock(&searchLock);
    // Old generation = the owner typed something else while this came back. The
    // result was born stale; discarding is cheaper than showing and swapping.
    if (g == gen) {
      memcpy(resTarget[my].items, found, sizeof(CatItem) * (size_t)n);
      resTarget[my].n = n;
      resTarget[my].gen = g;
      snprintf(searchTerm, sizeof searchTerm, "%s", term);
    }
    pthread_mutex_unlock(&searchLock);
  }
}

void desc_fetch(const char *term) {
  int k, missing;
  if (!term) return;
  pthread_mutex_lock(&searchLock);
  if (!strcmp(term, searchRequest)) { pthread_mutex_unlock(&searchLock); return; }
  snprintf(searchRequest, sizeof searchRequest, "%s", term);
  gen++;
  nextTarget = 0;
  // Zeroes the count, not the items: the screen may be drawing the current
  // frame and reading a half item would be worse than one row less.
  for (k = 0; k < SEARCH_TARGETS; k++) resTarget[k].n = 0;
  missing = SEARCH_THREADS - threadsLive;
  pthread_mutex_unlock(&searchLock);

  // Threads on demand: the live ones pick up the new targets by themselves,
  // because they read `nextTarget` under the lock on every pass.
  for (k = 0; k < missing; k++) {
    pthread_t t;
    pthread_mutex_lock(&searchLock); threadsLive++; pthread_mutex_unlock(&searchLock);
    if (pthread_create(&t, NULL, threadSearch, NULL) != 0) {
      pthread_mutex_lock(&searchLock); threadsLive--; pthread_mutex_unlock(&searchLock);
    } else {
      pthread_detach(t);
    }
  }
}

int desc_search_gen(void) {
  int g;
  pthread_mutex_lock(&searchLock);
  g = gen;
  pthread_mutex_unlock(&searchLock);
  return g;
}

int desc_search_n_targets(void) { return nTargets; }

int desc_search_target_n(int target, const char *term) {
  int n = 0;
  pthread_mutex_lock(&searchLock);
  if (target >= 0 && target < nTargets && term && !strcmp(term, searchTerm) &&
      resTarget[target].gen == gen)
    n = resTarget[target].n;
  pthread_mutex_unlock(&searchLock);
  return n;
}

const char *desc_search_target_title(int target) {
  return (target >= 0 && target < nTargets) ? targets[target].title_text : "";
}
const char *desc_search_target_addon(int target) {
  return (target >= 0 && target < nTargets) ? targets[target].addon : "";
}

int desc_search_target_item(int target, int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&searchLock);
  if (dst && target >= 0 && target < nTargets && i >= 0 && i < resTarget[target].n) {
    memcpy(dst, &resTarget[target].items[i], sizeof *dst);
    ok = 1;
  }
  pthread_mutex_unlock(&searchLock);
  return ok;
}

// Compatibility for whoever still asks "how many in total".
int desc_search_n(const char *term) {
  int k, t = 0;
  for (k = 0; k < nTargets; k++) t += desc_search_target_n(k, term);
  return t;
}


static int fetching;
int desc_search_loading(void) {
  int pending;
  pthread_mutex_lock(&searchLock);
  pending = threadsLive > 0 || (nTargets == 0 && fetching);
  pthread_mutex_unlock(&searchLock);
  return pending;
}
// Identity of the build in flight. An account/profile/config switch invalidates
// the old thread before it publishes or writes a private snapshot in the new
// context.
static volatile unsigned layoutGen;
// Read by the build thread at the end of the cycle and written by the main
// loop.
// `volatile` because they're different threads; there's no real value race —
// the worst case is one extra rebuild, which is cheap compared with losing the
// request.
static volatile int repeatToEnd;
// REBUILD REQUEST GENERATION, and the reason it exists is measured.
//
// `repeatToEnd` alone can't tell apart two very different things: a request
// that arrived BEFORE the cycle read the addon list — and so was already served
// by this same cycle — from one that arrived AFTER, which needs another pass.
//
// MEASURED on the C9, startup with an account: sync publishes the account
// addons at ~2 s, the cycle starts at 0.9 s and only reaches the manifests at
// ~7 s. So the running cycle ALREADY read the new list — and still the flag
// made a second full pass, with 14 s of Trakt and manifests redone, ending at
// t=40 s instead of t=18 s. The second pass produced exactly the same result as
// the
// first: you can check in the log, the two `[desc] catalogs:` lines are
// identical.
static volatile unsigned genRequested;
static unsigned genRead;
// HAS THE PASS ON AIR ALREADY READ THE ADDON LIST? Under listLock with genRead,
// and it's what desc_repeat_addons checks to decide whether the request is
// still served by this pass (hasn't read: it'll read the new list) or the pass
// is doomed (already read the old one).
//
// MEASURED on the owner's C9 (1.4.6-dev), choosing profile 1: "build: start"
// and "[sync] addons: profile 1 -> 12 line(s)" in the SAME second, the list
// read ~12 s later (after Trakt) — so the new one —, and still the whole pass
// (45 s: Trakt, 30 s of manifests, catalogs) was discarded at the end because
// sync's request had changed layoutGen. Then a second full pass.
static pthread_mutex_t listLock = PTHREAD_MUTEX_INITIALIZER;
static int listReadInBack;
// WHAT'S ON SCREEN IS PARTIAL: published in parts by a pass that didn't reach
// the end (doomed midway, or still on air). The next pass keeps publishing in
// parts on top instead of building silently: without this, the restarted pass
// saw cat_n() > 0 (the "Continue" the doomed one published) and only showed the
// network rows at the end.
static volatile int partialInScreen;
// Ver desc_catalogs_outside em discovery.h.
static int catalogsOutside;
// How many NOT-DISABLED catalogs the ceiling kept from being requested in the
// last build, without catalogsOutside's clamp. See its use in
// desc_rebuild_rows.
static int catalogsNotRequests;
static pthread_t thread, threadEp;
static int epItem = -1, epTemp, threadEpLive;

int desc_fetching(void) {
  int v;
  pthread_mutex_lock(&searchLock);
  v = (threadsLive > 0);
  pthread_mutex_unlock(&searchLock);
  return v;
}

// A catalog item built from a Stremio meta. Returns 1 if it was usable (needs a
// name and some art).
// THE TYPE AS IT APPEARS ON SCREEN. Three forms, because three screens ask for
// different things: singular on the card's genre line, plural in the row title
// (what the web app writes — "TV Channels - Channels"), and the RAW English
// label only to avoid repeating the suffix when the addon itself already wrote
// it in the name.
//
// Before this everything that wasn't "series" was a MOVIE, and a live TV
// channel showed as "Movie" on the genre line and "- Movie" in the row title
// (issue #37). The types Stremio uses for channels are `channel` and `tv`; both
// arrive on the owner's addons.
static int ehChannel(const char *kind) {
  return kind && (!strcmp(kind, "channel") || !strcmp(kind, "tv"));
}
static const char *labelKindSing(const char *kind) {
  if (ehChannel(kind)) return "Channel";
  return strcmp(kind, "series") ? "Filme" : "TV Show";
}

static int ofMeta(const char *ini, const char *end_pos, const char *kind, CatItem *d) {
  char v[900];
  memset(d, 0, sizeof *d);
  if (!js_text(ini, end_pos, "name", d->title_text, sizeof d->title_text)) return 0;
  // The poster is the only required one: without it the card is a grey
  // rectangle.
  if (!js_text(ini, end_pos, "poster", d->poster, sizeof d->poster)) return 0;
  js_text(ini, end_pos, "background", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropCatalog, sizeof d->backdropCatalog, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  if (strstr(d->backdrop, "media.trakt.tv/"))
    snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  js_text(ini, end_pos, "logo", d->logo, sizeof d->logo);
  // A LOGO EQUAL TO THE POSTER IS NOT A LOGO. MEASURED in the C9's stored
  // catalog on 18/09:
  // Xperience sends, for "O Fim da Rua", the SAME TMDB file
  // (4kfDP13cYwCx55YP2gLGtcUFZlC.jpg) in `poster` and in `logo` — an addon
  // filling the field with what it has when it has no logo. The app trusted it
  // and drew the poster where the title art goes: on the Home hero and the
  // title page a small cover showed instead of the logo. The owner saw it and
  // asked why. With no logo, the hero writes the NAME as text (see home.c),
  // which is the right behaviour and already existed — it just wasn't reached.
  if (d->logo[0] && !strcmp(d->logo, d->poster)) d->logo[0] = 0;
  // AN SVG LOGO DOESN'T GO IN EITHER — the decoder doesn't rasterize vectors,
  // and the FAILED stored in tex left the title without art forever. Without a
  // logo the hero writes the name, the right and existing fallback.
  if (ehSvg(d->logo)) d->logo[0] = 0;
  // TMDB serves the backdrop at /original/, which is 3840x2160. The download
  // isn't the problem (268 KB vs 201 KB for w1280) — the problem is the DECODED
  // image:
  // 8.3 MP become 33 MB in RAM, plus another 33 MB in format conversion, before
  // SDL_BlitScaled reduces it to the 1920 ceiling. On a weak core that's ~0.5 s
  // per art, on every hero change. At w1280 it's 3.7 MB and ~9x less work; the
  // hero is drawn at 1920, so it upscales 1.5x — with the gradient and text on
  // top, the difference doesn't show, and the hitch did.
  //
  // Done by URL rewrite and not by asking for another field because Cinemeta
  // only returns this one; TMDB's ladder is w300/w780/w1280/original.
  { char *o = strstr(d->backdrop, "/t/p/original/");
    if (o) {
      char new_one[sizeof d->backdrop];
      snprintf(new_one, sizeof new_one, "%.*s/t/p/w1280/%s",
               (int)(o - d->backdrop), d->backdrop, o + 14);
      snprintf(d->backdrop, sizeof d->backdrop, "%s", new_one);
    } }
  if (!d->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  // The catalog variant is the same art that feeds the card, already at a
  // TV-safe size. TMDB/Trakt live in separate fields when they arrive by their
  // own paths.
  snprintf(d->backdropCatalog, sizeof d->backdropCatalog, "%s", d->backdrop);
  if (d->backdropTmdb[0] && strstr(d->backdropTmdb, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);

  if (!js_text_root_em(ini, end_pos, "id", d->imdb, sizeof d->imdb))
    js_text_root_em(ini, end_pos, "imdb_id", d->imdb, sizeof d->imdb);
  snprintf(d->kind, sizeof d->kind, "%s", kind);
  // THE ITEM'S OWN TYPE BEATS THE CATALOG'S. AIOMetadata's anime catalog
  // declares `type: "anime"` (simkl.trending.anime, mal.*), and the whole app
  // decides movie vs series by `tipo == "series"`: "anime" became a movie,
  // /meta went to Cinemeta as /meta/movie/tt13293588 and came back "My Way
  // Home" (1965, dir. Miklos Jancso) — Mushoku Tensei's detail page with no
  // episodes and another title's director (Mizikashi1's report, v1.4.2). Each
  // Stremio meta carries its own `type`; when it's movie or series, that one
  // wins.
  // At the item root: `trailers[]` also has "type" ("Trailer").
  { char own[16];
    if (js_text_root_em(ini, end_pos, "type", own, sizeof own) &&
        (!strcmp(own, "movie") || !strcmp(own, "series")))
      snprintf(d->kind, sizeof d->kind, "%s", own);
    kind = d->kind; }
  // THE TMDB ID THE CATALOG ALREADY CARRIES (23/09/2026). Cinemeta sends
  // `moviedb_id` on each catalog item — 49 of 49 top movies and 49 of 50
  // series, and on the 29 checked it's the same id /find returns. With it the
  // spotlight's TMDB art doesn't pay for /find (art_fallback.c). Only movies
  // and
  // series: the id is for /movie or /tv, and a channel has neither.
  if (!strcmp(kind, "movie") || !strcmp(kind, "series")) {
    long mdb = (long)js_num(ini, end_pos, "moviedb_id", 0.0);
    if (mdb > 0) d->tmdb = mdb;
  }
  // THE COUNTRY, which Cinemeta's catalog also carries ("Japan", "United
  // States, Canada"). /meta rewrites it on open; here it serves the spotlight's
  // "Anime" source, which only applies to Animation + Japan (hero_art.c).
  js_text(ini, end_pos, "country", d->country, sizeof d->country);

  { // genero: "Filme · Acao · Drama"
    const char *g = js_array(ini, end_pos, "genres");
    char g1[48] = "", g2[48] = "";
    if (g) {
      const char *f1 = js_end(g);
      (void)f1;
      // elementos de texto: copiar direto do array
      { const char *p = g; int k = 0;
        while (p && k < 2) {
          char tmp[48]; size_t n = 0;
          if (*p != '"') break;
          p++;
          while (*p && *p != '"' && n + 1 < sizeof tmp) tmp[n++] = *p++;
          tmp[n] = 0;
          // Translate HERE, on input: CatItem's `genero` field is used by
          // several screens and all would show English if translation stayed in
          // drawing.
          if (k == 0) snprintf(g1, sizeof g1, "%s", desc_genre_pt(tmp));
          else        snprintf(g2, sizeof g2, "%s", desc_genre_pt(tmp));
          k++;
          p++;
          while (*p == ' ') p++;
          if (*p != ',') break;
          p++;
          while (*p == ' ') p++;
        } }
    }
    snprintf(d->genre_name, sizeof d->genre_name, "%s%s%s%s%s",
             i18n(labelKindSing(kind)),
             g1[0] ? "  \xc2\xb7  " : "", g1,
             g2[0] ? "  \xc2\xb7  " : "", g2);
  }
  v[0] = 0;
  js_text(ini, end_pos, "releaseInfo", v, sizeof v);
  { char dur[24] = "";
    js_text(ini, end_pos, "runtime", dur, sizeof dur);
    // "2024–" becomes "2024": the dash of an ongoing series clutters the line.
    { char *tr = strstr(v, "\xe2\x80\x93"); if (tr) *tr = 0; }
    snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", v,
             (v[0] && dur[0]) ? "  \xc2\xb7  " : "", dur); }
  js_text(ini, end_pos, "description", d->synopsis, sizeof d->synopsis);
  // DON'T INVENT A RATING. There was a hardcoded `"14"` here, and the effect
  // was that EVERY title from the network showed the "14" badge — Cinemeta
  // sends no age rating, and the fallback value became a constant disguised as
  // data, drawn with the same confidence as a real field.
  //
  // Empty is the honest answer: drawBadgeMeta is already guarded by
  // `classificacao[0]` in the caller (detail.c), so the badge simply doesn't
  // show while there's no value. What really fills it is the TMDB info in
  // extras.c (release_dates -> certification), which arrives later.
  d->age_rating[0] = 0;
  { double rating = js_num(ini, end_pos, "imdbRating", 0.0);
    d->rating = (int)(rating * 10.0 + 0.5) / 1; }
  if (d->rating > 99) d->rating /= 10;
  series_alias_apply(d);
  return 1;
}

// Synthetic "addon base" of the Trakt rows. Never a URL: readCatalog and the
// "See all" thread answer it from trakt.c.
#define TRAKT_BASE "trakt:"
static void extraPadOf(const char *base, const char *kind, const char *id,
                       char *dst, size_t size);

// Reads a catalog (movie|series) from an addon and appends to the array.
//
// `respondeu` (may be NULL) separates the two zeros that would look the same: 0
// with an answer is "the catalog is EMPTY today", 0 without one is "the addon
// didn't answer in 8 s". From outside both became the same missing row, and
// that's exactly why you couldn't tell what failed on a startup.
static int readCatalog(const char *base, const char *kind, const char *id,
                       CatItem *out2, int max, int howmany, int *answered) {
  char url[900];
  char *body_text;
  const char *p;
  int n = 0;
  if (answered) *answered = 0;
  if (!strcmp(base, TRAKT_BASE))
    return trakt_row(id, kind, out2, max < howmany ? max : howmany, answered);
  { char xp[160];
    extraPadOf(base, kind, id, xp, sizeof xp);
    if (xp[0]) snprintf(url, sizeof url, "%s/catalog/%s/%s/%s.json", base, kind, id, xp);
    else       snprintf(url, sizeof url, "%s/catalog/%s/%s.json", base, kind, id); }
  // 8 s and not 25: an addon that's down held one of the three threads for 25
  // s, and its row delays ALL the following ones because the build walks in
  // order. It's the same lesson already recorded in the texture cache — there
  // the timeout dropped from 25 to 8 for the same reason, with two dead URLs
  // freezing both decode threads. A catalog that doesn't answer in 8 s won't
  // answer.
  body_text = net_download(url, 8);
  if (!body_text) return 0;
  if (answered) *answered = 1;
  p = js_array(body_text, NULL, "metas");
  while (p && n < max && n < howmany) {
    const char *f = js_end(p);
    if (ofMeta(p, f, kind, &out2[n])) n++;
    p = js_next(f);
  }
  free(body_text);
  return n;
}

// --- Home rows: catalogs declared by the addons ------------------------------
// This replaces the fixed PREF list of four catalogs. The web app has no
// fixed rows: each row is a catalog declared in an addon's manifest, and
// order/visibility/name come from `homeCatalogPrefs`. See the big comment in
// catalog.h, which has sortAndFilterRowsInternal's algorithm.

// Ceiling of declared catalogs summed over ALL addons.
//
// It was 64, and Xperience alone declares 64 — the loop's `nDecl < DECL_MAX`
// stopped there, and AIOStreams and Akashi TV never even had their manifests
// read. Neither their rows showed on Home nor did their search catalogs
// exist: the app behaved as if the owner had installed only one addon. The
// symptom that arrived first was search ("it doesn't search all catalogs"), but
// the ceiling cut everything.
// 512, no longer 256: issue #42(a), "some rows were not showing no matter
// what". The per-addon quota (DECL_MAX/nAd, just below) already fixed a SINGLE
// addon taking everything; what it doesn't fix is the TOTAL — with many modest
// addons (none alone exceeds the quota) the SUM of legitimate catalogs went
// past 256 and the last ones, per addon, were cut even with plenty of room in
// memory (Decl is ~950 bytes; 512 cost ~475 KB, once, per cycle). 512 isn't
// "the right number" — there isn't one; it's just more slack before the same
// cut happens again with plenty of addons.
#define DECL_MAX 512
// How many items each row shows. Home draws at most MAX_CARDS (12) and fetching
// more is traffic nobody sees.
#define MAX_BY_ROW 12

// rowsBuilt = the windows of the PUBLISHED block, and nothing else.
// desc_rebuild_rows republishes this array over the on-screen block without
// swapping items, so an `ini` here computed over ANOTHER batch points at
// someone else's items. Measured on the LG C9 (Codex integration log):
// the build discarded by the generation switch left here the windows of the
// batch that went to free(); sync rebuilt over the PACKAGE catalog and "Friends
// watching" (ini=12 n=2) became an unnamed "The Martian"/"Project Hail Mary".
// That's why build() builds into rowsBatch and only copies here along with the
// cat_set_all that publishes that same batch. tests/homejanelas.sh.
static CatRow rowsBuilt[CAT_ROW_MAX];
static int nRowsBuilt;
static CatRow rowsBatch[CAT_ROW_MAX];
static int nRowsBatch;

typedef struct {
  char key2[192];      // homeCatalogKey:        <addonId>_<tipo>_<catalogoId>
  char disable[352];  // homeCatalogDisableKey: <base>_<tipo>_<catalogoId>_<nome>
  char title_text[96];
  char kind[8];
  char id[96];
  const char *base;
  // 1 when the catalog accepts SEARCH. The manifest declares it in `extra:
  // [{name:"search"}]` (new format) or `extraSupported: ["search"]` (old) — the
  // owner's addons use both.
  int searchable;
  // 1 when the manifest marks the `search` extra as `isRequired` — i.e. the
  // catalog only answers someone who typed a term, and Home has no term. It
  // still serves SEARCH; what it can't do is become a row. See the note in
  // requiresSearch(), including why this does NOT apply to other extras.
  int requiresStop;
  char nameAddon[64];   // "Xperience", for the "from <addon>" line in the result
} Decl;

// The owner's preferences, the local equivalent of `homeCatalogPrefs`. A text
// file because the web app's is another process's localStorage — the same reason
// that already applied to progress: that file belongs to whoever keeps it open,
// and writing to it from outside would corrupt the state.
//
// ordem     <key> desligada <key-or-disable-key> titulo    <key><TAB><title>
#define PREF_MAX 64
static char prefOrder[PREF_MAX][192];   static int nPrefOrder;
static char prefOff[PREF_MAX][352];     static int nPrefOff;
static struct { char key2[192], title_text[96]; } prefTitle[PREF_MAX];
static int nPrefTitle;
static void readPrefs(void) {
  char path_str[600], line[600];
  FILE *f;
  nPrefOrder = nPrefOff = nPrefTitle = 0;
  if (!dirArtDesc[0]) return;
  snprintf(path_str, sizeof path_str, "%s/fileiras.txt", dirArtDesc);
  f = fopen(path_str, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char *end_pos = line + strlen(line);
    char *arg;
    while (end_pos > line && (end_pos[-1] == '\n' || end_pos[-1] == '\r')) *--end_pos = 0;
    if (!line[0] || line[0] == '#') continue;
    arg = strchr(line, ' ');
    if (!arg) continue;
    *arg++ = 0;
    while (*arg == ' ') arg++;
    if (!strcmp(line, "ordem") && nPrefOrder < PREF_MAX) {
      snprintf(prefOrder[nPrefOrder++], 192, "%s", arg);
    } else if (!strcmp(line, "desligada") && nPrefOff < PREF_MAX) {
      snprintf(prefOff[nPrefOff++], 352, "%s", arg);
    } else if (!strcmp(line, "titulo") && nPrefTitle < PREF_MAX) {
      char *tab = strchr(arg, '\t');
      if (!tab) continue;
      *tab++ = 0;
      snprintf(prefTitle[nPrefTitle].key2, 192, "%s", arg);
      snprintf(prefTitle[nPrefTitle].title_text, 96, "%s", tab);
      nPrefTitle++;
    }
  }
  fclose(f);
  printf("[desc] row prefs: %d in order, %d off, %d renamed\n",
         nPrefOrder, nPrefOff, nPrefTitle);
}

// The check is against TWO keys, as on the web: disabling from the settings
// screen stores the disable key (which carries the base URL and the name), and
// disabling from the ordering stores the short key.
// DOES THE CATALOG ALREADY APPEAR INSIDE A COLLECTION FOLDER?
//
// An addon like Xperience declares hundreds of catalogs, and the account's
// collections group exactly those catalogs into folders. Without this question
// Home built BOTH: the folder (a row of shortcuts) and, loose, the catalogs
// inside it. The report describes exactly that — "instead of keeping each
// collection as one row, Nuvio creates extra rows for the contents inside" — and
// the side effect is worse than the duplicate: with a 16-row ceiling, the
// repeats take the slots and push out collections that haven't come in yet.
// Issue #18.
//
// Only counts when the collection is VISIBLE as a row. A folder whose group was
// turned off can't swallow its catalog along — otherwise turning the collection
// off would make the content vanish for good, instead of showing loose again.
// How many catalogs the rule below blocked ALREADY AT DECLARATION, in the
// current cycle. The [col] line only counted what was blocked at rebuild and so
// said "swallowed=0" while swallowing was happening — earlier, at another point.
// A counter that measures half the path already cost me a round.
static int swallowedInDecl;

// THE GROUP'S VISIBILITY IS PART OF THE QUESTION, AND I ALREADY REMOVED IT
// ONCE.
//
// Temptation (mine, on 2026-09-09): the name says "is it inside a collection?"
// and the visibility test looks redundant. I removed it, and broke the owner's
// Home the same afternoon. Their case, straight from the C9's `fileirasui.txt`:
//
// linha collection_4fdc51c9-…                     1  0  1  Trending linha
// app.xperience.…_movie_trending_movies     0  2  1  Trending - Filme
//
// (the first number is `oculta`.) They hid the "Trending" COLLECTION and kept
// the "Trending - Movie" ROW on, in its position, before "Directors". They're
// two independent choices and both are theirs. Swallowing the catalog because
// it belongs to a hidden collection erases the row the person left on on
// purpose — exactly what happened.
//
// So the rule is: the collection only represents the catalog WHILE it shows.
// Hidden, it represents nobody, and the catalog represents itself again. That's
// NOT #18: there the complaint is about a collection split into several rows
// with the group VISIBLE, and on that path the test below returns 1 and
// swallows.
static int insideOfCollectionVisibleBase(const char *base, const char *kind,
                                      const char *id) {
  const ColFolder *f;
  char keyGroup[96];
  if (!base || !base[0]) return 0;
  f = col_by_catalog(base, kind, id);
  if (!f) return 0;
  col_key_group(f->group, keyGroup, sizeof keyGroup);
  if (row_hidden(keyGroup) ||
      (cat_order_hidden(keyGroup, keyGroup) && !row_on_local(keyGroup))) return 0;
  return 1;
}

static int insideOfCollectionVisible(const Decl *d) {
  return insideOfCollectionVisibleBase(d->base, d->kind, d->id);
}

// The Trakt rows offered to the rows sheet. Only while Trakt is linked; the
// personal lists cost one GET, cached for 10 minutes in trakt.c.
static int traktDecls(Decl *v, int max) {
  static const struct { const char *which, *kind, *title_text; } PINNED[] = {
    { "watchlist",       "movie",  "Trakt · Watchlist · Movies" },
    { "watchlist",       "series", "Trakt · Watchlist · Shows" },
    { "recommendations", "movie",  "Trakt · Recommended · Movies" },
    { "recommendations", "series", "Trakt · Recommended · Shows" },
    { "collection",      "movie",  "Trakt · Collection · Movies" },
    { "collection",      "series", "Trakt · Collection · Shows" },
  };
  TraktListInfo lst[TRAKT_LISTS_MAX];
  int n = 0, k, nl;
  if (!trakt_active() || max <= 0) return 0;
  for (k = 0; k < (int)(sizeof PINNED / sizeof PINNED[0]) && n < max; k++, n++) {
    Decl *d = &v[n];
    memset(d, 0, sizeof *d);
    snprintf(d->key2, sizeof d->key2, "%s%s_%s", ROW_TRAKT_PREFIX,
             PINNED[k].which, PINNED[k].kind);
    snprintf(d->disable, sizeof d->disable, "%s", d->key2);
    snprintf(d->title_text, sizeof d->title_text, "%s", PINNED[k].title_text);
    snprintf(d->kind, sizeof d->kind, "%s", PINNED[k].kind);
    snprintf(d->id, sizeof d->id, "%s", PINNED[k].which);
    snprintf(d->nameAddon, sizeof d->nameAddon, "Trakt");
    d->base = TRAKT_BASE;
  }
  nl = trakt_lists_personal(lst, TRAKT_LISTS_MAX);
  for (k = 0; k < nl && n < max; k++, n++) {
    Decl *d = &v[n];
    memset(d, 0, sizeof *d);
    snprintf(d->key2, sizeof d->key2, "%slist_%s", ROW_TRAKT_PREFIX, lst[k].id);
    snprintf(d->disable, sizeof d->disable, "%s", d->key2);
    snprintf(d->title_text, sizeof d->title_text, "Trakt · %s", lst[k].name_str);
    snprintf(d->kind, sizeof d->kind, "movie");
    snprintf(d->id, sizeof d->id, "list:%s", lst[k].id);
    snprintf(d->nameAddon, sizeof d->nameAddon, "Trakt");
    d->base = TRAKT_BASE;
  }
  printf("[desc] %d Trakt row(s) offered (%d personal list(s))\n", n, nl);
  return n;
}

static int off(const Decl *d) {
  int i;
  // Trakt rows are opt-in: only what was switched on on this TV.
  if (row_eh_trakt(d->key2)) return !row_on_local(d->key2);
  if (insideOfCollectionVisible(d)) return 1;
  // An account that stored the Home selection (even zero rows) or brought
  // configured collections didn't automatically choose the manifest's hundreds
  // of catalogs. They stay available for Search, but don't become row requests
  // without an explicit choice in the account or on this TV.
  if ((cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(d->key2) && !row_on_local(d->key2)) return 1;
  // The choice made ON THE TV (Settings -> Home rows) comes first. It's local
  // on purpose and never goes up to the account — the lock is at the top of
  // cat_order.h and repeated in rows.h. Without this precedence, turning a row
  // off here would be undone by the next sync cycle.
  if (row_hidden(d->key2)) return 1;
  // The account applies along with the local file, not instead of it: whoever
  // turned a row off in the web app sees the TV agree, and whoever turned it
  // off only on the TV still counts.
  if (cat_order_hidden(d->key2, d->disable) && !row_on_local(d->key2)) return 1;
  for (i = 0; i < nPrefOff; i++)
    if (!strcmp(prefOff[i], d->key2) || !strcmp(prefOff[i], d->disable)) return 1;
  return 0;
}

// formatCatalogRowTitle (js/ui/screens/home/homeUtils.js:62): first letter
// upper case and, if the name does NOT already end with the type label, " -
// <type>". That's why Home shows "For You - Movie" and not "for you".
static void formatTitle(const char *name_str, const char *kind, char *dst, size_t size) {
  const char *label2 = i18n(ehChannel(kind) ? "Channels"
                            : strcmp(kind, "series") ? "Filme" : "S\xc3\xa9rie");
  const char *raw    = ehChannel(kind) ? "Channels"
                     : strcmp(kind, "series") ? "Movie" : "Series";
  size_t ln = strlen(name_str), lr = strlen(label2), lc = strlen(raw);
  int alreadyHas = 0;
  if (!name_str[0]) { snprintf(dst, size, "%s", label2); return; }
  if (ln >= lr && !strcasecmp(name_str + ln - lr, label2)) alreadyHas = 1;
  if (ln >= lc && !strcasecmp(name_str + ln - lc, raw))    alreadyHas = 1;
  if (alreadyHas) snprintf(dst, size, "%s", name_str);
  else       snprintf(dst, size, "%s - %s", name_str, label2);
  if (dst[0] >= 'a' && dst[0] <= 'z') dst[0] = (char)(dst[0] - 32);
}

// Reads <base>/manifest.json and appends the declared catalogs.
// `totalReal`, when not NULL, gets how many catalogs with valid type+id the
// manifest REALLY declares — including those past `max` that didn't fit in
// `saida`. Without this the caller (the per-addon quota, further down) can't
// SAY how many catalogs were left out by quota instead of pretending the addon
// only had `max` — issue #42(a), "some rows were not showing no matter what":
// the person saw the log say "8 catalog(s) declared" for an addon that really
// declares 40, with nothing pointing out the other 32 were cut here and not
// anywhere they could change.

// --- MANIFESTS DOWNLOADED EARLIER, AND IN PARALLEL ---------------------------
//
// MEASURED on the LG: "manifests read" came 7 s after "friends watching", and in
// those 7 s Home was already built and waiting — because the manifests only
// started AFTER Trakt finished, and one at a time. Neither wait is necessary: an
// addon's manifest depends neither on Trakt nor on the next addon's manifest.
//
// So the fetch starts at the FIRST instant of build(), on its own threads, and
// the read loop (still sequential, because the declaration QUOTA depends on
// order and on the previous addon's leftover) only waits for what hasn't
// arrived. With this TV's 4 addons the whole download fits within Trakt's time.
//
// The addon list can be swapped by sync midway: that's why the URL is COPIED at
// launch and the body is only handed to whoever asks for exactly that URL. An
// addon swapped midway simply doesn't find its body here and downloads as before
// — slower, never wrong.
#define MANI_MAX  32
#define MANI_THREADS  4
#define MANI_CACHE_MAX 12
static struct {
  char  url[ADD_REQUEST_URL_MAX];
  char *body_text;
  int   ready;      // 1 = attempt finished (body may be NULL)
} mani[MANI_MAX];

// MANIFEST BODY CACHE ACROSS CYCLES.
//
// Without this, maniDrop() freed the previous pass's bodies and re-downloaded
// ALL manifests on every desc_repeat() — including turned-off addons', which
// are still read because SEARCH looks for them (see readManifest). The cost is
// N HTTP GETs per cycle, and it's the overhead the owner saw in the log as
// "reloads everything again, even the disabled ones".
//
// The cache keeps its OWN copy (strdup) of the body, keyed by URL + addon list
// version. The version bumps on any list change (on/off, install, remove,
// addons_set_list), and since an addon's position in the list can change along
// with the version, invalidating by version is the only position-safe one — and
// it covers the common case (periodic sync with the identical list, desc_repeat
// triggered by a Trakt credential change): there the version doesn't change,
// all URLs match, and no manifest is re-downloaded.
//
// MEMORY LIMIT: only caches bodies smaller than MANI_CACHE_BYTES. Xperience
// declares 605 catalogs and its manifest is over 200 KB; on a Samsung with 6.7
// MiB of free heap (measured, issue #69) keeping 12 of those would be 2.4 MB
// persistent — risky. Large bodies are left out and re-download each cycle, as
// before; they're the minority and downloading them costs the same as today.
// With the 128 KB ceiling the worst case is ~1.5 MB (12 x 128 KB), and in
// practice ~300 KB (typical manifests are <30 KB).
#define MANI_CACHE_BYTES (128 * 1024)
static struct {
  char    url[ADD_REQUEST_URL_MAX];
  unsigned version;
  char   *body_text;
} maniCache[MANI_CACHE_MAX];

static int  maniN;
static pthread_mutex_t maniLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  maniCond  = PTHREAD_COND_INITIALIZER;
static int  maniNext;
// The pass the threads belong to. A thread from a PREVIOUS pass — left over
// when the addon list changes midway and nobody asks for that body — must not
// write over this pass's table nor mark `pronto` in another addon's place. It
// finds out here that it fell behind, throws its own download away and exits.
static unsigned maniGen;
static unsigned maniVersion;
static void registerSearchesManifest(int iAddon, const char *base,
                                    const char *body_text);

// --- manifest body cache -------------------------------------------------
// maniTake/readManifest take ownership of the body and free it. The cache keeps
// its OWN copy (strdup) under maniLock, independent of mani[]'s lifecycle —
// which spans a single pass. Both functions below run under maniLock.
static int maniCacheFind(const char *url, unsigned version) {
  int i;
  for (i = 0; i < MANI_CACHE_MAX; i++)
    if (maniCache[i].body_text && maniCache[i].version == version &&
        !strcmp(maniCache[i].url, url))
      return i;
  return -1;
}

// Puts `corpo` (already allocated) in the cache, associated with `url`+`versao`.
// If the cache is full, reuses the oldest entry (different version or the first
// with a body). Returns 1 if stored. Doesn't duplicate `corpo`: takes ownership
// of it.
static int maniCachePlace(const char *url, unsigned version, char *body_text) {
  int i, target = -1;
  if (!body_text) return 0;
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    if (!maniCache[i].body_text) { target = i; break; }
    // An entry with a different version is stale: reuse it.
    if (maniCache[i].body_text && maniCache[i].version != version) { target = i; break; }
  }
  if (target < 0) target = 0;   // todas vivas: sobrescreve a primeira (LRU simples)
  free(maniCache[target].body_text);
  maniCache[target].body_text = body_text;
  maniCache[target].version = version;
  snprintf(maniCache[target].url, sizeof maniCache[target].url, "%s", url);
  return 1;
}

// PUBLIC API (discovery.h) — unification with addons.c's probe. Same table,
// same lock; only the copy going out/in changes owner.
char *desc_manifest_cache_get(const char *url, unsigned version) {
  char *copy = NULL;
  int i;
  pthread_mutex_lock(&maniLock);
  i = maniCacheFind(url, version);
  if (i >= 0) {
    size_t n = strlen(maniCache[i].body_text);
    copy = malloc(n + 1);
    if (copy) memcpy(copy, maniCache[i].body_text, n + 1);
  }
  pthread_mutex_unlock(&maniLock);
  return copy;
}

void desc_manifest_cache_store(const char *url, unsigned version, const char *body_text) {
  size_t n;
  char *copy;
  if (!body_text || !*body_text) return;
  n = strlen(body_text);
  if (n >= MANI_CACHE_BYTES) return;   // same memory ceiling as the inner loop
  copy = malloc(n + 1);
  if (!copy) return;
  memcpy(copy, body_text, n + 1);
  pthread_mutex_lock(&maniLock);
  maniCachePlace(url, version, copy);   // takes ownership of the copy, not of the received `corpo`
  pthread_mutex_unlock(&maniLock);
}

// Frees the whole cache. Called on logout (desc_forget) so nothing leaks
// between accounts.
static void maniCacheClear(void) {
  int i;
  pthread_mutex_lock(&maniLock);
  for (i = 0; i < MANI_CACHE_MAX; i++) {
    free(maniCache[i].body_text);
    maniCache[i].body_text = NULL;
    maniCache[i].url[0] = 0;
    maniCache[i].version = 0;
  }
  pthread_mutex_unlock(&maniLock);
}

static void *threadManifest(void *u) {
  unsigned my2 = (unsigned)(uintptr_t)u;
  for (;;) {
    int my;
    char *body_text;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&maniLock);
    if (my2 != maniGen) {
      pthread_mutex_unlock(&maniLock); return NULL;
    }
    while (maniNext < maniN && mani[maniNext].ready) maniNext++;
    if (maniNext >= maniN) {
      pthread_mutex_unlock(&maniLock); return NULL;
    }
    my = maniNext++;
    snprintf(url, sizeof url, "%s", mani[my].url);
    pthread_mutex_unlock(&maniLock);
    body_text = net_download(url, 20);
    pthread_mutex_lock(&maniLock);
    if (my2 != maniGen) {
      pthread_mutex_unlock(&maniLock); free(body_text); return NULL;
    }
    // Search may open while Continue watching still loads its metadata.
    // Registering targets as soon as the manifest arrives lets you search
    // without waiting for the whole Home build.
    if (body_text && maniVersion == addons_version() && addons_active(my)) {
      char base[600];
      size_t n = strlen(url) - strlen("/manifest.json");
      if (n < sizeof base) {
        memcpy(base, url, n); base[n] = 0;
        registerSearchesManifest(my, base, body_text);
      }
    }
    mani[my].body_text = body_text;
    mani[my].ready = 1;
    // STORES IN THE CACHE its own copy, if the body fits the memory ceiling.
    // The copy lives while the list version doesn't change; the original body
    // is consumed by maniTake/readManifest and freed by them.
    if (body_text) {
      size_t n = strlen(body_text);
      if (n < MANI_CACHE_BYTES) {
        char *copy = malloc(n + 1);
        if (copy) { memcpy(copy, body_text, n + 1); maniCachePlace(url, addons_version(), copy); }
      }
    }
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniLock);
  }
}

// Kicks off the download of all manifests. Returns at once.
static void maniDrop(void) {
  int nAd = addons_n(), i, created = 0, pending = 0;
  unsigned version = addons_version();
  pthread_t threads[MANI_THREADS];
  pthread_mutex_lock(&maniLock);
  maniVersion = version;
  // Leftover from the previous pass (nobody asked, addon swapped midway): must
  // not become a leak nor be handed over as if it were this pass's.
  for (i = 0; i < maniN; i++) { free(mani[i].body_text); mani[i].body_text = NULL; }
  maniN = nAd > MANI_MAX ? MANI_MAX : nAd;
  for (i = 0; i < maniN; i++) {
    int cache;
    if (!addons_build_url(i, "/manifest.json", mani[i].url,
                          sizeof mani[i].url)) {
      mani[i].ready = 1;
      continue;
    }
    mani[i].ready = 0;
    // CACHE HIT: this addon's manifest was already downloaded in a pass with
    // the SAME list version (unchanged list). Reuse without network. The cache
    // copy is strdup'd into mani[i].corpo; the cache keeps its own and lives
    // for the next pass. maniTake/readManifest will free the copy that leaves
    // here, not the cache's.
    cache = maniCacheFind(mani[i].url, version);
    if (cache >= 0) {
      size_t n = strlen(maniCache[cache].body_text);
      char *copy = malloc(n + 1);
      if (copy) {
        memcpy(copy, maniCache[cache].body_text, n + 1);
        mani[i].body_text = copy;
        mani[i].ready = 1;
        if (addons_active(i))
          registerSearchesManifest(i, addons_base(i), copy);
      }
    }
  }
  maniNext = 0;
  maniGen++;
  // Nobody waits any longer for a `pronto` the past pass left pending.
  pthread_cond_broadcast(&maniCond);
  { unsigned g = maniGen;
    pthread_mutex_unlock(&maniLock);
  if (maniN < 1) return;
  // Cached slots may be in the first positions; the threads walk the whole
  // queue and skip those slots, instead of leaving the rest serial.
  for (i = 0; i < maniN; i++) if (!mani[i].ready) pending++;
  for (i = 0; i < MANI_THREADS && i < pending; i++) {
    if (pthread_create(&threads[created], NULL, threadManifest,
                       (void *)(uintptr_t)g) == 0) {
      pthread_detach(threads[created]);
      created++;
    }
  }
  // With no thread at all the body stays NULL and `pronto` stays 0: maniTake
  // notices nobody is downloading and downloads on its own thread, as always.
  if (pending && !created) {
    pthread_mutex_lock(&maniLock);
    maniN = 0;
    pthread_cond_broadcast(&maniCond);
    pthread_mutex_unlock(&maniLock);
  }
  }   // fecha o bloco `{ unsigned g = maniGen;`
}

// The manifest body for `url`, waiting for the download maniDrop started if
// it's still running. Ownership passes to the caller.
static char *maniTake(const char *url) {
  int i;
  char *body_text = NULL;
  pthread_mutex_lock(&maniLock);
  for (i = 0; i < maniN; i++) if (!strcmp(mani[i].url, url)) break;
  if (i < maniN) {
    unsigned g = maniGen;
    // The wait also ends when the pass turns over: then the body here no longer
    // serves anyone and the caller downloads on its own.
    while (!mani[i].ready && g == maniGen)
      pthread_cond_wait(&maniCond, &maniLock);
    if (g == maniGen) { body_text = mani[i].body_text; mani[i].body_text = NULL; }
  }
  pthread_mutex_unlock(&maniLock);
  return body_text;
}

// A SEARCH CATALOG MUST NOT BECOME A ROW.
//
// The Stremio protocol marks in each `extra` whether it's required:
// "extra":[{"name":"search","isRequired":true}] A catalog that REQUIRES `search`
// answers empty to the termless request Home makes — and Home has no term to give.
// Nothing here read that field, so these catalogs became rows, used a slot of the
// ceiling and came back empty EVERY TIME, the same ones. Measured on the LG, in
// every session, with one of them even getting the addon's "guaranteed slot":
// [desc] guaranteed slot: AIOStreams goes in at 11 (Debridio TMDB - Search -
// Movie) [desc] empty catalog: Debridio TMDB - Search - Movie It's part of #42's
// "some rows were not showing no matter what". They still serve SEARCH, which is
// what they exist for — they just stop pretending to be rows.
//
// ONLY `search`, AND THIS CORRECTS AN EARLIER RULE OF MINE. The first version cut
// ANY required extra, and MEASURED on the LG that dropped 247
// of 286 catalogs: real addons declare `{"name":"genre","isRequired":true}` and
// still answer the query with no genre at all. "Christian Bale - Movie" was one of
// those — it came with 12 titles in the previous session's log and vanished from
// Home. Declaring required is NOT the same as refusing without the parameter; the
// only requirement the app knows it can't satisfy is the search term, because it
// only exists when someone types.
//
// Walks the `extra` objects within this catalog's span. `extraSupported` (the old
// format) is a list of STRINGS, with no requiredness at all. REQUIRED NON-SEARCH
// EXTRA (Roro, 2026-12-07: "some rows didn't work, like the ones from Cinemeta").
// Cinemeta's "New" catalogs (movie/series `year`) declare `genre` as isRequired
// with the years as options, and its `last-videos` / `calendar-videos` require id
// lists. Asked bare, as the Home always did, they answer nothing. Stremio's rule:
// a required extra WITH options is sent with its first option (genre=2026); one
// WITHOUT options can never be a row. Returns 1 with "name=value" in `dst`, -1 for
// "required and unanswerable", 0 when nothing is required.
static int extraRequired(const char *p, const char *f, char *dst, size_t size) {
  const char *ex = js_array(p, f, "extra");
  if (dst && size) dst[0] = 0;
  while (ex && ex < f && *ex == '{') {
    const char *xf = js_end(ex);
    char name_str[48] = "", req[8] = "";
    if (!xf || xf > f) break;
    js_text_root_em(ex, xf, "name", name_str, sizeof name_str);
    { const char *r = strstr(ex, "\"isRequired\"");
      if (r && r < xf) {
        const char *v = r + 12;
        while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
        if (!strncmp(v, "true", 4)) snprintf(req, sizeof req, "1");
      } }
    if (req[0] && name_str[0] && strcmp(name_str, "search")) {
      const char *op = js_array(ex, xf, "options");
      char val[96] = "";
      if (op && op < xf) {
        if (*op == '"') {
          const char *q = op + 1; size_t k = 0;
          while (*q && *q != '"' && k + 1 < sizeof val) val[k++] = *q++;
          val[k] = 0;
        } else {
          // A bare number option (some manifests write years unquoted).
          const char *q = op; size_t k = 0;
          while (((*q >= '0' && *q <= '9') || *q == '-' || *q == '.') && k + 1 < sizeof val)
            val[k++] = *q++;
          val[k] = 0;
        }
      }
      if (!val[0]) return -1;
      if (dst && size) snprintf(dst, size, "%s=%s", name_str, val);
      return 1;
    }
    ex = js_next(xf);
  }
  // Legacy shape: "extraRequired":["genre"] with the values in "genres".
  { const char *rq = js_array(p, f, "extraRequired");
    if (rq && rq < f && *rq == '"' && strncmp(rq, "\"search\"", 8)) {
      const char *g = js_array(p, f, "genres");
      char val[96] = "";
      size_t k = 0;
      if (strncmp(rq, "\"genre\"", 7)) return -1;
      if (g && g < f && *g == '"') {
        const char *q = g + 1;
        while (*q && *q != '"' && k + 1 < sizeof val) val[k++] = *q++;
        val[k] = 0;
      }
      if (!val[0]) return -1;
      if (dst && size) snprintf(dst, size, "genre=%s", val);
      return 1;
    } }
  return 0;
}

// The defaults learned from the manifests, looked up when a row (or its "See
// all") is fetched. Keyed like the catalog names (base hash + type + id).
#define EXTRAPAD_MAX 64
static struct { unsigned long long baseHash; char kind[16], id[96], extra[160]; } extraPad[EXTRAPAD_MAX];
static int nExtraPad;
static pthread_mutex_t extraPadLock = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long hashTxt(const char *t) {
  unsigned long long h = 1469598103934665603ULL;
  for (; t && *t; t++) { h ^= (unsigned char)*t; h *= 1099511628211ULL; }
  return h;
}
static void extraPadStore(const char *base, const char *kind, const char *id,
                            const char *extra) {
  unsigned long long h = hashTxt(base);
  int i;
  pthread_mutex_lock(&extraPadLock);
  for (i = 0; i < nExtraPad; i++)
    if (extraPad[i].baseHash == h && !strcmp(extraPad[i].kind, kind) &&
        !strcmp(extraPad[i].id, id)) break;
  if (i == nExtraPad && nExtraPad < EXTRAPAD_MAX) nExtraPad++;
  if (i < EXTRAPAD_MAX) {
    extraPad[i].baseHash = h;
    snprintf(extraPad[i].kind, sizeof extraPad[i].kind, "%s", kind);
    snprintf(extraPad[i].id, sizeof extraPad[i].id, "%s", id);
    // URL-encoded value; the name part is plain ASCII in every manifest seen.
    { const char *eq = strchr(extra, '=');
      size_t z = 0;
      char *o = extraPad[i].extra;
      size_t cap = sizeof extraPad[i].extra;
      const unsigned char *c;
      if (!eq) { snprintf(o, cap, "%s", extra); }
      else {
        z = (size_t)snprintf(o, cap, "%.*s=", (int)(eq - extra), extra);
        for (c = (const unsigned char *)eq + 1; *c && z + 4 < cap; c++) {
          if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.')
            o[z++] = (char)*c;
          else z += (size_t)snprintf(o + z, cap - z, "%%%02X", *c);
        }
        o[z] = 0;
      } }
  }
  pthread_mutex_unlock(&extraPadLock);
}
// "" when the catalog needs nothing; else "genre=2026" (already encoded).
static void extraPadOf(const char *base, const char *kind, const char *id,
                       char *dst, size_t size) {
  unsigned long long h = hashTxt(base);
  int i;
  dst[0] = 0;
  pthread_mutex_lock(&extraPadLock);
  for (i = 0; i < nExtraPad; i++)
    if (extraPad[i].baseHash == h && !strcmp(extraPad[i].kind, kind) &&
        !strcmp(extraPad[i].id, id)) { snprintf(dst, size, "%s", extraPad[i].extra); break; }
  pthread_mutex_unlock(&extraPadLock);
}

static int requiresSearch(const char *p, const char *f) {
  const char *ex = strstr(p, "\"extra\"");
  const char *o;
  if (!ex || ex >= f) return 0;
  o = strchr(ex, '[');
  if (!o || o >= f) return 0;
  for (o = strchr(o, '{'); o && o < f; o = strchr(o + 1, '{')) {
    const char *fo = strchr(o, '}');
    const char *req, *name_str;
    if (!fo || fo > f) break;
    req = strstr(o, "\"isRequired\"");
    if (req && req < fo) {
      // Accepts `true` and `"true"`: some manifests write the boolean as text,
      // and rejecting only the first would leave the bug standing for them.
      const char *v = req + 12;
      while (*v && (*v == ':' || *v == ' ' || *v == '"')) v++;
      if (!strncmp(v, "true", 4)) {
        // THIS extra's `name`, not any "search" in the span: a catalog with a
        // required `genre` and an optional `search` is still a row.
        name_str = strstr(o, "\"name\"");
        if (name_str && name_str < fo) {
          const char *w = name_str + 6;
          while (*w && (*w == ':' || *w == ' ' || *w == '"')) w++;
          if (!strncmp(w, "search", 6)) return 1;
        }
      }
    }
  }
  // A required id list (Cinemeta's last-videos / calendar-videos) has no
  // value the Home could send: same fate as search-only.
  return extraRequired(p, f, NULL, 0) < 0;
}

static int catalogSearchable(const char *p, const char *f, const char *kind) {
  const char *ex = strstr(p, "\"extra\"");
  const char *sup = strstr(p, "\"extraSupported\"");
  if (strcmp(kind, "movie") && strcmp(kind, "series") && !ehChannel(kind))
    return 0;
  // Some manifests carry both formats. Checking each avoids losing search when
  // extraSupported appears before extra.
  if (ex && ex < f) {
    const char *sc = strstr(ex, "\"search\"");
    if (sc && sc < f) return 1;
  }
  if (sup && sup < f) {
    const char *sc = strstr(sup, "\"search\"");
    if (sc && sc < f) return 1;
  }
  return 0;
}

// Light scan, independent of the Home row quota. Manifest downloads are already
// parallel; search doesn't need to wait for Trakt/Simkl and Continue watching's
// /meta to know the searchable catalogs.
static void registerSearchesManifest(int iAddon, const char *base,
                                    const char *body_text) {
  const char *p, *end_pos;
  char addonId[96] = "", nameAddon[96] = "";
  if (!body_text || !base || !addons_active(iAddon)) return;
  end_pos = body_text + strlen(body_text);
  js_text_root(body_text, "id", addonId, sizeof addonId);
  js_text_root(body_text, "name", nameAddon, sizeof nameAddon);
  p = js_array(body_text, end_pos, "catalogs");
  while (p) {
    const char *f = js_end(p);
    char kind[8] = "", id[96] = "", name_str[96] = "", label2[96];
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id", id, sizeof id);
    if (kind[0] && id[0] && catalogSearchable(p, f, kind)) {
      js_text_root_em(p, f, "name", name_str, sizeof name_str);
      formatTitle(name_str, kind, label2, sizeof label2);
      desc_target_search(base, kind, id, label2,
                      nameAddon[0] ? nameAddon :
                      (addonId[0] ? addonId : "addon"));
    }
    p = js_next(f);
  }
}

// NAMES OF THE DECLARED CATALOGS, by (base, type, id) — issue #76. The account
// collection may come WITHOUT the source title (Xperience's export sends only
// addonId/type/catalogId), and the collection page showed "mdblist.13914 ·
// Movies" on the tab. The manifest has the name; it passes through here on
// every discovery pass, so it's kept for whoever asks. Xperience alone declares
// 605; keeping 1024 covers those and other addons without evicting the first
// tabs' names; the compact key below uses less memory than the old ring of 512
// with 300-byte URLs.
#define CATNAME_MAX 1024
// Xperience's configured URL can exceed 300 bytes. Keeping only the start
// prevented the name lookup when drawing the collection tab, which showed the
// raw catId. The key uses the WHOLE URL without copying the JWT for each
// registered catalog.
static struct { uint64_t baseHash; char kind[8], id[96], name_str[96]; } nameCat[CATNAME_MAX];
static int nNameCat, nameCatNext;
static pthread_mutex_t nameCatLock = PTHREAD_MUTEX_INITIALIZER;
// Only addon indexes: URLs with tokens stay once in addons.c, never multiplied
// by a manifest's hundreds of catalogs.
#define DISC_CAT_MAX 4096
static DescCatalog *discCats;
static int nDiscCats, capDiscCats;
static pthread_mutex_t discCatsLock = PTHREAD_MUTEX_INITIALIZER;
static void registerDiscover(int addon, const char *kind, const char *id,
                              const char *name_str, const char *nameAddon,
                              int acceptsGenre) {
  if (strcmp(kind, "movie") && strcmp(kind, "series")) return;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (discCats[i].addon == addon && !strcmp(discCats[i].kind, kind) &&
        !strcmp(discCats[i].id, id)) { pthread_mutex_unlock(&discCatsLock); return; }
  if (nDiscCats == capDiscCats && capDiscCats < DISC_CAT_MAX) {
    int newCap = capDiscCats ? capDiscCats * 2 : 64;
    if (newCap > DISC_CAT_MAX) newCap = DISC_CAT_MAX;
    DescCatalog *new_one = realloc(discCats, sizeof *new_one * (size_t)newCap);
    if (new_one) { discCats = new_one; capDiscCats = newCap; }
  }
  if (nDiscCats < capDiscCats) {
    DescCatalog *c = &discCats[nDiscCats++];
    c->addon = addon;
    snprintf(c->kind, sizeof c->kind, "%s", kind);
    snprintf(c->id, sizeof c->id, "%s", id);
    snprintf(c->name_str, sizeof c->name_str, "%s", name_str[0] ? name_str : id);
    snprintf(c->nameAddon, sizeof c->nameAddon, "%s", nameAddon);
    c->acceptsGenre = acceptsGenre;
  }
  pthread_mutex_unlock(&discCatsLock);
}
int desc_discover_n(const char *kind) {
  int n = 0;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (!kind || !strcmp(discCats[i].kind, kind)) n++;
  pthread_mutex_unlock(&discCatsLock);
  return n;
}
int desc_discover_item(const char *kind, int idx_, DescCatalog *dst) {
  int ok = 0;
  if (!dst || idx_ < 0) return 0;
  pthread_mutex_lock(&discCatsLock);
  for (int i = 0; i < nDiscCats; i++)
    if (!kind || !strcmp(discCats[i].kind, kind)) {
      if (idx_-- == 0) { *dst = discCats[i]; ok = 1; break; }
    }
  pthread_mutex_unlock(&discCatsLock);
  return ok;
}
static uint64_t hashBaseCatalog(const char *base) {
  uint64_t h = UINT64_C(14695981039346656037);
  for (const unsigned char *p = (const unsigned char *)base; *p; p++) {
    h ^= *p;
    h *= UINT64_C(1099511628211);
  }
  return h;
}
static void registerNameCatalog(const char *base, const char *kind, const char *id, const char *name_str) {
  int i;
  if (!base || !name_str || !name_str[0]) return;
  uint64_t baseHash = hashBaseCatalog(base);
  pthread_mutex_lock(&nameCatLock);
  for (i = 0; i < nNameCat; i++)
    if (nameCat[i].baseHash == baseHash && !strcmp(nameCat[i].kind, kind) && !strcmp(nameCat[i].id, id)) break;
  if (i == nNameCat) { i = nameCatNext; nameCatNext = (nameCatNext + 1) % CATNAME_MAX; if (nNameCat < CATNAME_MAX) nNameCat++; }
  nameCat[i].baseHash = baseHash;
  snprintf(nameCat[i].kind, sizeof nameCat[i].kind, "%s", kind);
  snprintf(nameCat[i].id, sizeof nameCat[i].id, "%s", id);
  snprintf(nameCat[i].name_str, sizeof nameCat[i].name_str, "%s", name_str);
  pthread_mutex_unlock(&nameCatLock);
}
const char *desc_name_catalog(const char *base, const char *kind, const char *id) {
  static char out2[96];
  int i;
  out2[0] = 0;
  if (!base || !base[0] || !kind || !id) return out2;
  uint64_t baseHash = hashBaseCatalog(base);
  pthread_mutex_lock(&nameCatLock);
  for (i = 0; i < nNameCat; i++)
    if (nameCat[i].baseHash == baseHash && !strcmp(nameCat[i].kind, kind) && !strcmp(nameCat[i].id, id)) {
      snprintf(out2, sizeof out2, "%s", nameCat[i].name_str); break; }
  pthread_mutex_unlock(&nameCatLock);
  return out2;
}

// --- WHICH CATALOGS THE QUOTA READS (issue #126) ------------------------------
//
// The per-addon quota (build, "PER-ADDON QUOTA") lets each addon declare up to N
// catalogs, and up to 1.4.5 the N were the manifest's FIRST ones. The reporter's
// Ultra MAX declares 174 and the quota was 32: "[desc] Ultra MAX: 32 catalog(s)
// declared (quota 32, manifest has 174 — 142 left out by quota)". The catalog
// the person wanted was among the 142, and nothing they did on the TV or the
// account brought it — Home's row limit never even saw it, and the Home rows
// screen didn't list it to be chosen.
//
// NOW THE QUOTA CHOOSES, in the order the app itself builds Home (the pure rule
// is in cat_quota.c, with its own test; here only the level is stated):
// 0. chosen ON THE TV (rows.c: on and on Home, or queued);
// 1. in the ACCOUNT's catalog order (cat_order.c), at its position;
// 2. in the old local file's order (fileiras.txt, prefOrder);
// 3. the rest, in manifest order — the previous behaviour;
// 4. turned off (in any of the choices, or swallowed by a visible collection):
// never becomes a row, so it only gets a leftover slot. Memory stays the same
// (the Decl array is the same, with the same ceiling); the cost is a second
// manifest scan, without network.
static int prioCatalog(const char *key2, const char *disable,
                        const char *base, const char *kind, const char *id,
                        int *pos) {
  int k, n;
  *pos = 0;
  if ((cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(key2) && !row_on_local(key2))
    return QUOTA_OFF;
  if (insideOfCollectionVisibleBase(base, kind, id) || row_hidden(key2) ||
      (cat_order_hidden(key2, disable) && !row_on_local(key2)))
    return QUOTA_OFF;
  for (k = 0; k < nPrefOff; k++)
    if (!strcmp(prefOff[k], key2) || !strcmp(prefOff[k], disable))
      return QUOTA_OFF;
  if ((k = row_chosen(key2)) >= 0) { *pos = k; return QUOTA_CHOSEN_TV; }
  n = cat_order_n();
  for (k = 0; k < n; k++)
    if (!strcmp(cat_order_key(k), key2)) { *pos = k; return QUOTA_ORDER_ACCOUNT; }
  for (k = 0; k < nPrefOrder; k++)
    if (!strcmp(prefOrder[k], key2)) { *pos = k; return QUOTA_ORDER_LOCAL; }
  return QUOTA_MANIFEST;
}

// The catalogs the quota left out THIS pass, so build() registers them in
// rows.c AFTER the candidates (row_register_if_fits). If they went in first, on
// a new list they'd take the first enabled positions and the next pass's Home
// would be made of them. Only the discovery thread touches it.
typedef struct { char key2[192], title_text[96], addon[64], kind[8]; } OutsideQuota;
static OutsideQuota *outsideQuota;
static int nOutsideQuota, capOutsideQuota;
static void outsideQuotaStore(const Decl *d) {
  if (nOutsideQuota >= capOutsideQuota) {
    int cap = capOutsideQuota ? capOutsideQuota * 2 : 64;
    OutsideQuota *new_one;
    if (cap > ROW_MAX) cap = ROW_MAX;
    if (nOutsideQuota >= cap) return;          // a tabela de fileiras nem caberia
    new_one = (OutsideQuota *)realloc(outsideQuota, sizeof *outsideQuota * (size_t)cap);
    if (!new_one) return;
    outsideQuota = new_one; capOutsideQuota = cap;
  }
  snprintf(outsideQuota[nOutsideQuota].key2, sizeof outsideQuota[nOutsideQuota].key2, "%s", d->key2);
  snprintf(outsideQuota[nOutsideQuota].title_text, sizeof outsideQuota[nOutsideQuota].title_text, "%s", d->title_text);
  snprintf(outsideQuota[nOutsideQuota].addon, sizeof outsideQuota[nOutsideQuota].addon, "%s", d->nameAddon);
  snprintf(outsideQuota[nOutsideQuota].kind, sizeof outsideQuota[nOutsideQuota].kind, "%s", d->kind);
  nOutsideQuota++;
}
static void outsideQuotaRelease(void) {
  free(outsideQuota); outsideQuota = NULL; nOutsideQuota = capOutsideQuota = 0;
}

// FIRST SCAN: only decides. Returns a 0/1 array per ELIGIBLE catalog (valid
// type+id and not requiring search), in manifest order, saying which the quota
// reads — or NULL when all fit (the common case, no extra cost beyond counting)
// or when memory ran out (the old rule applies).
static char *chooseByQuota(const char *body_text, const char *end_pos,
                              const char *addonId, const char *base, int max,
                              int *nEligible, int *promoted) {
  const char *p = js_array(body_text, end_pos, "catalogs");
  QuotaPrio *pr = NULL;
  int n = 0, cap = 0;
  char *chosen;
  if (promoted) *promoted = 0;
  while (p) {
    const char *f = js_end(p);
    char kind[8] = "", id[96] = "", name_str[96] = "", key2[192], disable[352];
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id", id, sizeof id);
    js_text_root_em(p, f, "name", name_str, sizeof name_str);
    if (kind[0] && id[0] && !requiresSearch(p, f)) {
      if (n >= cap) {
        QuotaPrio *new_one;
        cap = cap ? cap * 2 : 64;
        new_one = (QuotaPrio *)realloc(pr, sizeof *pr * (size_t)cap);
        if (!new_one) { free(pr); return NULL; }
        pr = new_one;
      }
      // The SAME two keys readManifest builds for the Decl.
      snprintf(key2, sizeof key2, "%s_%s_%s", addonId[0] ? addonId : base, kind, id);
      snprintf(disable, sizeof disable, "%s_%s_%s_%s", base, kind, id, name_str);
      pr[n].level = prioCatalog(key2, disable, base, kind, id, &pr[n].pos);
      n++;
    }
    p = js_next(f);
  }
  *nEligible = n;
  if (n <= max) { free(pr); return NULL; }
  chosen = (char *)malloc((size_t)n);
  if (chosen) {
    int k = quota_choose(pr, n, max, chosen);
    if (promoted) *promoted = k;
  }
  free(pr);
  return chosen;
}

// The addon list version the pass read the manifests with (see ghost pruning in
// build()). Only the discovery thread touches it.
static unsigned versionManifests;

// Catalogs that only answer with search, summed over the pass: they no longer
// go into the Decl array (they don't use quota), and the log line that counted
// them stays.
static int nSoSearchBack;

// `ativo` = 0 for an addon TURNED OFF in the account: the manifest is read the
// same way (addons_manifest_read learns the id — row pruning and the account's
// collections need it) and the catalog names are registered, but no catalog
// becomes a row candidate, is "out of quota" or becomes a search target. Until
// the `addons_has_catalog(i)` guard was removed (see the quota loop, in
// build()) that was the effect, indirectly; without it, Pluto TV, Minha TV,
// FrostView and Fenix TV — turned off in the owner's account — got rows and
// even a guaranteed slot on the C9's Home (24/09), and their sources stayed out
// of the queries. Off is off in both places.
static int readManifest(int iAddon, const char *base, Decl *out2, int max,
                         int active, int *totalReal, int *promoted) {
  char url[ADD_REQUEST_URL_MAX], addonId[96] = "", name_str[96], kind[8], id[96];
  char *body_text, *chosen;
  const char *p, *end_pos;
  int n = 0, total = 0, e = 0, nEleg = 0;
  if (!addons_build_url(iAddon, "/manifest.json", url, sizeof url)) return 0;
  // Already started in parallel at the start of build(); only hits the network
  // here when this addon wasn't in the list at that moment.
  body_text = maniTake(url);
  if (!body_text) body_text = net_download(url, 20);
  if (!body_text) return 0;
  end_pos = body_text + strlen(body_text);
  // THE SAME BODY SERVES BOTH READERS. See addons_manifest_read: without this
  // line the addon's id and capabilities were only learned by whoever opened
  // the addons screen in Settings, and without the id no account collection
  // found its own addon's URL (issue #10).
  addons_manifest_read(iAddon, body_text);
  // ROOT key: a manifest also has "id" inside catalogs[] and behaviorHints, and
  // some addons write "catalogs" before "id" — the raw read brought a CATALOG's
  // id as if it were the addon's. See js_text_root.
  js_text_root(body_text, "id", addonId, sizeof addonId);
  chosen = active ? chooseByQuota(body_text, end_pos, addonId, base, max, &nEleg, promoted)
                   : NULL;
  if (!active && promoted) *promoted = 0;
  p = js_array(body_text, end_pos, "catalogs");
  // No `n < max` in the condition: the row array can fill up, but the scan
  // continues to the end of the manifest because SEARCH catalogs tend to be at
  // its end (Xperience puts its own at 603/604 of 605). What stops writing is
  // the `if (n < max)` inside.
  while (p) {
    const char *f = js_end(p);
    kind[0] = id[0] = name_str[0] = 0;
    js_text(p, f, "type", kind, sizeof kind);
    js_text(p, f, "id",   id,   sizeof id);
    // OBJECT ROOT, not the first occurrence in the span. Bingecat writes
    // `extra: [{name:"skip"}, {name:"genre"}, ...]` BEFORE `name`, and js_text
    // returned the first extra's name: its rows showed as "Skip
    // - Movie", "Genre - Series" and "Search - Movie" in Settings and the log.
    //   It was that label, not the manifest, that made issue #24 look like a
    //   case of "catalog requiring a parameter" — "Search - Movie" was an
    //   ordinary catalog whose first extra was called search. The same trap
    //   already described for the addon's "id" (js_text_root), one level down.
    js_text_root_em(p, f, "name", name_str, sizeof name_str);
    // Without a type or id you can't build the catalog URL; and a catalog that
    // doesn't answer is worse than one row less.
    if (kind[0] && id[0]) {
      Decl local, *d;
      int requires = requiresSearch(p, f), store = 0;
      registerNameCatalog(base, kind, id, name_str);
      { char xp[140];
        if (extraRequired(p, f, xp, sizeof xp) > 0) extraPadStore(base, kind, id, xp); }
      if (!active) { p = js_next(f); continue; }
      if (!requires) {
        char addonName[96] = "";
        const char *extra = js_array(p, f, "extra");
        int acceptsGenre = 0;
        while (extra) {
          const char *xf = js_end(extra);
          char xname[32] = "";
          js_text(extra, xf, "name", xname, sizeof xname);
          if (!strcmp(xname, "genre")) { acceptsGenre = 1; break; }
          extra = js_next(xf);
        }
        if (!acceptsGenre && until(p, f, "\"genre\""))
          acceptsGenre = 1; // formato legado em extraSupported
        js_text_root(body_text, "name", addonName, sizeof addonName);
        registerDiscover(iAddon, kind, id, name_str,
                          addonName[0] ? addonName : addonId, acceptsGenre);
      }
      // WHICH ONES THE QUOTA READS comes from chooseByQuota; with no choice
      // (all fit, or memory ran out) the old rule applies, the first until
      // full. A catalog requiring search never goes in: it's removed right
      // after in build(), and up to 1.4.5 it took a quota slot until then.
      if (requires) nSoSearchBack++;
      else {
        store = (chosen && e < nEleg) ? chosen[e] : (n < max);
        if (n >= max) store = 0;
        e++;
        total++;
      }
      // Outside the array: uses a scratch Decl only to decide/register search.
      d = store ? &out2[n] : &local;
      memset(d, 0, sizeof *d);
      d->base = base;
      // SEARCH: looks for "search" inside THIS catalog's
      // `extra`/`extraSupported` block (the [p,f) span is its object, so it
      // doesn't leak to the neighbour).
      //
      // Only movies and series. Akashi declares search on `event` and `channel`
      // too, and AIOStreams on `collections` — types this app has no screen to
      // show. Querying would be traffic that turns into nothing.
      { d->searchable = catalogSearchable(p, f, kind);
        // Registers HERE, not later by scanning the Decl array.
        //
        // Xperience declares 605 catalogs and puts the two SEARCH ones in the
        // two LAST positions (603 and 604). Any ceiling on the Home row array —
        // 64, 256, whatever number — cuts exactly the catalogs search cares
        // about. The two subjects have no reason to share a
        // limit: it's 16 search targets against hundreds of rows.
        if (d->searchable) {
          char label2[96], nameAddon[96] = "";
          // MANIFEST root: "name" also exists in each catalogs[] and some
          // manifests write catalogs before name (see addons.c).
          js_text_root(body_text, "name", nameAddon, sizeof nameAddon);
          formatTitle(name_str, kind, label2, sizeof label2);
          desc_target_search(base, kind, id, label2,
                          nameAddon[0] ? nameAddon
                                       : (addonId[0] ? addonId : "addon"));
        } }
      d->requiresStop = requires;
      snprintf(d->kind, sizeof d->kind, "%s", kind);
      snprintf(d->id,   sizeof d->id,   "%s", id);
      snprintf(d->key2, sizeof d->key2, "%s_%s_%s",
               addonId[0] ? addonId : base, kind, id);
      snprintf(d->disable, sizeof d->disable, "%s_%s_%s_%s", base, kind, id, name_str);
      formatTitle(name_str, kind, d->title_text, sizeof d->title_text);
      // The addon's readable name, for the "from <addon>" line under the
      // results row title. The manifest has `name`; without it the id stays.
      { char an[96] = "";
        js_text_root(body_text, "name", an, sizeof an);
        snprintf(d->nameAddon, sizeof d->nameAddon, "%s",
                 an[0] ? an : (addonId[0] ? addonId : "addon")); }
      if (store) n++;
      else if (!requires) outsideQuotaStore(d);
    }
    p = js_next(f);
  }
  free(chosen);
  free(body_text);
  if (totalReal) *totalReal = total;
  return n;
}

// --- READING CATALOGS IN PARALLEL -------------------------------------------
//
// It was up to 16 SERIAL GETs, 25 s timeout each. Measured on the Mac: 8.7 s
// between the first row appearing (4.0 s) and the catalog being complete (12.8
// s), and on the TV it's worse. They're INDEPENDENT requests — nothing in
// readCatalog/ofMeta touches shared state (the genre table is const), and
// net_download already runs on three threads in search.
//
// ROW ORDER MUST BE PRESERVED: it comes from art/fileiras.txt and is the
// owner's preference. That's why each thread writes into ITS OWN bucket and the
// builder walks in order, waiting for bucket k to be ready. The result is the
// same order as before, taking the time of the LONGEST request instead of the
// SUM.
#define CAT_THREADS 3

typedef struct {
  const Decl *d;        // only for the builder; the thread reads the copies below
  char base[800], kind[8], id[96];
  CatItem items[MAX_BY_ROW];
  int  n;
  int  answered;
  int  ready;
  int  kickoff;         // quem monta desistiu de esperar (ver CAT_ESPERA_*)
  unsigned long long startMs;   // when a thread took it; 0 = queued
} TaskCat;

// A ROUND HAS SHARED OWNERSHIP: the builder and each thread. The last to let go
// frees it. That's what lets the builder carry on without pthread_join — with a
// catalog dropped for being slow, or a pass doomed midway — and the thread
// finish its request without writing into anyone's memory.
typedef struct {
  TaskCat *t;
  int nT, next, refs, closed;
  unsigned long long startMs, lastReadyMs;
} RoundCat;

// THE SLOW CATALOG CEILING. Both must hold together, with the round's queue
// already empty: CAT_WAIT_SILENCE_MS without ANY catalog finishing, and this
// one on air for CAT_WAIT_MIN_MS. The first separates "the network is slow for
// everyone" (then all keep arriving and nobody is dropped) from "only one is
// hanging"; the second protects a catalog that only started late. The network
// timeout stays 8 s (readCatalog); this is how long HOME waits, not how long
// the request lives.
#ifndef CAT_WAIT_SILENCE_MS
#define CAT_WAIT_SILENCE_MS 2500
#endif
#ifndef CAT_WAIT_MIN_MS
#define CAT_WAIT_MIN_MS      4000
#endif

// Recovers the last good answer for the same row. The published catalog may be
// the previous startup's snapshot; keeping the window by KEY stops a timeout
// from turning a partial answer into a visual reorder. The copy is made before
// the next publish, while the indexes still point at the block currently drawn.
static int linePrev(const char *key2, CatItem *out2, int max,
                         CatRow *meta) {
  // The live catalogue can belong to a previous profile even while that
  // profile's add-on URL remains configured. Without the accepted snapshot
  // for the current owner/profile/config, none of its item bodies are safe to
  // reuse.
  if (!home_state_context_valid() || !home_state_has_row(key2)) return 0;
  return cat_copy_row(key2, out2, max, meta);
}

static int rowBuilt(const CatRow *v, int n, const char *key2) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(v[i].key2, key2)) return 1;
  return 0;
}

static int rowCanBePreserved(const CatRow *f) {
  if (!f || !f->key2[0]) return 0;
  if (row_eh_trakt(f->key2) && !row_on_local(f->key2)) return 0;
  if (f->base[0] && (cat_order_has_config() || col_has_account()) &&
      !cat_order_selected(f->key2) && !row_on_local(f->key2)) return 0;
  return home_state_context_valid() &&
         home_state_has_row(f->key2);
}

static void sortBySnapshot(CatRow *row_i, int n) {
  int i;
  if (!row_i || n < 2 || !home_state_context_valid()) return;
  for (i = 1; i < n; i++) {
    CatRow current = row_i[i];
    int rank = home_state_order_row(current.key2), j = i;
    while (j > 0) {
      int prev = home_state_order_row(row_i[j - 1].key2);
      if (prev < 0 || (rank >= 0 && prev <= rank)) break;
      row_i[j] = row_i[j - 1];
      j--;
    }
    row_i[j] = current;
  }
}

// A missing manifest/timeout is not an order to erase the previous structure.
// Reattaches the rows not yet produced this round, keeping the snapshot's key
// and good items. New rows still only come in when they were declared and
// answered this round.
static void preserveRowsMissing(CatItem **batch, int *n, int *cap,
                                       CatRow *row_i, int *nRow) {
  int r;
  CatItem tmp[MAX_BY_ROW];
  if (!batch || !*batch || !n || !cap || !row_i || !nRow) return;
  for (r = 0; r < cat_n_rows() && *nRow < CAT_ROW_MAX; r++) {
    const CatRow *old = cat_row(r);
    int got, need;
    if (!old || !old->key2[0] || rowBuilt(row_i, *nRow, old->key2)) continue;
    // Reuse bytes only from the accepted snapshot for this exact owner,
    // profile, and configuration. A still-configured URL does not make items
    // from the previous profile safe to copy.
    if (!rowCanBePreserved(old)) continue;
    got = linePrev(old->key2, tmp, MAX_BY_ROW, NULL);
    if (!got && !old->state) continue;
    need = *n + got;
    if (need > *cap) {
      int target = *cap ? *cap * 2 : 128;
      while (target < need) target *= 2;
      CatItem *new_one = realloc(*batch, sizeof(CatItem) * (size_t)target);
      if (!new_one) return;
      *batch = new_one; *cap = target;
    }
    if (got) memcpy(*batch + *n, tmp, sizeof(CatItem) * (size_t)got);
    row_i[*nRow] = *old;
    row_i[*nRow].ini = *n; row_i[*nRow].n = got;
    (*n) += got; (*nRow)++;
  }
}

static pthread_mutex_t catLock = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long descNowMs(void);

// Sob catLock.
static void roundReleaseLocked(RoundCat *r) {
  if (--r->refs == 0) { free(r->t); free(r); }
}
// The builder is done with the round (whole, or gave up): no thread takes a new
// request from it, and the last to leave frees it.
static void roundRelease(RoundCat *r) {
  pthread_mutex_lock(&catLock);
  r->closed = 1;
  roundReleaseLocked(r);
  pthread_mutex_unlock(&catLock);
}

static void *threadCatalog(void *u) {
  RoundCat *r = u;
  for (;;) {
    int my, got, answered = 0;
    TaskCat *t;
    pthread_mutex_lock(&catLock);
    if (r->closed || r->next >= r->nT) {
      roundReleaseLocked(r);
      pthread_mutex_unlock(&catLock);
      return NULL;
    }
    my = r->next++;
    t = &r->t[my];
    t->startMs = descNowMs();
    pthread_mutex_unlock(&catLock);

    got = readCatalog(t->base, t->kind, t->id, t->items,
                      MAX_BY_ROW, MAX_BY_ROW, &answered);

    pthread_mutex_lock(&catLock);
    t->n = got;
    t->answered = answered;
    t->ready = 1;
    r->lastReadyMs = descNowMs();
    pthread_mutex_unlock(&catLock);
  }
}

// "Continue watching" from local progress (progress.c), in the same format
// trakt_resume returns: imdb (composite for series), type, percentage,
// season/episode. Art and text come from the profile's addon.
static int containsNoBox(const char *text, const char *span) {
  size_t n = strlen(span);
  for (; text && *text; text++)
    if (!strncasecmp(text, span, n)) return 1;
  return 0;
}

static int addonMetaPreferred(const char *id) {
  int best = -1;
  for (int i = 0; i < addons_n(); i++) {
    if (!addons_meta_takes(i, "series", id) ||
        containsNoBox(addons_name(i), "cinemeta") ||
        containsNoBox(addons_base(i), "cinemeta.strem.io")) continue;
    if (best < 0 || containsNoBox(addons_name(i),"xperience")) {
      best = i;
      if (containsNoBox(addons_name(i),"xperience")) break;
    }
  }
  return best;
}

/* Compatibility entry points for the existing menus. All state and work are
 * owned by watch_service; discovery only reads its published snapshot. */
int desc_resume_ready(int profile,unsigned addonsVersion) {
  return cw_service_ready(profile,addonsVersion);
}
void desc_redo_resume(void) { cw_service_refresh(); }
int desc_remove_resume(const char *id,int season,int episode) {
  return cw_service_remove(id,season,episode);
}
int desc_restore_resume(const char *id) { return cw_service_restore(id); }

// THE ORDER OF ROW CANDIDATES, with the preferences of NOW.
//
// It moved out of build() to answer two questions with the same rule:
// the build (registrar=1: renames, registers in rows.c and logs who got a
// guaranteed slot) and the check at its end, when the structure changed midway
// (registrar=0, no side effect in rows.c): "with the new structure, would a
// build ask for some catalog this one didn't?". Two copies of the rule would
// diverge on the first change, and the check would end up answering about an
// order nobody builds.
//
// `nPinned` is how many synthetic rows (Continue/Friends) already take the
// ceiling. Returns how many `decls` indexes were written to `ordem`.
static int sortCandidates(Decl *decls, int nDecl, int *order, int nPinned,
                             int register_, int *ceilingOut) {
  int nOrder = 0, j, k;
  char watched2[DECL_MAX];
  memset(watched2, 0, sizeof watched2);
  for (k = 0; k < nPrefOrder; k++)
    for (j = 0; j < nDecl; j++)
      if (!watched2[j] && !strcmp(decls[j].key2, prefOrder[k])) {
        order[nOrder++] = j; watched2[j] = 1; break;
      }
  // INTERLEAVED BY ADDON, not in the order manifests were read. It's the SAME
  // bug the declaration quota fixed one level down ("the bug isn't the addon's
  // nor its manifest's: it's whoever shares out the slots"), and it came back
  // here: Home only asks for the first N of this list, and in raw order the N
  // were all from the first addon.
  //
  // MEASURED on the owner's LG while investigating #37: 124 catalogs declared,
  // 6 become rows, Xperience declares 72 and comes first — FrostView, with ONE
  // catalog, was 124th and never requested. Someone who had just installed an
  // addon couldn't see anything from it.
  //
  // Each addon gets its FIRST row before anyone gets a second; within an addon,
  // manifest order. Those with a saved preference already left in the loop
  // above and don't take part in this split.
  { int nAd2 = addons_n();
    for (;;) {
      int took = 0, i2;
      for (i2 = 0; i2 < nAd2; i2++) {
        const char *b = addons_base(i2);
        if (!b || !b[0]) continue;
        for (j = 0; j < nDecl; j++)
          if (!watched2[j] && decls[j].base && !strcmp(decls[j].base, b)) {
            order[nOrder++] = j; watched2[j] = 1; took = 1; break;
          }
      }
      if (!took) break;
    } }
  // Leftover: a declaration whose base matches no addon in the current list.
  for (j = 0; j < nDecl; j++) if (!watched2[j]) order[nOrder++] = j;

  // The ACCOUNT's order over the local order, and the rule is UNION, not
  // replacement: cat_order_merge pulls forward what the remote knows, in its
  // order, and leaves everything else at the end as it was. Applying the raw
  // remote order would remove catalogs that came to exist after it was saved —
  // that was the `{"localItems":54,"remoteItems":43}` on every boot on the
  // OLED65C9, with Home rewritten and never converging.
  if (cat_order_has_order() && nOrder > 0) {
    const char *keys[DECL_MAX];
    int out2[DECL_MAX], before[DECL_MAX], q;
    for (q = 0; q < nOrder; q++) keys[q] = decls[order[q]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nOrder);
    q = cat_order_merge(keys, nOrder, out2, DECL_MAX);
    for (j = 0; j < q; j++) order[j] = before[out2[j]];
    nOrder = q;
  }

  // LOCAL ORDER OVER THE ACCOUNT'S, same union rule and one more
  // reason: cat_order.c is READ ONLY because the TV can't push back (the lock
  // is at the top of cat_order.h), so without this precedence the order the
  // person arranges here would be undone by the next sync.
  if (row_has_order() && nOrder > 0) {
    const char *keys[DECL_MAX];
    int out2[DECL_MAX], before[DECL_MAX], q;
    for (q = 0; q < nOrder; q++) keys[q] = decls[order[q]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nOrder);
    q = row_merge(keys, nOrder, out2, DECL_MAX);
    for (j = 0; j < q; j++) order[j] = before[out2[j]];
    nOrder = q;
  }

  if (register_) {
    // customTitles beats the manifest name. Applied to ALL candidates, not only
    // the requested ones: this title is what the Settings screen shows, and
    // showing the raw manifest name there while Home shows the renamed one
    // would be the same row with two names.
    for (k = 0; k < nOrder; k++) {
      Decl *d = &decls[order[k]];
      int t;
      for (t = 0; t < nPrefTitle; t++)
        if (!strcmp(prefTitle[t].key2, d->key2)) {
          snprintf(d->title_text, sizeof d->title_text, "%s", prefTitle[t].title_text);
          break;
        }
    }
    // REGISTERS ALL CANDIDATES, including the disabled ones and those below the
    // limit. That's what lets the Settings screen PROMOTE a catalog
    // that doesn't make it today: if it listed only the requested rows, the
    // limit would become a cage and nothing outside it could be chosen. The
    // registry ceiling is rows.h's ROW_MAX, not the drawn rows'. THE ADDON NAME
    // AND TYPE GO ALONG: here, and only here, are they known — the Settings
    // screen needs them to say where the row comes from. `-1` in items because
    // at this point no catalog has been requested yet; home.c knows the count.
    for (k = 0; k < nOrder && k < ROW_MAX; k++)
      row_register(decls[order[k]].key2, decls[order[k]].title_text,
                    decls[order[k]].nameAddon, decls[order[k]].kind, -1);
    row_write_log();
  }

  // ROW CEILING: the number chosen in Settings (7 by default), limited by the
  // array's CAT_ROW_MAX. It cuts what will be REQUESTED from the network, not
  // the drawing: seven rows must cost seven GETs, otherwise the setting saves
  // pixels and not work. `nRow` already counts "Continue watching" and "Friends
  // watching" — they're rows on screen like the others.
  int ceiling = row_limit();
  if (ceiling > CAT_ROW_MAX) ceiling = CAT_ROW_MAX;
  if (ceilingOut) *ceilingOut = ceiling;

  // ONE GUARANTEED SLOT PER ADDON, and it comes AFTER both orders.
  //
  // The per-addon split (up above) only governs what the account doesn't order,
  // and that wasn't enough: MEASURED on the owner's LG with the seven addons,
  // the six rows stayed the account's and FrostView — one catalog, just
  // installed — stayed invisible. The account order alone already has more than
  // six catalogs, so the budget runs out before the split is reached. I had
  // said in issue #37 that the split fixed it; it didn't, and the correction is
  // posted there.
  //
  // Here the rule is stronger and its price is stated: an addon that would get
  // ZERO rows takes the slot of an addon that already has more than one, as
  // late as possible within the window. That deliberately touches an order the
  // person arranged in the web app — what's gained is the guarantee that
  // installing an addon shows something from it, which is the question the
  // issue brings. Whoever already shows doesn't lose their slot; what's lost is
  // the SECOND row of someone with two.
  //
  // RESTRICTED ON 24/09, owner's decision (the rule and the whys are in
  // cat_quota.h, quota_slot_guaranteed): only for a NEW addon, never over one's
  // own order, never with a disabled row. On the C9 it put Pluto TV, Minha TV,
  // FrostView and Fenix TV — turned off in the account — and the Meu Futebol
  // they had removed from Home into positions 11 to 13 of a hand-arranged
  // order.
  { int nAd3 = addons_n(), q, c, given;
    static int addonOf[DECL_MAX];
    static char off_flag[DECL_MAX];
    QuotaAddon ad[16];
    int slotAd[16], slotCand[16];
    if (nAd3 > 16) nAd3 = 16;
    for (c = 0; c < nDecl; c++) {
      addonOf[c] = -1;
      off_flag[c] = (char)off(&decls[c]);
      for (q = 0; q < nAd3; q++) {
        const char *b = addons_base(q);
        if (b && b[0] && decls[c].base && !strcmp(decls[c].base, b)) { addonOf[c] = q; break; }
      }
    }
    for (q = 0; q < nAd3; q++) {
      ad[q].active = addons_active(q);
      // NEW: this profile has never seen a row of it (rows.c) and none of the
      // ones declared now is disabled — on the TV, in the account or swallowed
      // by a collection. A disabled one is a decision about the addon.
      ad[q].new_one = ad[q].active && row_addon_new(addons_id_manifest(q), addons_base(q));
      for (c = 0; c < nDecl && ad[q].new_one; c++)
        if (addonOf[c] == q && off_flag[c]) ad[q].new_one = 0;
    }
    given = quota_slot_guaranteed(order, nOrder, addonOf, off_flag, ad, nAd3,
                                ceiling - nPinned, row_has_order(), slotAd, slotCand, 16);
    if (register_)
      for (q = 0; q < given && q < 16; q++) {
        int pos = 0;
        while (pos < nOrder && order[pos] != slotCand[q]) pos++;
        printf("[desc] slot guaranteed (new addon): %s goes in at %d (%s)\n",
               addons_name(slotAd[q]), pos, decls[slotCand[q]].title_text);
      }
  }

  // A new manifest answer doesn't change the structure the person already
  // accepted. While the owner/profile/language/config signature stays valid, we
  // only request keys present in the snapshot; the user can add a row
  // explicitly in Settings, which invalidates the signature and frees the next
  // build. We still register all declarations in rows.c above to allow that
  // choice later.
  if (home_state_context_valid()) {
    int w = 0;
    for (k = 0; k < nOrder; k++) {
      const Decl *d = &decls[order[k]];
      if (home_state_has_row(d->key2)) order[w++] = order[k];
    }
    nOrder = w;
    // The accepted snapshot defines the stable order. The manifest may reorder
    // its declarations between cycles without that being a user choice.
    for (k = 1; k < nOrder; k++) {
      int current = order[k];
      int rank = home_state_order_row(decls[current].key2), j = k;
      while (j > 0) {
        int prev = home_state_order_row(decls[order[j - 1]].key2);
        if (prev < 0 || (rank >= 0 && prev <= rank)) break;
        order[j] = order[j - 1]; j--;
      }
      order[j] = current;
    }
  }
  return nOrder;
}

// THE LAST BUILD'S DECLARATIONS, outside build(). They were `static` inside it;
// they moved out so structNewAsksNet can redo the choice at the end of the same
// pass. Only build() writes, and only on its thread.
static Decl declsLayout[DECL_MAX];
static int nDeclsLayout;
// 1 for each declaration that became a network request this pass.
static char declRequested[DECL_MAX];

// Is the SOURCE (owner, profile, language, addons) still the same as when the
// pass started? Only that makes the fetched data useless. home_state_gen is
// called so the log says, right then, what changed.
static int sourceIntact(const HomeContext *ini) {
  HomeContext c;
  (void)home_state_gen();
  home_state_context(&c);
  return !(home_state_changes(ini, &c) & HOME_STATE_CHANGED_SOURCE);
}

// WITH THE STRUCTURE OF NOW, WOULD A NEW BUILD ASK FOR SOMETHING THIS ONE
// DIDN'T?
//
// Redoes build()'s choice — same order (sortCandidates), same filter (disabled,
// which already includes the swallowing collection), same ceiling — and walks
// the candidates as the rounds loop does. A candidate that already became a row
// takes a slot; a requested candidate that didn't answer is skipped (the build
// skipped it too and moved on); the first one NEVER requested is the "yes"
// answer, with its name in `qual` for the log.
//
// Cases this separates: a new collection swallowing rows (the ceiling opens
// slots for catalogs left out), a row turned back on or promoted by the account
// order, a higher limit. A changed order between already-fetched rows, a hidden
// row and a lower limit give "no" — the no-network rebuild handles it.
static int structNewAsksNet(const CatRow *rows_, int nRows_,
                                 char *which, size_t sizeWhich) {
  int order[DECL_MAX], nOrder, ceiling = 0, nPinned = 0, full, k, t;
  if (which && sizeWhich) which[0] = 0;
  if (nDeclsLayout < 1) return 0;
  for (t = 0; t < nRows_; t++)
    if (!strcmp(rows_[t].key2, "continue_watching")) nPinned++;
  readPrefs();
  nOrder = sortCandidates(declsLayout, nDeclsLayout, order, nPinned, 0, &ceiling);
  full = nPinned;
  for (k = 0; k < nOrder && full < ceiling; k++) {
    const Decl *d = &declsLayout[order[k]];
    int repeated = 0;
    if (off(d)) continue;
    for (t = 0; t < k && !repeated; t++)
      if (!strcmp(declsLayout[order[t]].key2, d->key2)) repeated = 1;
    if (repeated) continue;
    for (t = 0; t < nRows_; t++) if (!strcmp(rows_[t].key2, d->key2)) break;
    if (t < nRows_) { full++; continue; }
    if (declRequested[order[k]]) continue;
    if (which && sizeWhich) snprintf(which, sizeWhich, "%s", d->title_text);
    return 1;
  }
  return 0;
}

static unsigned long long descNowMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

// --- TRAKT WATCHLIST AND COLLECTION, IN PARALLEL AND ON SCREEN AS SOON AS THEY
// ARRIVE ---
//
// They were fetched at the END of build(), after all manifests and all
// catalogs, and only reached the screen with the full publish. MEASURED on the
// owner's C9 (1.4.6-dev): "[trakt] watchlist: 112" and "collection: 98" at 360
// s, 45 s after choosing the profile — the "Trakt took too long to show up" —
// while neither answer depends on any addon.
//
// Now a thread of its own fetches them at the first instant of the pass, and
// build() puts them on screen at the first point they're ready: inside each
// partial publish (empty/partial screen) or, with a whole Home on screen, via
// cat_merge_lists — which only marks and appends, without swapping rows. At the
// end they go into the batch as before (same place, same order), and the full
// publish prunes what left the list.
//
// The thread is DETACHED and the request has an owner: a build() that gives up
// midway (doomed pass) drops the request and whoever finishes last frees it.
#define LIST_TRAKT_MAX 400
typedef struct {
  CatItem *wl, *col;
  int nWl, nCol;
  int ready, dropped;
} ListsTrakt;
static pthread_mutex_t listsLock = PTHREAD_MUTEX_INITIALIZER;

static void listsFree(ListsTrakt *j) {
  if (!j) return;
  free(j->wl); free(j->col); free(j);
}

static CatItem *listFetch(const char *which, int *n) {
  CatItem *v = malloc(sizeof(CatItem) * LIST_TRAKT_MAX), *smaller;
  *n = 0;
  if (!v) return NULL;
  *n = trakt_list(which, v, LIST_TRAKT_MAX);
  if (*n <= 0) { free(v); *n = 0; return NULL; }
  smaller = realloc(v, sizeof(CatItem) * (size_t)*n);
  return smaller ? smaller : v;
}

int desc_refresh_watchlist(void) {
  int n;
  CatItem *v = listFetch("watchlist", &n);
  if (v && cat_n_rows() > 0) cat_merge_lists(v, n);
  free(v);
  return trakt_list_whole();
}

static void *threadLists(void *u) {
  ListsTrakt *j = u;
  int nw = 0, nc = 0;
  CatItem *wl = listFetch("watchlist", &nw);
  CatItem *col = listFetch("collection", &nc);
  pthread_mutex_lock(&listsLock);
  if (j->dropped) {
    pthread_mutex_unlock(&listsLock);
    free(wl); free(col); free(j);
    return NULL;
  }
  j->wl = wl; j->nWl = nw; j->col = col; j->nCol = nc;
  j->ready = 1;
  pthread_mutex_unlock(&listsLock);
  return NULL;
}

// NULL if even the thread couldn't be created: build() fetches at the end, on
// its own thread.
static ListsTrakt *listsDrop(void) {
  ListsTrakt *j = calloc(1, sizeof *j);
  pthread_t t;
  if (!j) return NULL;
  if (pthread_create(&t, NULL, threadLists, j) != 0) { free(j); return NULL; }
  pthread_detach(t);
  return j;
}

static int listsReady(ListsTrakt *j) {
  int r;
  if (!j) return 0;
  pthread_mutex_lock(&listsLock);
  r = j->ready;
  pthread_mutex_unlock(&listsLock);
  return r;
}

// Whoever gives up on a pass drops the request: if the thread already finished,
// free here; otherwise it frees when done.
static void listsAbandon(ListsTrakt *j) {
  int ready;
  if (!j) return;
  pthread_mutex_lock(&listsLock);
  ready = j->ready;
  if (!ready) j->dropped = 1;
  pthread_mutex_unlock(&listsLock);
  if (ready) listsFree(j);
}

// PARTIAL PUBLISH, with the Trakt lists (if they arrived) as the tail.
// `n` is the real batch size; the lists go after it as scratch — the next row
// writes over them, and the next publish copies them again. With the batch out
// of room and no memory to grow, publish without
// the lists: they come back next time.
static void publishPartial(CatItem **batch, int *cap, int n,
                            const CatRow *rows_, int nf, ListsTrakt *j,
                            int *listsInScreen) {
  int extra = 0;
  if (listsReady(j)) extra = j->nWl + j->nCol;
  if (extra && n + extra > *cap) {
    CatItem *bigger = realloc(*batch, sizeof(CatItem) * (size_t)(n + extra));
    if (bigger) { *batch = bigger; *cap = n + extra; } else extra = 0;
  }
  if (extra) {
    if (j->nWl) memcpy(*batch + n, j->wl, sizeof(CatItem) * (size_t)j->nWl);
    if (j->nCol) memcpy(*batch + n + j->nWl, j->col, sizeof(CatItem) * (size_t)j->nCol);
    if (listsInScreen && !*listsInScreen) {
      *listsInScreen = 1;
      printf("[desc] Trakt lists on screen with the rows: %d + %d\n", j->nWl, j->nCol);
      milestone("listas do trakt na tela");
    }
  }
  cat_set_all(*batch, n + extra, rows_, nf);
  partialInScreen = 1;
}

static void *build(void *u) {
  // The batch grows too: it was sized by CAT_MAX and so inherited the same
  // arbitrary ceiling.
  int cap = 128;
  CatItem *batch = malloc(sizeof(CatItem) * (size_t)cap);
  int n = 0, i;
  int nResume = 0;

  unsigned myGen = layoutGen;
  // THE CONTEXT THIS PASS FETCHES IN, in parts (see home_state.h). The identity
  // holds from the start: Trakt is read just below. Addons are recaptured at
  // the instant the list is read, and the structure at the instant the order is
  // decided — and it's against THOSE instants that the end compares.
  HomeContext ctxIni;
  char ownerIni[64];
  (void)home_state_gen();
  home_state_context(&ctxIni);
  snprintf(ownerIni, sizeof ownerIni, "%s", session_user() ? session_user() : "");
  // PARTIAL PUBLISH ONLY ON AN EMPTY SCREEN.
  //
  // Row-by-row publishing exists so the FIRST Home appears early. On a later
  // pass (sync bringing addons, a requested rebuild, the 5-min cycle) it's the
  // opposite: the Home that was whole on screen shrinks to two rows and grows
  // again — MEASURED in this LG's log, "[home] 13 rows on screen" followed by
  // "6", "8", "9", "11", "13", "14"... It was the owner's "it keeps reloading".
  // With something on screen, the pass builds silently and publishes ONCE at the
  // end — and only if it changed (see the signature). A PARTIAL screen (what a
  // doomed pass managed to publish in parts) counts
  // as empty: see partialInScreen.
  // The package catalog has items, but no account rows. Waiting for all addons
  // because of it leaves the first Home stuck on the sample. A real cache or an
  // already-built Home keeps its rows while updating.
  int progressive = (cat_n_rows() == 0) || partialInScreen;
  // The Trakt lists already reached the screen this pass (in parts or merged).
  int listsInScreen = 0;
  // Batch size at THIS pass's last partial publish; -1 = none.
  int nPublished = -1;
  // Where the pass was when it was doomed, for the log line.
  const char *whereStopped = "";
  ListsTrakt *lists = NULL;
  // Addon list version maniDrop saw. See the relaunch on read.
  unsigned versionStart;
  (void)u;
  if (!batch) { fetching = 0; return NULL; }

  // "Continue watching" comes FIRST and from Trakt. Home uses the catalog's
  // first positions for that row, so the order here defines what shows there —
  // and history must beat recommendations.
  milestone("montar: inicio");
  // THE MANIFESTS START ARRIVING NOW, not six seconds from now. See the
  // maniDrop header: they don't depend on Trakt, and were the 7 s block right
  // after it.
  versionStart = addons_version();
  desc_targets_search_reset();
  maniDrop();
  // And the Trakt watchlist/collection too: see ListsTrakt.
  lists = listsDrop();
  // A DOOMED PASS STOPS HERE, not at the end. desc_repeat (credential,
  // language, addons after the list was read) changes layoutGen, and a pass
  // with the old generation was already destined for the end's discard — only
  // it got there after paying for all manifests and catalogs. MEASURED on the
  // owner's C9: 45 s of a pass nobody would see. The points below are the safe
  // ones: outside locks, with no catalog thread waiting on whoever leaves.
#define DOOMED(where) (myGen != layoutGen ? (whereStopped = (where), 1) : 0)
  // THE TRAKT LISTS AS SOON AS THEY ARRIVE, at any safe point. With the whole
  // Home on screen (quiet pass) only mark and append; in parts, they go as the
  // tail of the next publish (or this one, if there was one).
#define LISTS_IF_READY() do { \
    if (!listsInScreen && listsReady(lists) && lists->nWl + lists->nCol > 0 && \
        myGen == layoutGen && sourceIntact(&ctxIni)) { \
      if (!progressive) { \
        listsInScreen = 1; \
        if (lists->nWl) cat_merge_lists(lists->wl, lists->nWl); \
        if (lists->nCol) cat_merge_lists(lists->col, lists->nCol); \
        milestone("listas do trakt na tela"); \
      } else if (n == nPublished || n == 0) { \
        /* Only with the batch equal to what's on screen: the scratch tail can't
           \
           cover an item not yet published. */ \
        if (nPublished < 0) nRowsBuilt = 0; \
        nPublished = n; \
        publishPartial(&batch, &cap, n, rowsBuilt, nRowsBuilt, \
                        lists, &listsInScreen); \
      } \
    } } while (0)
  /* Read-only snapshot: catalog loading never fetches or merges playback. */
  int cwCount = cw_service_snapshot(NULL, 0);
  if(cwCount>cap) {
    CatItem *larger=realloc(batch,(size_t)cwCount*sizeof *batch);
    if(larger){batch=larger;cap=cwCount;}
  }
  nResume = cw_service_snapshot(batch, cap);
  n += nResume;
  cw_service_refresh();
  if (DOOMED("depois do continuar assistindo")) goto doomed;
  LISTS_IF_READY();
#define ENSURES(howmany) do { \
    if (n + (howmany) > cap) { \
      int newCap = cap; \
      CatItem *bigger; \
      while (newCap < n + (howmany)) newCap *= 2; \
      bigger = realloc(batch, sizeof(CatItem) * (size_t)newCap); \
      if (bigger) { batch = bigger; cap = newCap; } \
    } } while (0)

  // Rows come from the CATALOGS declared in the addons' manifests, not a fixed
  // list. Order, what's left out and names follow the web's algorithm
  // (sortAndFilterRowsInternal), with preferences read from art/fileiras.txt.
  {
    // static: 256 entries exceed 200 KB, and that doesn't fit comfortably on a
    // thread's stack. build() runs once and on one thread, so there's no
    // reentry for this to break.
    Decl *decls = declsLayout;
    int nDecl = 0, k;
    CatRow row_i[CAT_ROW_MAX];
    int nRow = 0;
    // Row 0 is "Continue watching", already built above. It's
    // SYNTHETIC: it's not in the web's order and can't be turned off by key —
    // in the app it exists whenever there's progress.
    if (nResume > 0) {
      CatRow *f0 = &row_i[nRow++];
      memset(f0, 0, sizeof *f0);
      snprintf(f0->key2,  sizeof f0->key2,  "continue_watching");
      snprintf(f0->title_text, sizeof f0->title_text, "Continue Watching");
      snprintf(f0->kind,   sizeof f0->kind,   "movie");
      f0->ini = 0; f0->n = nResume;
    }

    readPrefs();
    pthread_mutex_lock(&discCatsLock);
    nDiscCats = 0;
    pthread_mutex_unlock(&discCatsLock);
    // Targets were already cleared before starting the downloads. Each ready
    // manifest registers them early; readManifest only confirms the missing
    // ones.
    outsideQuotaRelease();
    nSoSearchBack = 0;
    // No `nDecl < DECL_MAX` in the loop: with the array full the next addon's
    // manifest wasn't even downloaded, and AIOStreams and Akashi TV were
    // invisible to the whole app just because Xperience, read first, declares
    // 605 catalogs. readManifest already stops WRITING by itself when full. THE
    // ADDON LIST IS READ HERE. Marking the instant is what lets the end say
    // whether a rebuild request that arrived midway was already served by this
    // pass. See genRequested.
    pthread_mutex_lock(&listLock);
    genRead = genRequested;
    listReadInBack = 1;
    { HomeContext c; home_state_context(&c); ctxIni.addons = c.addons; }
    pthread_mutex_unlock(&listLock);
    // THE LIST CHANGED SINCE LAUNCH (sync delivered the profile's addons with
    // the pass already on air, the profile choice case): the parallel downloads
    // were for the OLD list's URLs, and each addon of the new one fell into
    // readManifest's serial net_download — one at a time, up to 20 s each.
    // MEASURED on the
    // owner's C9: 30 s between "continue watching" and "manifests read" with 12
    // addons. Relaunch with the current list; the URL+version cache is the
    // same, and the old launch's threads leave by themselves (maniGen).
    if (addons_version() != versionStart) {
      printf("[desc] addon list changed since the start: list manifests "
             "new one in parallel\n");
      fflush(stdout);
      versionStart = addons_version();
      desc_targets_search_reset();
      maniDrop();
    }
    // EVERY ADDON GETS ITS MANIFEST READ, and the `addons_has_catalog(i)` guard
    // that was here was REMOVED on purpose.
    //
    // It was circular: the capability it checks comes from THIS same manifest.
    // While nobody opened the Settings addons screen the capability stayed at the
    // optimistic guess (1) forever, so the guard never cut anything and the loop
    // read them all — the right behaviour, by accident. Once capabilities started
    // being learned at startup (addons_manifest_read) the accident ended: from
    // the SECOND pass on an addon with catalog=0 would stop having its manifest
    // read.
    //
    // AND THAT WOULD BREAK SEARCH, which is the point. Search targets are
    // registered inside readManifest (see desc_target_search there), and
    // desc_targets_search_reset() clears the list at the start of each pass: an
    // addon declaring a searchable catalog without declaring the "catalog"
    // resource — and real addons are sloppy about that — would lose its targets
    // on the second pass and search would shrink with nothing saying why.
    //
    // A CATALOG NOT SHOWN ON HOME STAYS ACTIVE FOR SEARCH. That's the rule, and
    // it doesn't depend on ceiling, order or on/off: what filters rows is the
    // rounds loop further down, and it touches `decls`, never the targets. An
    // addon with no catalog at all returns zero Decls and registers no target, so
    // reading its manifest costs one request per pass and nothing more.
    // PER-ADDON QUOTA, not first come takes all.
    //
    // The DECL_MAX ceiling was shared out by order: whoever was read first spent
    // as many slots as it wanted. Xperience declares 605 catalogs and is second
    // in the list, so it alone took all 256 and EVERY addon after it got ZERO
    // declarations — manifest read (search works), but no catalog that could
    // become a row. Measured on this TV: the 6 catalog rows on Home were all
    // Xperience's; AIOStreams, Akashi TV and Bingecat had none. Bingecat's report
    // exposed it, but the bug isn't the addon's nor its manifest's: it's whoever
    // shares out the slots.
    //
    // Raising the ceiling doesn't fix it — 605 from a single addon blows any
    // reasonable number, and the array is static. Sharing fixes it.
    //
    // The math: each addon gets DECL_MAX/n. Whoever declares less than the quota
    // leaves the rest to the FOLLOWING ones (`folga`), so nothing is lost when
    // there are small addons — OpenSubtitles declares no catalog and passes its
    // whole quota on. A single pass, without rereading manifests:
    // rereading would cost one network request per addon.
    versionManifests = addons_version();
    { int catalogDeclared = 0;
      int nAd = addons_n();
      int quota = nAd > 0 ? DECL_MAX / nAd : DECL_MAX;
      int slack = 0;
      if (quota < 1) quota = 1;
      for (i = 0; i < nAd; i++) {
        int ceiling = quota + slack;
        int reads, real = 0, promoted = 0;
        LISTS_IF_READY();
        if (DOOMED("lendo os manifestos")) goto doomed;
        if (ceiling > DECL_MAX - nDecl) ceiling = DECL_MAX - nDecl;
        reads = readManifest(i, addons_base(i), decls + nDecl, ceiling,
                             addons_active(i), &real, &promoted);
        if (addons_active(i) && real > 0) catalogDeclared = 1;
        nDecl += reads;
        slack = reads < quota + slack ? quota + slack - reads : 0;
        // ISSUE #42(a): the usual line ("N catalog(s) declared") didn't say
        // whether N was the addon's TOTAL or only what the quota let through —
        // whoever read the log saw "8 catalog(s)" and couldn't know the addon
        // declared 40. `real` (the total the manifest really has, counted in
        // readManifest even after `saida` fills) makes the cut visible and says
        // the missing number.
        if (!addons_active(i))
          printf("[desc]   %s: off in the account, no catalog becomes a row\n",
                 addons_name(i));
        else if (real > reads)
          printf("[desc]   %s: %d catalog(s) declared (quota %d, "
                 "manifest has %d — %d left out by quota; %d chosen "
                 "beyond the manifest order)\n",
                 addons_name(i), reads, quota, real, real - reads, promoted);
        else
          printf("[desc]   %s: %d catalog(s) declared (quota %d)\n",
                 addons_name(i), reads, quota);
      }
      searchCinemetaReconcile(catalogDeclared);
    }
    // DROP THOSE THAT ONLY ANSWER WITH A SEARCH TERM, before ordering and quota.
    //
    // See requiresSearch(): they answer empty to the only request Home knows how
    // to make. Removing them here, and not in the rounds loop, is what stops
    // them using a ceiling slot — including the addon's "guaranteed slot", which
    // is how a whole addon ended up represented on Home by a row that never had
    // content. SEARCH targets were already registered inside readManifest and
    // don't go through here: the catalog stays searchable, it just stops
    // pretending to be a row.
    { int r2, w2 = 0, cut = 0;
      for (r2 = 0; r2 < nDecl; r2++) {
        if (decls[r2].requiresStop) {
          if (cut < 6)
            printf("[desc]   outside home (only answers with search): %s\n", decls[r2].title_text);
          cut++;
          continue;
        }
        if (w2 != r2) decls[w2] = decls[r2];
        w2++;
      }
      cut += nSoSearchBack;
      if (cut)
        printf("[desc] %d catalog(s) only answer with search and don't become rows\n", cut);
      nDecl = w2; }
    printf("[desc] %d catalogs declared by the addons\n", nDecl);
    // TRAKT ROWS (1.5.44): the owner's watchlist, collection, recommendations
    // and personal lists, as synthetic catalogs. They ride the same machinery
    // as an addon's catalog (order, limit, card shape, rows sheet) and are
    // OFF until switched on in the rows sheet — see row_eh_trakt.
    nDecl += traktDecls(decls + nDecl, DECL_MAX - nDecl);
    // GHOSTS. An addon removed from the account left its catalogs in the row
    // list — and on Home — until the next login (@rawldon). Here ALL of this
    // pass's manifests have been read, so the list of live addons is complete
    // and pruning is safe: only catalogs whose addon is no longer in the
    // account AND that nobody registered this session go.
    //
    // AND ONLY WITH A LIST KNOWN TO BE COMPLETE AND THIS PROFILE'S. Three
    // conditions, all measured as failures on the owner's C9 (24/09, "16 row(s)
    // from an addon that no longer exists left the list" at startup, with 4
    // package addons against profile 1's 12 account addons):
    // - the list came from the active profile's account (row_prune_catalogs
    //   compares
    // addons_profile_da_list with the chosen profile);
    // - it's the SAME list this pass read the manifests with: swapped
    // midway, its ids are still empty and nothing would match;
    // - every addon has the manifest id: one that didn't answer this pass
    // would have its rows taken for ghosts.
    { const char *ids[16], *bases[16];
      int in = addons_n(), q, noId = 0;
      if (in > 16) in = 16;
      for (q = 0; q < in; q++) {
        ids[q] = addons_id_manifest(q); bases[q] = addons_base(q);
        if (!ids[q] || !ids[q][0]) noId++;
      }
      if (addons_version() != versionManifests)
        printf("[rows] pruning deferred: the addon list changed during the round\n");
      else if (noId)
        printf("[rows] pruning deferred: %d addon(s) without a manifest read this round\n", noId);
      else if (row_prune_catalogs(ids, bases, in, addons_profile_da_list()))
        row_write_log(); }

    // SEARCH TARGETS. Independent of Home ROWS' order/filter: a catalog can be
    // disabled on Home and still be good for searching (Akashi only has search,
    // no row worth having).
    printf("[desc] %d search targets\n", desc_search_n_targets());
    milestone("manifestos lidos");
    LISTS_IF_READY();
    if (DOOMED("depois dos manifestos")) goto doomed;

    // ensureOrderKeysWithPrefs: the saved order first, and NEW keys added at
    // the end. A catalog the addon started declaring today goes last, not in
    // the middle — that's what stops Home from reorganizing itself.
    {
      int order[DECL_MAX];
      int nOrder, ceiling;
      nDeclsLayout = nDecl;
      memset(declRequested, 0, sizeof declRequested);
      { HomeContext c; home_state_context(&c);
        ctxIni.settings = c.settings; ctxIni.rows = c.rows;
        ctxIni.orderAccount = c.orderAccount; ctxIni.collections = c.collections; }
      nOrder = sortCandidates(decls, nDecl, order, nRow, 1, &ceiling);
      // THOSE THE QUOTA DIDN'T READ CAN ALSO BE CHOSEN (#126). They go into the
      // Home rows list AFTER the candidates and without evicting anyone;
      // choosing one there (turning on/moving to Home) is what makes the next
      // pass's quota read it — see prioCatalog. Costs no network: none of them
      // is requested until chosen.
      if (nOutsideQuota > 0) {
        int q;
        for (q = 0; q < nOutsideQuota; q++)
          row_register_if_fits(outsideQuota[q].key2, outsideQuota[q].title_text,
                                  outsideQuota[q].addon, outsideQuota[q].kind);
        row_write_log();
        printf("[desc] %d catalog(s) beyond the quota listed in Home rows "
               "to choose from\n", nOutsideQuota);
      }
      outsideQuotaRelease();

      int markedFirst = 0;
      // Startup instrumentation. Before, you could see the TOTAL number of rows
      // and
      // nothing else: a catalog that didn't answer, an empty catalog and a
      // catalog declared twice all came out as "one row less", with no line
      // saying which of the three it was.
      int requests = 0, replied = 0, empty = 0, duplicates = 0;
      int cursor = 0, rounds = 0;
      // Resets PER CYCLE. A counter that only grows would say, on the third
      // pass, a number that's the sum of three builds — and the [col] line
      // exists to describe the build that just happened.
      swallowedInDecl = 0;
      // IN ROUNDS, not in a single batch. With a batch of exactly `teto`
      // requests, each catalog answering EMPTY costs one row less on
      // screen: the owner would choose 7 and see 5, with nothing saying why.
      // The next round asks for exactly what was missing. The common case — all
      // answering — stays ONE round, at the same cost as before.
      while (nRow < ceiling && cursor < nOrder) {
        int target = ceiling - nRow;
        RoundCat *rod;
        TaskCat *tasks;
        int nTasks = 0;
        if (DOOMED("antes de pedir os catalogos")) goto doomed;
        rod = calloc(1, sizeof *rod);
        tasks = rod ? calloc((size_t)target, sizeof(TaskCat)) : NULL;
        if (!tasks) { free(rod); break; }
        rod->t = tasks;
        rounds++;
        // STEP 1 — choose THIS round's rows. The filters (disabled, repeated)
        // are local and cheap; doing this first leaves the threads only the
        // expensive part, which is the network.
        for (; cursor < nOrder && nTasks < target; cursor++) {
          Decl *d = &decls[order[cursor]];
          int t, repeated = 0;
          if (off(d)) {
            if (insideOfCollectionVisible(d)) swallowedInDecl++;
            continue;
          }
          // SAME KEY TWICE = SAME ROW TWICE. Happens when the same addon is in
          // the list twice (`addons.txt` plus the account) or when a manifest
          // declares the catalog repeated: the key is
          // <addonId>_<type>_<catalogId> and is identical, and Home showed the
          // row duplicated with the SAME titles. Two DIFFERENT addons declaring
          // the same id don't fall here on purpose — they're distinct catalogs,
          // with possibly distinct content.
          for (t = 0; t < nRow; t++)
            if (!strcmp(row_i[t].key2, d->key2)) { repeated = 1; break; }
          for (t = 0; !repeated && t < nTasks; t++)
            if (!strcmp(tasks[t].d->key2, d->key2)) { repeated = 1; break; }
          if (repeated) { duplicates++; continue; }
          tasks[nTasks].d = d;
          // COPIES for the thread: a thread dropped for being slow outlives
          // this pass, and `decls` (static) and the addon list may already be
          // another's.
          snprintf(tasks[nTasks].base, sizeof tasks[nTasks].base, "%s", d->base ? d->base : "");
          snprintf(tasks[nTasks].kind, sizeof tasks[nTasks].kind, "%s", d->kind);
          snprintf(tasks[nTasks].id, sizeof tasks[nTasks].id, "%s", d->id);
          nTasks++;
          declRequested[order[cursor]] = 1;
        }
        if (!nTasks) { free(tasks); free(rod); break; }
        requests += nTasks;
        rod->nT = nTasks;
        rod->refs = 1;                       // quem monta
        rod->startMs = rod->lastReadyMs = descNowMs();

        // STEP 2 — CAT_THREADS working the queue, DETACHED: the builder waits
        // for no thread at the end of the round (see RoundCat).
        { int created = 0, q;
          for (q = 0; q < CAT_THREADS && q < nTasks; q++) {
            pthread_t tf;
            pthread_mutex_lock(&catLock); rod->refs++; pthread_mutex_unlock(&catLock);
            if (pthread_create(&tf, NULL, threadCatalog, rod) == 0) { pthread_detach(tf); created++; }
            else { pthread_mutex_lock(&catLock); rod->refs--; pthread_mutex_unlock(&catLock); }
          }
          // With NO thread at all (pthread_create failed for all), read serially
          // on its
          // own thread: worse performance, same result. Better than an empty
          // Home.
          if (!created) {
            pthread_mutex_lock(&catLock); rod->refs++; pthread_mutex_unlock(&catLock);
            threadCatalog(rod);
          }

          // STEP 3 — build IN ORDER, publishing each row as soon as its bucket
          // is ready. Waiting for bucket k wastes no time: the threads keep
          // filling k+1, k+2 while this one is consumed.
          for (k = 0; k < nTasks && nRow < ceiling; k++) {
            const Decl *d = tasks[k].d;
            int got, answered, dropped = 0;
            int stateLine = 0;
            const CatItem *origin = tasks[k].items;
            // The builder's scratch for the previous line of a DROPPED
            // catalog: its bucket still belongs to the thread, which may write
            // to it.
            // static: 12 CatItems exceed 190 KB, and build() runs on one
            // thread.
            static CatItem daLinePrev[MAX_BY_ROW];
            for (;;) {
              int pr;
              unsigned long long now = descNowMs();
              pthread_mutex_lock(&catLock);
              pr = tasks[k].ready;
              // A SLOW CATALOG DOESN'T HOLD THE ROUND. Empty queue (nothing
              // more to start), no catalog finished for CAT_WAIT_SILENCE_MS and
              // this one has been on air for CAT_WAIT_MIN_MS: publish without
              // it. MEASURED
              // on the owner's C9: "[net] failure 28" (readCatalog's 8 s) was
              // the last line before the round summary — the others had already
              // arrived. The answer, if it comes, the thread throws away.
              if (!pr && tasks[k].startMs && rod->next >= rod->nT &&
                  now - rod->lastReadyMs >= CAT_WAIT_SILENCE_MS &&
                  now - tasks[k].startMs >= CAT_WAIT_MIN_MS) {
                tasks[k].kickoff = 1;
                dropped = 1;
              }
              pthread_mutex_unlock(&catLock);
              if (pr || dropped) break;
              if (DOOMED("esperando os catalogos")) { roundRelease(rod); goto doomed; }
              LISTS_IF_READY();
              SDL_Delay(10);
            }
            if (dropped) {
              got = 0; answered = 0;
              printf("[desc] slow catalog: %s (%s); going on without it after %llu ms\n",
                     d->title_text, d->nameAddon,
                     (unsigned long long)(descNowMs() - tasks[k].startMs));
            } else {
              got = tasks[k].n;
              answered = tasks[k].answered;
            }
            if (answered) replied++;
            if (answered && !got) {
              // Answered WITHOUT `metas`: the catalog exists and is empty today.
              // It's not an error and must not become a dangling title on Home —
              // the next round asks for another in its place.
              empty++;
              printf("[desc] empty catalog: %s\n", d->title_text);
              // Valid empty: keeps the row's key in the structure. The next row
              // doesn't change identity because of a feed that correctly
              // answered with no items.
              stateLine = 1;
            }
            if (!answered && !got) {
              // ISSUE #42(a): before this the log only had the round-end
              // summary ("N requested, M answered") — whoever wanted to know
              // WHICH row vanished had to guess by subtraction. Naming the
              // catalog here, like "empty catalog" above, is what's needed to
              // answer "why didn't this row show" per requested row, not just
              // in total.
              if (!dropped)
                printf("[desc] catalog with no reply in time: %s (%s)\n",
                       d->title_text, d->nameAddon);
              // A timeout keeps this key's last good batch. On first startup,
              // without a snapshot, it stays safely omitted.
              got = linePrev(d->key2, daLinePrev, MAX_BY_ROW, NULL);
              origin = daLinePrev;
              if (!got) continue;
            }
            ENSURES(MAX_BY_ROW + 2);
            if (got > cap - n) got = cap - n;
            if (got > 0) {

              memcpy(batch + n, origin, sizeof(CatItem) * (size_t)got);
            }
          {
            CatRow *f = &row_i[nRow++];
            memset(f, 0, sizeof *f);
            snprintf(f->key2,  sizeof f->key2,  "%s", d->key2);
            snprintf(f->title_text, sizeof f->title_text, "%s", d->title_text);
            snprintf(f->kind,   sizeof f->kind,   "%s", d->kind);
            snprintf(f->base,   sizeof f->base,   "%s", d->base ? d->base : "");
            snprintf(f->catId,  sizeof f->catId,  "%s", d->id);
            f->ini = n; f->n = got; f->state = stateLine;
          }
          n += got;
          printf("[desc] row %d: %s (%d)\n", nRow - 1, d->title_text, got);
          // PUBLISHES ON EVERY ROW, instead of only at the end.
          //
          // Measured on the Mac: the network catalog only appeared at 12,991 ms,
          // and until then Home showed only the package's static catalog. On the
          // TV it's worse. The reference shows content in 1.7 s — not because
          // its network is faster, but because it shows what it already has.
          //
          // cat_set_all swaps the whole block at once (catalog.c), so publishing
          // N times is safe for whoever is drawing; the cost is one array copy
          // per row, which happens on the discovery thread and not the drawing
          // one.
          // Only publishes in parts with an EMPTY (or partial) screen. Over the
          // cache — or over the previous pass's Home — it would be a visible
          // step back: 16 rows become 1. See `progressivo` at the start of
          // build(). rowsBuilt only changes TOGETHER with the publish: without
          // it the on-screen block is another. A structure that changed midway
          // does NOT interrupt: these rows are from the right
          // account/profile/addons, and the end of the pass rearranges them.
          if (progressive && myGen == layoutGen && sourceIntact(&ctxIni)) {
            nRowsBuilt = nRow;
            memcpy(rowsBuilt, row_i, sizeof(CatRow) * (size_t)nRow);
            nPublished = n;
            publishPartial(&batch, &cap, n, rowsBuilt, nRowsBuilt,
                            lists, &listsInScreen);
          }
          // A flag of its own: `nRow == 1` never happens here because the
          // "Continue watching" row already took position 0 before the loop.
          if (!markedFirst) { markedFirst = 1;
                                 milestone("primeira fileira da rede na tela"); }
          }
          roundRelease(rod);
        }
      }   /* end of the round */
      // WHAT THE LIMIT LEFT OUT. `cursor` stopped where the ceiling filled, so
      // the rest of `ordem` was never even considered. Counts only what is NOT
      // disabled: a row the person turned off by hand is no surprise and
      // shouldn't become an invitation to raise the limit.
      // IT'S NOT THE RAW COUNT OF WHAT WAS LEFT, and the difference matters.
      //
      // The first version counted everything the cursor didn't reach and Home
      // said "240 more catalogs available" — true (Xperience declares
      // 605) and useless: it reads as an alarm and promises what raising the
      //   limit doesn't deliver, because the row array's ceiling is CAT_ROW_MAX.
      //   The useful number is HOW MANY MORE ROWS the person would see by
      //   raising the limit to the max, which is what they can do about it.
      { int k, leftover = 0, fit = CAT_ROW_MAX - ceiling;
        for (k = cursor; k < nOrder; k++)
          if (!off(&decls[order[k]])) leftover++;
        if (fit < 0) fit = 0;
        catalogsOutside = leftover < fit ? leftover : fit;
        // THE RAW COUNT IS USEFUL TOO, for another question. `catalogsOutside`
        // is clamped by `cabem` and becomes 0 when the limit is already at the
        // max — right for Home's invitation, useless for knowing whether the
        // ceiling kept some catalog from being REQUESTED. desc_rebuild_rows
        // needs that.
        catalogsNotRequests = leftover; }
      nRowsBatch = nRow;
      memcpy(rowsBatch, row_i, sizeof(CatRow) * (size_t)nRow);
      // ONE LINE THAT ANSWERS "what failed at startup". The four counts are the
      // four possible answers from a catalog, and without separating them the
      // only number available was the total of rows — which stays the same
      // whether the addon is down or the catalog is empty.
      printf("[desc] catalogs: %d request(s) in %d round(s), %d answered, "
             "%d without reply, %d empty, %d repeated; %d of %d row(s) "
             "at the limit\n",
             requests, rounds, replied, requests - replied, empty,
             duplicates, nRow, ceiling);
      if (nRow < ceiling)
        printf("[desc] the limit of %d rows wasn't filled: ran out of "
               "catalogs available (%d declared, %d in order)\n",
               ceiling, nDecl, nOrder);
      fflush(stdout);
      if (DOOMED("depois dos catalogos")) goto doomed;
    }
  }

  // Watchlist and collection go AFTER the recommendations, not before. Home
  // uses the catalog's FIRST positions in its rows; with the Trakt lists first
  // (and they exceed 60 items each) the rows became the whole watchlist and the
  // recommendations never showed. The library scans the whole catalog looking
  // for the marks, so it doesn't care where they are.
  //
  // Fetched at the START of the pass by threadLists (see ListsTrakt); here we
  // only wait for what hasn't arrived and copy to the usual place. Without the
  // thread (pthread_create failed), fetch here, as always.
  if (lists) {
    while (!listsReady(lists)) SDL_Delay(10);
    if (lists->nWl) {
      ENSURES(lists->nWl);
      if (lists->nWl <= cap - n) {
        memcpy(batch + n, lists->wl, sizeof(CatItem) * (size_t)lists->nWl);
        n += lists->nWl;
      }
    }
    if (lists->nCol) {
      ENSURES(lists->nCol);
      if (lists->nCol <= cap - n) {
        memcpy(batch + n, lists->col, sizeof(CatItem) * (size_t)lists->nCol);
        n += lists->nCol;
      }
    }
    listsFree(lists);
    lists = NULL;
  } else {
    ENSURES(400);
    n += trakt_list("watchlist",  batch + n, cap - n);
    ENSURES(400);
    n += trakt_list("collection", batch + n, cap - n);
  }
  // SIMKL PLAN TO WATCH (issue #110), ONLY WHEN "+" SAVES THERE. It's the same
  // inList mark as the Trakt watchlist, so the Saved panel and the Library's
  // Saved tab show Plan to Watch without knowing where it came from. Whoever
  // only linked Simkl for the Lists tab doesn't see Plan to Watch mixed into
  // Saved without asking — and doesn't pay for the two GETs.
  //
  // A TITLE ALREADY IN THE BATCH (in the Trakt watchlist, or in a row) ONLY
  // GETS THE MARK, it doesn't go in again: two CatItems with the same imdb
  // would put the title twice in the Library.
  if (settings_saved_no_simkl() && simkl_active()) {
    // STRAIGHT INTO THE BATCH, not a separate array: 300 CatItems are 4.7 MB,
    // and the Samsung runs with a 128 MiB ceiling. The batch already grows by
    // GARANTE; repeats leave in the compaction just below.
    int k, w, np, new_ones;
    ENSURES(300);
    np = simkl_plantowatch(batch + n, cap - n < 300 ? cap - n : 300);
    for (k = n, w = n; k < n + np; k++) {
      int jj, already = 0;
      for (jj = 0; jj < n; jj++)
        if (!strcmp(batch[jj].imdb, batch[k].imdb)) { batch[jj].inList = 1; already = 1; break; }
      if (already) continue;
      if (w != k) batch[w] = batch[k];
      w++;
    }
    new_ones = w - n;
    n = w;
    if (np) printf("[desc] Simkl plantowatch: %d, %d new in the catalog\n", np, new_ones);
  }
  preserveRowsMissing(&batch, &n, &cap, rowsBatch, &nRowsBatch);
  // Reattaching unanswered rows happens after the network calls; applying the
  // saved order to the whole set stops a partial answer from shifting those
  // rows to the end of Home.
  sortBySnapshot(rowsBatch, nRowsBatch);
#undef ENSURES

  if (n || nRowsBatch > 0 ||
      ((cat_order_has_config() || col_has_account()) && cat_n_rows() > 0)) {
    // ONLY PUBLISHES IF IT CHANGED. The same Home built again (5-min cycle,
    // sync with nothing new) has the same signature as the screen's;
    // republishing would swap the array, bump the revision and rebuild Home —
    // focus, scroll and art back to zero — to show exactly what it already
    // showed.
    unsigned long before = cat_signature();
    unsigned long after = cat_signature_of(batch, n, rowsBatch, nRowsBatch);
    // WHAT CHANGED SINCE THIS PASS STARTED, by part. Only the SOURCE (owner,
    // profile, language, addons) discards; see the structure block further
    // down.
    unsigned stateEnd = home_state_gen();
    HomeContext ctxEnd;
    int changed;
    home_state_context(&ctxEnd);
    changed = home_state_changes(&ctxIni, &ctxEnd);
    if (myGen != layoutGen || (changed & HOME_STATE_CHANGED_SOURCE)) {
      // DISCARDED WITHOUT PUBLISHING, and so it RESTARTS. The generation
      // changes by itself at startup (profile chosen, the account's
      // catordem/collections/addons arriving — all go into the homeestado
      // signature), and in the LG's log BOTH builds of the session died here:
      // without restarting, nobody built any more and Home stayed with the
      // package. The desc_repeat request that changed layoutGen also came
      // through here and was lost (repeatToEnd was never read). The new pass
      // reads the current context; it only discards again if the context
      // changes AGAIN, so there's no loop.
      //
      // SINCE 1.4.5 ONLY THE SOURCE DISCARDS, and the line says which of the
      // two causes
      // it was: a rebuild request (desc_repeat: credential, addons, language)
      // or the source seen by homeestado. Collections, order and limit arriving
      // midway no longer come through here.
      { char txt[96];
        if (myGen != layoutGen)
          printf("[desc] build discarded: rebuild requested midway "
                 "(credential/addons/language); restarting\n");
        else
          printf("[desc] build discarded: %s changed midway; restarting\n",
                 home_state_changes_text(changed & HOME_STATE_CHANGED_SOURCE,
                                           txt, sizeof txt)); }
      fflush(stdout);
      free(batch); repeatToEnd = 0; fetching = 0;
      desc_start();
      return NULL;
    }
    // The screen now has the COMPLETE pass (published now, or equal to it).
    partialInScreen = 0;
    // From here rowsBuilt describes the on-screen block in both branches:
    // published now, or equal (same signature) to what was there.
    nRowsBuilt = nRowsBatch;
    memcpy(rowsBuilt, rowsBatch, sizeof(CatRow) * (size_t)nRowsBatch);
    if (after != before || cat_of_cache()) {
      cat_set_all(batch, n, rowsBuilt, nRowsBuilt);
      milestone("catalogo da rede publicado");
      printf("[desc] catalog built with %d titles\n", n);
    } else {
      milestone("catalogo da rede igual ao da tela: nao republicado");
      printf("[desc] catalog built with %d titles, same as on screen; kept\n", n);
    }
    cat_cache_replaced();
    if (!(changed & HOME_STATE_CHANGED_STRUCT))
      home_state_save_if_gen(rowsBuilt, nRowsBuilt, stateEnd);

    // THE LAST WORD ON COLLECTIONS IS HERE. Issue #18, third attempt, and this
    // time the problem wasn't the RULE but WHEN it runs.
    //
    // insideOfCollectionVisibleBase — which decides that a catalog belongs to a
    // collection and doesn't deserve its own row — only exists inside
    // desc_rebuild_rows(), and the only caller was sync, at the moment the
    // account collections arrive. MEASURED on this LG: collections arrive around
    // 2 s and the addon manifests only at 13 s. An account collection source
    // comes with addonId and NO URL, and the URL only comes from the manifest —
    // so, at 2 s, no source matches anything and swallowing runs at the only
    // moment it can't work. After that nobody called it again, and the
    // collection's catalogs stayed loose on Home forever. That's why the v1.0.21
    // fix (resolve the base before comparing) was right and never fired, and why
    // the reporter saw the same bug with Xperience AND with Ultra Max: it's not
    // the addon's, it's the arrival order.
    //
    // Here the manifests HAVE been read (the "manifests read" mark always comes
    // before this one), so the bases resolve. The call is in memory — no HTTP
    // and no new thread, see the function's own note — and happens once per
    // discovery cycle, not in a loop.
    //
    // BEFORE cat_write_cache on purpose: that way the cache stores the rows
    // ALREADY grouped and the next launch starts right, instead of repeating the
    // split until the network answers again.
    if (!(changed & HOME_STATE_CHANGED_STRUCT)) {
      if (col_n() > 0) desc_rebuild_rows();
    } else {
      // THE STRUCTURE CHANGED MIDWAY, AND WHAT ARRIVED STILL COUNTS.
      //
      // Up to 1.4.4 this was "build discarded" and a whole network pass.
      // MEASURED in @rawldon's log (Tizen 6, 241 collections): the account
      // collections arrived at 29.6 s, the build had already fetched 16 of 16
      // rows at 48.8 s and threw it all away; the account's Home only appeared
      // at 85 s, and that second pass's cache was rejected too.
      //
      // Items don't depend on the structure — only the choice and arrangement
      // of rows do. So: publish (above), rearrange without network, and only
      // ask for the network if the new structure wants a catalog this pass
      // didn't fetch. Even then what arrived stays on screen and in the cache.
      char txt[96], which[96];
      printf("[desc] structure changed during the build (%s): what arrived "
             "holds; rebuilding without network\n",
             home_state_changes_text(changed & HOME_STATE_CHANGED_STRUCT,
                                       txt, sizeof txt));
      fflush(stdout);
      desc_rebuild_rows();
      if (structNewAsksNet(rowsBatch, nRowsBatch, which, sizeof which)) {
        printf("[desc] the new structure asks for a catalog that this round didn't "
               "fetched (%s): network cycle after this one\n", which);
        fflush(stdout);
        desc_repeat();
      }
      // With a network cycle requested (here or by the rebuild itself, when the
      // collection swallowed rows and a catalog was left outside the ceiling)
      // the snapshot
      // is NOT written: it would filter the next build to the current keys, and
      // the missing one would never be requested.
      if (!repeatToEnd) {
        // Snapshot under the FINAL structure, and with the generation read NOW:
        // the one from before the rebuild is no longer current.
        HomeContext ctxSaved;
        unsigned stateSaved = home_state_gen();
        home_state_context(&ctxSaved);
        if (!(home_state_changes(&ctxIni, &ctxSaved) & HOME_STATE_CHANGED_SOURCE))
          home_state_save_if_gen(rowsBuilt, nRowsBuilt, stateSaved);
      }
    }
    // Writes only the COMPLETE result, not the partial publishes: a cache with
    // three rows would make the next launch start half done and only complete
    // when the network answered — exactly what the cache exists to avoid.
    //
    // THE CACHE ONLY ASKS ABOUT THE SOURCE. It stores the on-screen block as is
    // — already rearranged above — and cat_read_cache only checks owner,
    // profile and language; the structure isn't its business. Requiring
    // homeestado's whole generation, as up to
    // 1.4.4, rejected the cache for any structure change between start and end
    // — in @rawldon's log, 0.9 s after Home published and registered the
    // collection rows (likely candidate, not measured) — and the next startup
    // began without cache.
    // Owner and profile are those from the START of this pass, and
    // cat_gravar_cache_se_ identidade checks them against the current ones
    // before and after writing.
    { HomeContext ctxCache;
      home_state_context(&ctxCache);
      if (!(home_state_changes(&ctxIni, &ctxCache) & HOME_STATE_CHANGED_SOURCE))
        cat_write_cache_if_identity(dirArtDesc, ownerIni, ctxIni.profile);
      else
        printf("[desc] cache discarded: account/profile/addons changed during the build\n");
    }
  } else {
    printf("[desc] nothing came from the network; using the package catalog\n");
  }
  fflush(stdout);
  free(batch);
  listsAbandon(lists);   // only left over if the batch came empty before using them
  fetching = 0;
  // Continue watching was built before this round's catalogs. If one of them
  // brought an anthology arc, there's now local art/metadata to locate the
  // progress of the main series that was pending before.
  for (int arc = 0; arc < cat_n(); arc++) {
    const CatItem *it = cat_item(arc);
    if (it && it->imdbSource[0] && it->seasonSource > 0) {
      desc_redo_resume();
      break;
    }
  }
  // A request that arrived WITH the cycle on air runs now, with the credentials
  // that came in midway. Clearing the flag before firing stops a pthread_create
  // failure from leaving the request stuck forever.
  if (repeatToEnd) {
    repeatToEnd = 0;
    // REQUEST ALREADY SERVED: no other arrived after this pass read the addon
    // list, so repeating would give the same result. See genRequested.
    if (genRead == genRequested)
      printf("[desc] rebuild skipped: the new list got into this round\n");
    else
      desc_start();
  }
  return NULL;

doomed:
  // DOOMED PASS: see DOOMED at the start. Nothing from this pass was published
  // since it was doomed (partial publishes check the generation), and the new
  // pass reads the current credential, language and addon list. The request
  // that doomed it is served by the new one, so the "repeat at the end" flag
  // drops.
  printf("[desc] build interrupted (%s): rebuild requested "
         "(credential/addons/language); restarting now\n", whereStopped);
  fflush(stdout);
  listsAbandon(lists);
  free(batch);
  repeatToEnd = 0;
  fetching = 0;
  desc_start();
  return NULL;
#undef DOOMED
#undef LISTS_IF_READY
}

void desc_start(void) {
  if (fetching) { printf("[desc] already building; request ignored\n"); fflush(stdout); return; }
  pthread_mutex_lock(&listLock);
  fetching = 1;
  listReadInBack = 0;
  pthread_mutex_unlock(&listLock);
  layoutGen++;
  if (pthread_create(&thread, NULL, build, NULL) != 0) {
    // DON'T FAIL SILENTLY. On webOS pthread_create never failed and the error
    // path was just a flag; on the WASM target the thread is a browser Worker,
    // which IS a limited resource and CAN run out. When it does, Home stays
    // with the package catalog forever and there's not one log line saying why.
    fetching = 0;
    printf("[desc] pthread_create FAILED: the catalog won't rebuild\n");
    fflush(stdout);
  }
  else pthread_detach(thread);
}

// Rebuild after a credential change (linking Trakt, getting the TMDB key from
// the account). Calling desc_start() directly does NOT work: if a cycle is on
// air it returns silently, and the request is lost precisely in the common case
// — the person links Trakt while the startup sync is still running, and the
// Trakt rows only show on the next startup. That was the "turned on Trakt and
// it doesn't update" report.
int desc_catalogs_outside(void) { return catalogsOutside; }

// REBUILDS THE ROWS WITHOUT TOUCHING THE NETWORK.
//
// A change of ORDER (from the account or here), COLLECTION or LIMIT doesn't
// change a
// single item: it changes which rows exist and in what sequence. Until now all
// of it went through desc_repeat(), which redoes the WHOLE cycle — Trakt,
// manifests and all catalogs again. The cost wasn't only time: since the second
// cycle publishes a different row set from the first, Home loaded one catalog,
// swapped for another and only then settled in the final order. That's what the
// owner described, and the issue #18 fix would make it MORE visible, because
// from then on the two cycles differ even more (in the first the collections
// haven't arrived, so their catalogs become loose rows; in the second, not).
//
// Here the last build's row list is reordered and filtered in memory, and
// republished by cat_republish_rows. No HTTP, no new thread.
//
// SYNTHESIZED ROWS STAY WHERE THEY ARE. "Continue watching" and "Friends
// watching" have no `base` — they aren't addon catalogs and don't take part in
// the order, otherwise the union would throw them to the end as unknown keys.
void desc_rebuild_rows(void) {
  static CatRow outRow[CAT_ROW_MAX];
  const char *keys[CAT_ROW_MAX];
  int idxCat[CAT_ROW_MAX], order[CAT_ROW_MAX], before[CAT_ROW_MAX];
  int i, k, q, nCat = 0, nOut = 0, ceiling, swallowed = 0;
  if (nRowsBuilt < 1) return;

  // 1. the fixed ones first, in the order they were.
  for (i = 0; i < nRowsBuilt && nOut < CAT_ROW_MAX; i++)
    if (!rowsBuilt[i].base[0]) outRow[nOut++] = rowsBuilt[i];

  // 2. the catalog ones, filtered by the same rules as off().
  for (i = 0; i < nRowsBuilt; i++) {
    const CatRow *f = &rowsBuilt[i];
    if (!f->base[0]) continue;
    if (row_eh_trakt(f->key2) && !row_on_local(f->key2)) continue;
    if ((cat_order_has_config() || col_has_account()) &&
        !cat_order_selected(f->key2) && !row_on_local(f->key2)) continue;
    if (row_hidden(f->key2) ||
        (cat_order_hidden(f->key2, f->key2) && !row_on_local(f->key2))) continue;
    if (insideOfCollectionVisibleBase(f->base, f->kind, f->catId)) { swallowed++; continue; }
    if (nCat < CAT_ROW_MAX) { keys[nCat] = f->key2; idxCat[nCat] = i; nCat++; }
  }
  // ALWAYS, not only when it swallowed: the line exists for the case where it
  // should have swallowed and didn't, which is #18. With "collections=0" the
  // reporter has no collection; with "collections>0 no-base>0" the collections
  // arrived but the addon's manifest hadn't yet, and so none matches; with
  // "no-base=0 swallowed=0" the match failed for another reason and the problem
  // is the comparison, not the arrival order.
  printf("[col] catalog rows=%d swallowed=%d (%d in the declaration) | "
         "collections=%d sources-without-base=%d\n", nCat, swallowed,
         swallowedInDecl, col_n(), col_sources_no_base());
  // WITH swallowed=0 AND collections>0, what's missing is seeing BOTH sides of
  // the comparison. The base is REDACTED by net_url_public: Xperience's carries
  // a JWT inside the path, and this log is read and pasted into bug reports.
  // THE BLIND DUMP DIDN'T ANSWER THE QUESTION and was replaced.
  //
  // It printed the first 8 rows and the first 6 sources. With 137 folders the 6
  // all come from the FIRST folder, and the #18 reporter sent
  // exactly that: six "Streaming/Netflix" sources next to Cinemeta and
  // Xperience rows unrelated to them. Two sides that don't touch don't say
  // which field failed.
  //
  // Now the question is per row: how far it got (see col_diagnostics). The
  // level separates causes that look alike today — an addon outside any
  // collection, a swapped `type`, a different `catId`, and the case where the
  // match worked and what hid the row was the hidden group.
  if (!swallowed && !swallowedInDecl && col_n() > 0) {
    int i2;
    for (i2 = 0; i2 < nCat && i2 < 12; i2++) {
      const CatRow *f2 = &rowsBuilt[idxCat[i2]];
      char group2[64];
      int level = col_diagnostics(f2->base, f2->kind, f2->catId,
                                  group2, sizeof group2);
      static const char *because[4] = {
        "nenhuma colecao usa este addon",
        "colecao tem o addon, mas com outro tipo",
        "colecao tem addon e tipo, mas outro id de catalogo",
        "CASOU — nao engoliu porque o grupo esta oculto"
      };
      printf("[col]   %s (%s): level=%d %s%s%s\n",
             f2->catId, f2->kind, level, because[level],
             group2[0] ? " | group=" : "", group2[0] ? group2 : "");
      // LEVEL 3 MUST SAY WHO HID IT. There are two independent lists with the
      // same effect on screen: the choice made on this TV (fileiras.txt) and the
      // one from the account. Without separating them the reporter doesn't know
      // where to undo it, and I already spent a round assuming it was the local
      // one when the file didn't even exist on the device.
      if (level == 3) {
        char ch[96];
        col_key_group(group2, ch, sizeof ch);
        printf("[col]     %s hidden by: %s%s\n", ch,
               row_hidden(ch) ? "this TV " : "",
               cat_order_hidden(ch, ch) ? "the account" : "");
      }
    }
  }
  fflush(stdout);

  for (k = 0; k < nCat; k++) order[k] = k;
  if (cat_order_has_order() && nCat > 0) {
    memcpy(before, order, sizeof(int) * (size_t)nCat);
    q = cat_order_merge(keys, nCat, order, CAT_ROW_MAX);
    for (k = 0; k < q; k++) order[k] = before[order[k]];
    nCat = q;
  }
  if (row_has_order() && nCat > 0) {
    const char *c2[CAT_ROW_MAX];
    for (k = 0; k < nCat; k++) c2[k] = rowsBuilt[idxCat[order[k]]].key2;
    memcpy(before, order, sizeof(int) * (size_t)nCat);
    q = row_merge(c2, nCat, order, CAT_ROW_MAX);
    for (k = 0; k < q; k++) order[k] = before[order[k]];
    nCat = q;
  }

  ceiling = row_limit();
  if (ceiling < 1 || ceiling > CAT_ROW_MAX) ceiling = CAT_ROW_MAX;
  for (k = 0; k < nCat && nOut < ceiling && nOut < CAT_ROW_MAX; k++)
    outRow[nOut++] = rowsBuilt[idxCat[order[k]]];

  printf("[desc] rows rebuilt without network: %d of %d%s\n",
         nOut, nRowsBuilt,
         swallowed ? " (some swallowed by a collection)" : "");
  fflush(stdout);
  nRowsBuilt = nOut;
  memcpy(rowsBuilt, outRow, sizeof(CatRow) * (size_t)nOut);
  cat_republish_rows(outRow, nOut);

  // THE SLOT THE COLLECTION FREED MUST BE FILLED, and only the network has what
  // to fill it with.
  //
  // The second half of #18 is this: "they still take up the 16-row limit and
  // push other collections". In the build the filter runs BEFORE becoming a
  // task, so a catalog inside a collection uses no slot — checked in
  // tests/colfileiras.sh. But when collections arrive AFTER the build finished
  // (slow sync, or a collection created in the web app with the TV on), the
  // ceiling
  // was already spent: here the swallowed rows leave and Home ends up with FEWER
  // rows than the limit, with the catalogs the ceiling had cut lost forever —
  // they were never downloaded, there's nothing to reorder.
  //
  // So the republish comes first (the screen improves at once, without waiting
  // for the network) and the cycle is only requested when both conditions hold:
  // some row left because of a collection AND there was a catalog the ceiling
  // kept from being requested. There's no loop:
  // the new cycle builds with the collections already loaded, so the next pass
  // here swallows nothing more. Zeroing the count makes that explicit instead of
  // depending on the value the next build will write.
  if (swallowed && catalogsNotRequests > 0) {
    printf("[desc] %d row(s) left for being inside a collection and %d "
           "catalog(s) were left beyond the cap: asking for a cycle to fill them\n",
           swallowed, catalogsNotRequests);
    fflush(stdout);
    catalogsNotRequests = 0;
    desc_repeat();
  }
}

void desc_repeat(void) {
  layoutGen++;
  genRequested++;
  if (!fetching) { desc_start(); return; }
  repeatToEnd = 1;
  printf("[desc] rebuild requested; the round in progress stops at the next safe point and restarts\n");
  fflush(stdout);
}

// See discovery.h and listReadInBack. Only the LIST changed: a pass that hasn't
// read it yet will read the new one, and the Trakt it already fetched still
// counts.
void desc_repeat_addons(void) {
  int served;
  pthread_mutex_lock(&listLock);
  served = fetching && !listReadInBack;
  if (served) { genRequested++; repeatToEnd = 1; }
  pthread_mutex_unlock(&listLock);
  if (!served) { desc_repeat(); return; }
  printf("[desc] new addons: the round in progress hasn't read the list yet; served by it\n");
  fflush(stdout);
}

// Logout: releases the manifest cache (it's the departed account's) and resets
// discovery state so the next session starts clean. The manifest cache is the
// only persistent allocation across cycles owned by this module.
void desc_forget(void) {
  maniCacheClear();
  pthread_mutex_lock(&discCatsLock);
  nDiscCats = 0;
  capDiscCats = 0;
  free(discCats);
  discCats = NULL;
  pthread_mutex_unlock(&discCatsLock);
  cw_service_reset();
}

// --- episodios sob demanda ---------------------------------------------------

// LRU CACHE OF SERIES /meta.
//
// ONE Cinemeta answer carries ALL seasons: `videos` comes whole and the
// per-season filter happens down here, for free. Still each season switch
// re-downloaded the whole body — on a long series that's hundreds of kilobytes
// of JSON per pill pressed, and that's what the owner felt as "takes long to
// update when switching season".
//
// Keeping only the last series made going back to the previous title repeat the
// whole transfer. Four answers cover normal back-and-forth navigation without
// letting memory use grow unbounded.
#define META_CACHE_N 4
static struct { char id[40]; char *body_text; unsigned use; } metaCache[META_CACHE_N];   // "series/tt..."
static unsigned metaClock;
static pthread_mutex_t metaLock = PTHREAD_MUTEX_INITIALIZER;

static char *metaCacheGet(const char *id) {
  char *r = NULL;
  pthread_mutex_lock(&metaLock);
  for (int i = 0; i < META_CACHE_N; i++)
    if (metaCache[i].body_text && !strcmp(metaCache[i].id, id)) {
      metaCache[i].use = ++metaClock;
      r = strdup(metaCache[i].body_text); /* o fio trabalha em copia estavel */
      break;
    }
  pthread_mutex_unlock(&metaLock);
  return r;
}

static void metaCacheStore(const char *id, const char *body_text) {
  int slot = 0;
  char *copy = strdup(body_text);
  if (!copy) return;
  pthread_mutex_lock(&metaLock);
  for (int i = 0; i < META_CACHE_N; i++) {
    if (metaCache[i].body_text && !strcmp(metaCache[i].id, id)) { slot = i; break; }
    if (!metaCache[i].body_text || metaCache[i].use < metaCache[slot].use) slot = i;
  }
  free(metaCache[slot].body_text);
  metaCache[slot].body_text = copy;
  metaCache[slot].use = ++metaClock;
  snprintf(metaCache[slot].id, sizeof metaCache[slot].id, "%s", id);
  pthread_mutex_unlock(&metaLock);
}

// TMDB's air_date is the exact day, where Cinemeta's can be one off (air_date.h). It
// only settles that one day, or fills an empty date: a larger gap means the two number
// the seasons differently, and it is another episode's date.
static int dayFromTmdb(const char *p, const char *f, CatEp *e) {
  char iso[24] = "", exact[sizeof e->data], near[12], text[sizeof e->data];
  long long ms;
  js_text_root_em(p, f, "air_date", iso, sizeof iso);
  if ((ms = js_ms_iso(iso)) <= 0) return 0;
  desc_data_long(iso, exact, sizeof exact);
  if (!strcmp(exact, e->data)) return 0;
  for (int step = -1; e->data[0] && step <= 1; step += 2) {
    time_t t = (time_t)(ms / 1000 + step * 86400);
    struct tm d;
    if (!gmtime_r(&t, &d)) return 0;
    strftime(near, sizeof near, "%Y-%m-%d", &d);
    desc_data_long(near, text, sizeof text);
    if (!strcmp(text, e->data)) break;
    if (step == 1) return 0;
  }
  snprintf(e->data, sizeof e->data, "%s", exact);
  return 1;
}

// How long the episode runs. Cinemeta only knows the show's usual length, and TMDB says
// null (left empty here) until an episode is close to airing.
static int runtimeFromTmdb(const char *p, const char *f, CatEp *e) {
  int min = (int)js_num(p, f, "runtime", 0.0);
  char text[sizeof e->duration];
  if (min <= 0 || min >= 1000) return 0;
  if (min >= 60) snprintf(text, sizeof text, i18n("%dh %dmin"), min / 60, min % 60);
  else snprintf(text, sizeof text, i18n("%d min"), min);
  if (!strcmp(text, e->duration)) return 0;
  snprintf(e->duration, sizeof e->duration, "%s", text);
  return 1;
}

// Publishes the critical part before any optional enrichment. That way the
// episode row appears after the first answer, without waiting for the two TMDB
// trips used for cast photos and characters.
// The localized /tv/<id>/season/<n> answer carries each episode's name,
// synopsis, running time and rating. Cinemeta provides the list quickly, but its texts are in
// English. Completing the list by the season/episode pair avoids changing
// another episode when the two sources' order diverges. The `texto` and `notas`
// options allow using the rule separately; the "Episodes" setting asks for
// both. Pure function for tests/cateps.c; returns how many episodes changed.
int desc_tmdb_enrich_season(const char *json, CatEp *eps, int n,
                                   int season, int text, int ratings) {
  const char *p;
  int made_ones = 0, i;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "episodes");
  while (p) {
    const char *f = js_end(p);
    int num = (int)js_num(p, f, "episode_number", -1);
    if (num >= 0) {
      for (i = 0; i < n; i++)
        if (eps[i].season == season && eps[i].episode2 == num) {
          int changed = runtimeFromTmdb(p, f, &eps[i]);
          if (text) {
            char name_str[sizeof eps[i].name_str] = "";
            char synopsis[sizeof eps[i].synopsis] = "";
            char still[128] = "";
            js_text_root_em(p, f, "name", name_str, sizeof name_str);
            js_text_root_em(p, f, "overview", synopsis, sizeof synopsis);
            js_text_root_em(p, f, "still_path", still, sizeof still);
            if (name_str[0] && strcmp(eps[i].name_str, name_str)) {
              snprintf(eps[i].name_str, sizeof eps[i].name_str, "%s", name_str);
              changed = 1;
            }
            if (synopsis[0] && strcmp(eps[i].synopsis, synopsis)) {
              snprintf(eps[i].synopsis, sizeof eps[i].synopsis, "%s", synopsis);
              changed = 1;
            }
            changed |= dayFromTmdb(p, f, &eps[i]);
            if (still[0] == '/') {
              char thumb[sizeof eps[i].thumb];
              snprintf(thumb, sizeof thumb, "https://image.tmdb.org/t/p/w780%s", still);
              if (strcmp(eps[i].thumb, thumb)) {
                snprintf(eps[i].thumb, sizeof eps[i].thumb, "%s", thumb);
                changed = 1;
              }
            }
          }
          if (ratings) {
            double v = js_num(p, f, "vote_average", 0.0);
            if (v > 0.0) {
              int rating = (int)(v * 10.0 + 0.5);
              if (eps[i].rating != rating) { eps[i].rating = rating; changed = 1; }
            }
          }
          made_ones += changed;
          break;
        }
    }
    p = js_next(f);
  }
  return made_ones;
}

// The account's metadata addon's /meta may carry videos[] in the profile's
// language. The base list is still Cinemeta's (season coverage); the addon only
// swaps texts for the pairs it knows. Don't replace with empty.
int desc_addon_enrich_episodes(const char *json, CatEp *eps, int n) {
  const char *p;
  int made_ones = 0;
  if (!json || !eps || n < 1) return 0;
  p = js_array(json, NULL, "videos");
  while (p) {
    const char *f = js_end(p);
    int season = (int)js_num(p, f, "season", -1);
    int episode2 = (int)js_num(p, f, "episode", -1);
    if (season > 0 && episode2 > 0)
      for (int i = 0; i < n; i++)
        if (eps[i].season == season && eps[i].episode2 == episode2) {
          char name_str[sizeof eps[i].name_str] = "";
          char synopsis[sizeof eps[i].synopsis] = "";
          int changed = 0;
          js_text_root_em(p, f, "name", name_str, sizeof name_str);
          if (!js_text_root_em(p, f, "overview", synopsis, sizeof synopsis))
            js_text_root_em(p, f, "description", synopsis, sizeof synopsis);
          if (name_str[0] && strcmp(eps[i].name_str, name_str)) {
            snprintf(eps[i].name_str, sizeof eps[i].name_str, "%s", name_str);
            changed = 1;
          }
          if (synopsis[0] && strcmp(eps[i].synopsis, synopsis)) {
            snprintf(eps[i].synopsis, sizeof eps[i].synopsis, "%s", synopsis);
            changed = 1;
          }
          made_ones += changed;
          break;
        }
    p = js_next(f);
  }
  return made_ones;
}

static int desc_addon_fetch_episodes(const char *series2, CatEp *eps, int n) {
  int addon = addonMetaPreferred(series2), made_ones = 0;
  char url[900], id[64] = "";
  char *body_text;
  const char *meta, *obj, *end_pos;
  if (addon < 0 || !series2 || !series2[0] || !eps || n < 1) return 0;
  if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
               addons_base(addon), series2) >= (int)sizeof url) return 0;
  body_text = net_download(url, 5);
  if (!body_text) return 0;
  meta = strstr(body_text, "\"meta\"");
  obj = meta ? strchr(meta, '{') : NULL;
  end_pos = obj ? js_end(obj) : NULL;
  if (obj && end_pos) {
    js_text_root_em(obj, end_pos, "id", id, sizeof id);
    if (!id[0] || !strcmp(id, series2))
      made_ones = desc_addon_enrich_episodes(obj, eps, n);
  }
  free(body_text);
  return made_ones;
}

static void desc_name_episode_current(CatItem *item, const CatEp *eps, int n,
                                    const char *nameBefore) {
  if (!item || !eps || item->season < 1 || item->episode2 < 1) return;
  for (int i = 0; i < n; i++)
    if (eps[i].season == item->season &&
        eps[i].episode2 == item->episode2 && eps[i].name_str[0] &&
        strcmp(eps[i].name_str, nameBefore ? nameBefore : "")) {
      snprintf(item->nameEpisode, sizeof item->nameEpisode, "%s", eps[i].name_str);
      break;
    }
}

// Fetches the open season before the others, without repeating requests. The
// full list stays in memory at the caller so each publish keeps translations
// already received for previous seasons.
static int desc_tmdb_fetch_seasons(CatEp *eps, int n, long tmdbId,
                                      const char *key2, int seasonIsOpen,
                                      int onlyIsOpen) {
  int made_ones = 0, i, j;
  for (i = 0; i < n; i++) {
    int s = eps[i].season, alreadyWas = 0;
    if ((s == seasonIsOpen) != onlyIsOpen) continue;
    for (j = 0; j < i; j++)
      if (eps[j].season == s) { alreadyWas = 1; break; }
    if (alreadyWas) continue;
    { char url[400];
      char *body_text;
      snprintf(url, sizeof url, "%s/tv/%ld/season/%d?api_key=%s&language=%s",
               TMDB, tmdbId, s, key2, desc_tmdb_lang());
      body_text = net_download(url, 15);
      if (body_text) {
        made_ones += desc_tmdb_enrich_season(body_text, eps, n, s, 1, 1);
        free(body_text);
      } }
  }
  return made_ones;
}

// Which kind(s) to ask Cinemeta's /meta for, in order. Movie and series are
// certain: one request. Anything else ("anime" from AIOMetadata catalogs, empty
// from a source that didn't say) is uncertain: series first — anime is almost
// always a series, and only the series answer can PROVE the type (seasons); the
// movie one is accepted without proof, and that's how an anime became "My Way
// Home".
int desc_meta_kinds(const char *kind, const char *out2[2]) {
  if (kind && !strcmp(kind, "series")) { out2[0] = "series"; return 1; }
  if (kind && !strcmp(kind, "movie"))  { out2[0] = "movie";  return 1; }
  out2[0] = "series";
  out2[1] = "movie";
  return 2;
}

// /meta cache key: type + id, never just the id.
void desc_meta_key(char *dst, size_t n, const char *kind, const char *id) {
  snprintf(dst, n, "%s/%s", kind ? kind : "", id ? id : "");
}

// Does the /meta answer have at least one video with season > 0?
int desc_meta_has_seasons(const char *body_text) {
  const char *v = body_text ? js_array(body_text, NULL, "videos") : NULL;
  while (v) {
    const char *f = js_end(v);
    if ((int)js_num(v, f, "season", -1) > 0) return 1;
    v = js_next(f);
  }
  return 0;
}

static int publishEpisodes(const char *body_text, int targetItem, const char *title_text,
                             int seasonSource) {
// Paired with CAT_EP_MAX (catalog.c): a title that fits in the store must not
// truncate at parse, and one that doesn't fit truncates here instead of
// clearing the others.
#define VIDEOS_MAX 1200
  CatEp *eps = malloc(sizeof(CatEp) * VIDEOS_MAX);
  int n = 0;
  if (!eps) return 0;
  const char *p = js_array(body_text, NULL, "videos");
  int american = air_american(body_text);
  while (p && n < VIDEOS_MAX) {
    const char *f = js_end(p);
    int t = (int)js_num(p, f, "season", -1);
    if (t > 0 && (!seasonSource || t == seasonSource)) {
      CatEp *e = &eps[n];
      char d[40] = "", day[12];
      memset(e, 0, sizeof *e);
      e->season = seasonSource ? 1 : t;
      e->episode2 = (int)js_num(p, f, "episode", 0);
      js_text(p, f, "name", e->name_str, sizeof e->name_str);
      js_text(p, f, "overview", e->synopsis, sizeof e->synopsis);
      js_text(p, f, "thumbnail", e->thumb, sizeof e->thumb);
      js_text(p, f, "released", d, sizeof d);
      air_day(d, american, day);
      desc_data_long(day, e->data, sizeof e->data);
      n++;
    }
    p = js_next(f);
  }
  for (int i = 1; i < n; i++) {
    CatEp k = eps[i];
    int j;
    for (j = i - 1; j >= 0 &&
         (eps[j].season > k.season ||
          (eps[j].season == k.season && eps[j].episode2 > k.episode2)); j--)
      eps[j + 1] = eps[j];
    eps[j + 1] = k;
  }
  if (n) cat_set_episodes(targetItem, eps, n);
  free(eps);
  milestone("episodios na tela");
  printf("[desc] %s: %d episodes published before the extras\n", title_text, n);
  fflush(stdout);
  return n;
}

// For an add-on's own IDs (tmdb:, tvdb:, kitsu:...), the episode info must come
// from whoever declares /meta/series. Cinemeta only accepts IMDb IDs.
// Validating the answer's ID avoids using another title's info if an add-on
// reuses the same route or answers with a generic fallback.
static char *metaSeriesOfAddons(const char *id) {
  int preferred = addonMetaPreferred(id);
  for (int step = -1; step < addons_n(); step++) {
    int i = step < 0 ? preferred : step;
    char url[ADD_URL_MAX + 96], replyId[64] = "";
    char *body_text;
    const char *meta, *obj, *end_pos;
    if (i < 0 || (step >= 0 && i == preferred) || !addons_meta_takes(i, "series", id) ||
        containsNoBox(addons_base(i), "cinemeta.strem.io")) continue;
    if (snprintf(url, sizeof url, "%s/meta/series/%s.json",
                 addons_base(i), id) >= (int)sizeof url) continue;
    body_text = net_download(url, 8);
    if (!body_text) continue;
    meta = strstr(body_text, "\"meta\"");
    obj = meta ? strchr(meta, '{') : NULL;
    end_pos = obj ? js_end(obj) : NULL;
    if (obj && end_pos) js_text_root_em(obj, end_pos, "id", replyId, sizeof replyId);
    if (obj && replyId[0] && !strcmp(replyId, id) &&
        desc_meta_has_seasons(body_text)) return body_text;
    free(body_text);
  }
  return NULL;
}

static void *fetchEps(void *u) {
  int targetItem = epItem;
  const CatItem *orig = cat_item(targetItem);
  CatItem base;
  const CatItem *it;
  char url[600], *body_text = NULL;
  char series2[64];
  char idArc[64] = "";
  int arc = series_alias_monster_card_season(orig);
  int bodyOfArc = 0;
  (void)u;
  if (!orig || !cat_id_source(orig)[0]) { threadEpLive = 0; return NULL; }
  // CHANNELS DON'T GO THROUGH HERE. Cinemeta only knows movies/series by IMDb
  // id ("tt..."); a channel id is "cs:channel:<hash>". "ehMovie = tipo !=
  // series" treated a channel as a movie, asked /meta/movie/<id> with an id
  // Cinemeta never had, AND the cut at the first ':' (below, when building
  // `serie`) reduced EVERY channel to "cs" — the same cache key for all, so the
  // first channel opened "leaked" cast/genre/rating to the following ones.
  // Measured: no channel has type "movie" or "series" (#37).
  if (ehChannel(orig->kind)) { threadEpLive = 0; return NULL; }
  // MOVIES GO THROUGH HERE TOO. /meta/movie carries cast, direction, genres and
  // rating — before only titles enriched in the catalog had a cast, and the
  // movie page opened without the row. What's series-only (episodes, seasons)
  // is skipped below.
  //
  // Cinemeta only knows IMDb IDs. Addons' own IDs go to their /meta/series
  // route; the prefix up to ':' is neither a title nor a cache key. AN
  // UNCERTAIN TYPE ("anime" from an AIOMetadata catalog, or anything that isn't
  // movie or series) DOESN'T BECOME A MOVIE BY DEFAULT: ask as series and, with
  // no season at all, as movie. What /meta answers decides, and the resolved
  // type is written to the item (the page, extras and TMDB read it from there).
  // See desc_meta_kinds.
  const char *kinds[2];
  int nKinds = desc_meta_kinds(orig->kind, kinds), ti, ehMovie = 1;
  base = *orig;
  it = &base;
  if (arc) prog_content_id(idArc, sizeof idArc, orig->imdb, NULL, NULL);
  { const char *dp;
    snprintf(series2, sizeof series2, "%s", cat_id_source(it));
    dp = !strncmp(series2, "tt", 2) ? strchr(series2, ':') : NULL;
    if (dp) *(char *)dp = 0; }

  // The arc's own info carries its episodes as season 1. Querying that ID first
  // avoids mixing the parent series' thumbs into the page.
  if (arc && idArc[0]) {
    body_text = metaSeriesOfAddons(idArc);
    if (body_text) { bodyOfArc = 1; ehMovie = 0; nKinds = 1; }
  }
  for (ti = 0; !body_text && !strncmp(series2, "tt", 2) && ti < nKinds; ti++) {
    char key2[40];
    int last = ti == nKinds - 1;
    // THE CACHE KEY CARRIES THE TYPE. It was only the id, and
    // /meta/movie/tt13293588 and /meta/series/tt13293588 are DIFFERENT titles
    // on Cinemeta: opened once as a movie, the wrong body stayed in the cache
    // and the next open, now as a series, read "meta from cache" with 0
    // episodes (log 2043).
    desc_meta_key(key2, sizeof key2, kinds[ti], series2);
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, kinds[ti], series2);
    free(body_text);
    body_text = metaCacheGet(key2);
    milestone(body_text ? "episodios: meta do cache" : "episodios: baixando meta");
    if (!body_text) {
      body_text = net_download(url, 25);
      if (!body_text) { if (last) break; continue; }
      metaCacheStore(key2, body_text);
    }
    ehMovie = strcmp(kinds[ti], "series") != 0;
    if (last || desc_meta_has_seasons(body_text)) break;
  }
  if (strcmp(base.kind, "movie") &&
      (!body_text || !desc_meta_has_seasons(body_text))) {
    free(body_text);
    body_text = metaSeriesOfAddons(series2);
    if (body_text) { ehMovie = 0; nKinds = 1; }
  }
  if (!body_text) { threadEpLive = 0; return NULL; }
  if (!base.imdbSource[0]) {
    const char *m = strstr(body_text, "\"meta\"");
    const char *obj = m ? strchr(m, '{') : NULL;
    const char *end_pos = obj ? js_end(obj) : NULL;
    char imdbReal[sizeof base.imdbSource] = "";
    if (obj && end_pos &&
        js_text_root_em(obj, end_pos, "imdb_id", imdbReal, sizeof imdbReal) &&
        imdbReal[0] == 't' && imdbReal[1] == 't')
      snprintf(base.imdbSource, sizeof base.imdbSource, "%s", imdbReal);
  }
  if (nKinds > 1) {
    const char *resolved = ehMovie ? "movie" : "series";
    printf("[desc] %s: catalog type '%s' resolved as '%s' by /meta\n",
           it->title_text, orig->kind, resolved);
    snprintf(base.kind, sizeof base.kind, "%s", resolved);
    // A TMDB id only counts with the right type (/movie/94664 and /tv/94664 are
    // different works); the /find below resolves it again by the new type.
    base.tmdb = 0;
  }
  if (!ehMovie) {
    publishEpisodes(body_text, targetItem, it->title_text,
                      arc && !bodyOfArc ? arc : 0);
    // Season and date of each episode for the still fallback: when TMDB splits
    // the series into other seasons (One Piece), they're how TMDB's still is
    // found (art_fallback.h).
    if (!bodyOfArc) art_fallback_episodes(series2, body_text);
  }
  // THE WATCHED EPISODES MAP IS NOT REQUESTED HERE, and this line exists to say
  // why: extras.c ALREADY downloads /shows/<id>/progress/watched when the title
  // opens, and now feeds vistoep from there. One version of this file did ask
  // again — two identical requests per title, the second overwriting the first
  // with the same data.
  // The SAME answer carries cast, direction and the season list. Fetching again
  // for each would be three trips to the same place.
  {
    CatItem edit = *it;
    if (arc && edit.season == arc) edit.season = 1;
    const char *c = js_array(body_text, NULL, "cast");
    int k = 0;
    while (c && k < CAT_CAST_MAX) {
      size_t n2 = 0;
      const char *p2 = c;
      if (*p2 != '"') break;
      p2++;
      while (*p2 && *p2 != '"' && n2 + 1 < sizeof edit.cast[k].name_str)
        edit.cast[k].name_str[n2++] = *p2++;
      edit.cast[k].name_str[n2] = 0;
      desc_undo_entities(edit.cast[k].name_str);   // "Ed O&apos;Neill"
      edit.cast[k].role[0] = 0;   // Cinemeta doesn't give the character
      edit.cast[k].photo[0] = 0;
      k++;
      p2++;
      while (*p2 == ' ') p2++;
      c = (*p2 == ',') ? p2 + 1 : NULL;
      while (c && *c == ' ') c++;
    }
    edit.nCast = k;
    { const char *dr = js_array(body_text, NULL, "director");
      if (dr && *dr == '"') {
        size_t n2 = 0;
        dr++;
        while (*dr && *dr != '"' && n2 + 1 < sizeof edit.direction)
          edit.direction[n2++] = *dr++;
        edit.direction[n2] = 0;
        desc_undo_entities(edit.direction);
      } }
    // GENRES, RATING AND COUNTRY. They came only from the CATALOG, and Cinemeta's
    // catalog carries
    // none of the three: the meta line had the TYPE ("Programa de TV") instead of
    // genres, no IMDb badge and no country. /meta carries all three, and this
    // function already has the answer at hand — not reading it wasted a trip
    // already paid for.
    { const char *g = js_array(body_text, NULL, "genres");
      char list[160]; size_t n3 = 0;
      list[0] = 0;
      while (g && *g == '"' && n3 + 1 < sizeof list) {
        const char *p2 = g + 1;
        if (n3) { // separador do web: espaco, ponto medio, espaco
          if (n3 + 4 >= sizeof list) break;
          list[n3++] = ' '; list[n3++] = '\xc2'; list[n3++] = '\xb7'; list[n3++] = ' ';
        }
        while (*p2 && *p2 != '"' && n3 + 1 < sizeof list) list[n3++] = *p2++;
        list[n3] = 0;
        if (*p2 == '"') p2++;
        while (*p2 == ' ') p2++;
        g = (*p2 == ',') ? p2 + 1 : NULL;
        while (g && *g == ' ') g++;
      }
      if (list[0]) snprintf(edit.genre_name, sizeof edit.genre_name, "%s", list); }
    { double rating = js_num(body_text, NULL, "imdbRating", 0.0);
      // The field comes as "8.1" (string or number); we store it times 10 to
      // fit in an int without losing the decimal, as the rest of the catalog
      // already does.
      if (rating > 0.0) {
        int n10 = (int)(rating * 10.0 + 0.5);
        if (n10 > 99) n10 /= 10;      // already came multiplied
        edit.rating = n10;
      } }
    js_text(body_text, NULL, "country", edit.country, sizeof edit.country);
    // RELEASE DATE for the title page's "Full release date" (Roro, 07/12).
    // The hero only had TMDB's date, which exists when the TMDB enrichment
    // and its Details toggle are on; Cinemeta's /meta always has `released`.
    // Root of the meta object: the episodes in videos[] have their own.
    { const char *m = strstr(body_text, "\"meta\"");
      const char *obj = m ? strchr(m, '{') : NULL;
      const char *endO = obj ? js_end(obj) : NULL;
      char rel[40] = "";
      if (obj && endO) js_text_root_em(obj, endO, "released", rel, sizeof rel);
      pthread_mutex_lock(&lancLock);
      snprintf(lancImdb, sizeof lancImdb, "%.23s", edit.imdb);
      { char *dp = strchr(lancImdb, ':'); if (dp) *dp = 0; }
      snprintf(lancData, sizeof lancData, "%.10s", rel);
      pthread_mutex_unlock(&lancLock); }
    // Seasons present, without repeats and in order.
    { const char *v = js_array(body_text, NULL, "videos");
      edit.nSeasons = 0;
      while (v) {
        const char *fv = js_end(v);
        int t2 = (int)js_num(v, fv, "season", -1);
        if (t2 > 0) {
          int j, found = 0;
          for (j = 0; j < edit.nSeasons; j++)
            if (edit.seasons[j] == t2) { found = 1; break; }
          if (!found && edit.nSeasons < CAT_TEMP_MAX) edit.seasons[edit.nSeasons++] = t2;
        }
        v = js_next(fv);
      }
      { int i2, j2, tmp;
        for (i2 = 0; i2 < edit.nSeasons; i2++)
          for (j2 = i2 + 1; j2 < edit.nSeasons; j2++)
            if (edit.seasons[j2] < edit.seasons[i2]) {
              tmp = edit.seasons[i2];
              edit.seasons[i2] = edit.seasons[j2];
              edit.seasons[j2] = tmp;
            } } }
    if (arc) {
      edit.nSeasons = 1;
      edit.seasons[0] = 1;
    }
    // Publishes text, genres and seasons before image enrichment.
    cat_update_item(targetItem, &edit);
    milestone("detalhe: meta basico na tela");
    // Cinemeta provides the base list. First try the texts from this profile's
    // metadata addon (no TMDB key needed); then complete the open season with
    // TMDB. The other seasons wait for the series info, so as not to delay its
    // title and art.
    CatEp *epsLocalized = NULL;
    int nEpsLocalized = 0, tmdbIdResolved = 0;
    long tmdbIdSeries = 0;
    char nameBefore[sizeof edit.nameEpisode] = "";
    const char *keyEps = desc_key_tmdb();
    if (!ehMovie) {
      nEpsLocalized = cat_n_episodes(targetItem);
      if (nEpsLocalized > 0)
        epsLocalized = malloc(sizeof(CatEp) * (size_t)nEpsLocalized);
      if (epsLocalized) {
        for (int i2 = 0; i2 < nEpsLocalized; i2++) {
          const CatEp *e0 = cat_episode(targetItem, i2);
          if (e0) epsLocalized[i2] = *e0;
          else memset(&epsLocalized[i2], 0, sizeof epsLocalized[i2]);
          if (epsLocalized[i2].season == edit.season &&
              epsLocalized[i2].episode2 == edit.episode2)
            snprintf(nameBefore, sizeof nameBefore, "%s", epsLocalized[i2].name_str);
        }
        int changed = desc_addon_fetch_episodes(arc ? idArc : series2, epsLocalized,
                                                  nEpsLocalized);
        if (changed) {
          cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
          desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                   nameBefore);
          printf("[desc] %s: addon added %d episodes\n",
                 edit.title_text, changed);
          fflush(stdout);
        }
      }
    }
    if (epsLocalized && settings_tmdb_on() && keyEps[0]) {
      // The shown season is the arc's series'. Only it can provide episode
      // names and images for this info.
      long tmdbId = arc && cat_id_lizzie(orig->imdb) ? 299939 :
                    arc || !edit.imdbSource[0] ? edit.tmdb : 0;
      const char *idTmdb = arc ? idArc : series2;
      if (tmdbId <= 0 && !strncmp(idTmdb, "tt", 2)) {
        char urlFind[400];
        char *respFind;
        snprintf(urlFind, sizeof urlFind,
                 "%s/find/%s?api_key=%s&external_source=imdb_id",
                 TMDB, idTmdb, keyEps);
        respFind = net_download(urlFind, 20);
        if (respFind) {
          const char *p3 = js_array(respFind, NULL, "tv_results");
          if (p3) tmdbId = (long)js_num(p3, js_end(p3), "id", 0.0);
          free(respFind);
        }
      }
      if (tmdbId > 0) {
        tmdbIdSeries = tmdbId;
        if (arc || !edit.imdbSource[0]) edit.tmdb = tmdbId;
        tmdbIdResolved = 1;
        int changed = desc_tmdb_fetch_seasons(
            epsLocalized, nEpsLocalized, tmdbId, keyEps,
            arc ? 1 : epTemp, 1);
        if (changed) {
          cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
          desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                   nameBefore);
        }
      }
    }
    { char idBase[24];
      const char *dp;
      snprintf(idBase, sizeof idBase, "%s", arc ? idArc : cat_id_source(it));
      dp = strchr(idBase, ':');
      if (dp) *(char *)dp = 0;
      if (!arc || !strncmp(idBase, "tt", 2)) {
        int nobody = !edit.nCast, tv = !strcmp(it->kind, "series");
        char was[sizeof edit.synopsis];
        snprintf(was, sizeof was, "%s", edit.synopsis);
        photosOfCast(&edit, idBase, tv);
        if (nobody) synopsisOfStub(&edit, body_text, was, tv);
      } }
    cat_update_item(targetItem, &edit);
    printf("[desc] %s: %d actors, dir='%s', %d seasons\n",
           edit.title_text, edit.nCast, edit.direction, edit.nSeasons);
    fflush(stdout);
    if (epsLocalized && tmdbIdResolved) {
      int changed = desc_tmdb_fetch_seasons(
          epsLocalized, nEpsLocalized, tmdbIdSeries, keyEps,
          arc ? 1 : epTemp, 0);
      if (changed) {
        cat_set_episodes(targetItem, epsLocalized, nEpsLocalized);
        desc_name_episode_current(&edit, epsLocalized, nEpsLocalized,
                                 nameBefore);
        cat_update_item(targetItem, &edit);
        printf("[desc] %s: TMDB added %d more episodes\n",
               edit.title_text, changed);
        fflush(stdout);
      }
    }
    free(epsLocalized);
  }

  free(body_text);
  threadEpLive = 0;
  return NULL;
}

// A request NOT YET SERVED, when one arrives with a thread in flight. This used
// to be `if (threadEpLive) return;` — the request was dropped on the floor, and
// switching season while the previous one loaded left the list on the WRONG
// season forever, with no retry. Keeping the last one (not queueing all) is
// right: the owner wants the season where they STOPPED, not the ones they
// passed through.
static int pendItem = -1, pendTemp;

// --- SEE ALL ----------------------------------------------------------------
//
// A list SEPARATE from the Home catalog, on purpose: Home keeps 12 per row and
// it's what the library and search scan. Dumping 200 items from a catalog in
// there would change what those two screens see because of a navigation the
// owner may close the next second.
#define VT_STEP 100        // the web's default `skipStep` when the addon doesn't say

static CatItem  vtItems[VT_MAX];
static int      vtN;
static char     vtBase[ADD_URL_MAX], vtKind[8], vtCat[96], vtGenre[96];
static int      vtPage, vtEnd, vtThreadLive, vtError;
static unsigned vtGen;
// Non-addon source opened by desc_see_all_source (issue #44): vtProvider 1 is
// TMDB, 2 is Trakt; vtSource is a zeroed copy of the ColSource so the "same
// source" memcmp is safe (the struct has padding).
static ColSource vtSource;
static int      vtProvider;
static pthread_mutex_t vtLock = PTHREAD_MUTEX_INITIALIZER;

// A TMDB result item (results[], items[], cast[], crew[], parts[]) becomes a
// CatItem. The id becomes "tmdb:<n>" — it's not imdb, and whoever opens
// resolves it via desc_request_title_tmdb (vertudo checks the prefix). The type
// comes from the item's media_type when present (combined_credits mixes movies
// and series); without it the source's default type applies.
static int ofMetaTmdb(const char *p, const char *f, const char *kindDefault,
                      CatItem *d) {
  char v[512];
  memset(d, 0, sizeof *d);
  long id = (long)js_num(p, f, "id", 0.0);
  if (id <= 0) return 0;
  if (!js_text(p, f, "title", d->title_text, sizeof d->title_text) &&
      !js_text(p, f, "name", d->title_text, sizeof d->title_text)) return 0;
  if (!js_text(p, f, "poster_path", v, sizeof v) || v[0] != '/') return 0;
  snprintf(d->poster, sizeof d->poster, "https://image.tmdb.org/t/p/w342%s", v);
  if (js_text(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    // w1280 and not original: see the math in the same passage in ofMeta — 33
    // MB decoded per art on the TV's weak core.
    snprintf(d->backdrop, sizeof d->backdrop, "https://image.tmdb.org/t/p/w1280%s", v);
  else snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (js_text(p, f, "backdrop_path", v, sizeof v) && v[0] == '/')
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb,
             "https://image.tmdb.org/t/p/w1280%s", v);
  { char mt[12] = "";
    js_text(p, f, "media_type", mt, sizeof mt);
    snprintf(d->kind, sizeof d->kind, "%s",
             !strcmp(mt, "tv") ? "series" : mt[0] ? "movie" : kindDefault); }
  snprintf(d->imdb, sizeof d->imdb, "tmdb:%ld", id);
  d->tmdb = id;
  { char dt[16] = "";
    if (!js_text(p, f, "release_date", dt, sizeof dt))
      js_text(p, f, "first_air_date", dt, sizeof dt);
    snprintf(d->meta, sizeof d->meta, "%.4s", dt); }
  snprintf(d->genre_name, sizeof d->genre_name, "%s", i18n(labelKindSing(d->kind)));
  d->rating = (int)(js_num(p, f, "vote_average", 0.0) * 10.0 + 0.5);
  js_text(p, f, "overview", d->synopsis, sizeof d->synopsis);
  series_alias_apply(d);
  return 1;
}

// A Trakt list entry ({type, movie:{...}} / {type, show:{...}}). Only what has
// ids.imdb goes in — without it there's no way to resolve the title in any
// catalog. The poster does NOT come in the list answer (the web reads
// entity.images, which only comes with extended=full; even then not every list
// has them) — trakt_decorate_batch fills it after parsing the page.
static int ofMetaTrakt(const char *p, const char *f, const char *media,
                       CatItem *d) {
  char raw[4096], ids[400], v[64];
  const char *e, *fe;
  int series2;
  memset(d, 0, sizeof *d);
  // The title object sits under "movie" or "show"; the source's media says
  // which, but both are accepted because mixed lists exist. js_raw returns the
  // raw object, with keys — parsing happens on that copy.
  series2 = !strcasecmp(media, "TV");
  if (!js_raw(p, f, series2 ? "show" : "movie", raw, sizeof raw)) {
    series2 = !series2;
    if (!js_raw(p, f, series2 ? "show" : "movie", raw, sizeof raw))
      return 0;
  }
  e = raw; fe = raw + strlen(raw);
  if (!js_raw(e, fe, "ids", ids, sizeof ids) ||
      !js_text(ids, ids + strlen(ids), "imdb", v, sizeof v) || !v[0])
      return 0;
  snprintf(d->imdb, sizeof d->imdb, "%s", v);
  if (!js_text(e, fe, "title", d->title_text, sizeof d->title_text) &&
      !js_text(e, fe, "name", d->title_text, sizeof d->title_text)) return 0;
  { long year = (long)js_num(e, fe, "year", 0.0);
    if (year) snprintf(d->meta, sizeof d->meta, "%ld", year); }
  snprintf(d->kind, sizeof d->kind, "%s", series2 ? "series" : "movie");
  snprintf(d->genre_name, sizeof d->genre_name, "%s", i18n(labelKindSing(d->kind)));
  return 1;
}

// Translates the site editor's "filters" object into TMDB /discover parameters
// — the same key list as the web's applyTmdbDiscoverFilters.
static void tmdbFilters(char *q, size_t n, const char *filters, int isTv) {
  const char *end_pos = filters ? filters + strlen(filters) : NULL;
  static const struct { const char *js, *url; int soTv; } M[] = {
    {"withGenres","with_genres",0}, {"withoutGenres","without_genres",0},
    {"voteAverageGte","vote_average.gte",0}, {"voteAverageLte","vote_average.lte",0},
    {"voteCountGte","vote_count.gte",0},
    {"withOriginalLanguage","with_original_language",0},
    {"withOriginCountry","with_origin_country",0},
    {"withKeywords","with_keywords",0}, {"withoutKeywords","without_keywords",0},
    {"withCompanies","with_companies",0}, {"withoutCompanies","without_companies",0},
    {"withNetworks","with_networks",1},
    {"withRuntimeGte","with_runtime.gte",0}, {"withRuntimeLte","with_runtime.lte",0},
  };
  char v[128];
  size_t u;
  if (!filters || *filters != '{') return;
  for (u = 0; u < sizeof M / sizeof *M; u++) {
    if (M[u].soTv && !isTv) continue;
    if (js_text(filters, end_pos, M[u].js, v, sizeof v) && v[0])
      snprintf(q + strlen(q), n - strlen(q), "&%s=%s", M[u].url, v);
  }
  if (js_text(filters, end_pos, "releaseDateGte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.gte=%s",
             isTv ? "first_air_date" : "release_date", v);
  if (js_text(filters, end_pos, "releaseDateLte", v, sizeof v) && v[0])
    snprintf(q + strlen(q), n - strlen(q), "&%s.lte=%s",
             isTv ? "first_air_date" : "release_date", v);
  { long year = (long)js_num(filters, end_pos, "year", 0.0);
    if (year > 0)
      snprintf(q + strlen(q), n - strlen(q), "&%s=%ld",
               isTv ? "first_air_date_year" : "year", year); }
  if (js_text(filters, end_pos, "withWatchProviders", v, sizeof v) && v[0]) {
    char reg[8] = "";
    js_text(filters, end_pos, "watchRegion", reg, sizeof reg);
    snprintf(q + strlen(q), n - strlen(q), "&watch_region=%s&with_watch_providers=%s",
             reg[0] ? reg : "US", v);
  }
}

// Builds the URL of page `pagina` of the TMDB source. Mirrors the web's
// fetchTmdbSourceItems:
// COLLECTION, LIST, PERSON/DIRECTOR and discover. Returns the name of the items
// array in the answer via `vetor` ("results", "items", "cast", "crew" or
// "parts") and 0 when the API key is missing.
static const char *tmdbBuildUrl(const ColSource *f, int page,
                                 char *url, size_t n) {
  int isTv = !strcasecmp(f->media, "TV") || !strcasecmp(f->tmdbKind, "NETWORK");
  const char *mt = isTv ? "tv" : "movie";
  const char *key2 = desc_key_tmdb();
  if (!key2[0]) return NULL;
  if (!strcasecmp(f->tmdbKind, "COLLECTION") && f->tmdbId > 0) {
    snprintf(url, n, "%s/collection/%ld?api_key=%s&language=%s",
             TMDB, f->tmdbId, key2, desc_tmdb_lang());
    return "parts";
  }
  if (!strcasecmp(f->tmdbKind, "LIST") && f->tmdbId > 0) {
    snprintf(url, n, "%s/list/%ld?api_key=%s&language=%s&page=%d",
             TMDB, f->tmdbId, key2, desc_tmdb_lang(), page);
    return "items";
  }
  if ((!strcasecmp(f->tmdbKind, "PERSON") || !strcasecmp(f->tmdbKind, "DIRECTOR"))
      && f->tmdbId > 0) {
    snprintf(url, n, "%s/person/%ld/combined_credits?api_key=%s&language=%s",
             TMDB, f->tmdbId, key2, desc_tmdb_lang());
    return !strcasecmp(f->tmdbKind, "DIRECTOR") ? "crew" : "cast";
  }
  { char q[1400] = "";
    snprintf(q, sizeof q, "&sort_by=%s",
             f->sort[0] ? f->sort
                           : isTv ? "first_air_date.desc" : "popularity.desc");
    tmdbFilters(q, sizeof q, f->filters, isTv);
    if (!strcasecmp(f->tmdbKind, "COMPANY") && f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&with_companies=%ld", f->tmdbId);
    else if (!strcasecmp(f->tmdbKind, "NETWORK") && f->tmdbId > 0) {
      // Network: same as the web — only what's already out, and with_status
      // excludes cancelled pilots and productions without a date.
      char today[12] = "";
      { time_t t = time(NULL); struct tm tmv;
        if (localtime_r(&t, &tmv))
          snprintf(today, sizeof today, "%04d-%02d-%02d",
                   tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday); }
      snprintf(q + strlen(q), sizeof q - strlen(q),
               "&with_networks=%ld&first_air_date.lte=%s&with_status=0|3|4",
               f->tmdbId, today[0] ? today : "9999-12-31");
    } else if (f->tmdbId > 0)
      snprintf(q + strlen(q), sizeof q - strlen(q), "&%s=%ld",
               isTv ? "with_networks" : "with_companies", f->tmdbId);
    snprintf(url, n, "%s/discover/%s?api_key=%s&language=%s&page=%d%s",
             TMDB, mt, key2, desc_tmdb_lang(), page, q);
    return "results";
  }
}

// One page of a Trakt list. "ALL" asks for movies and shows together, in the
// owner's order.
//
// WHO ASKS MATTERS. With only the app's key, Trakt hides PRIVATE lists: the
// owner's own list showed up in the Library (read with the token) and opened
// empty (read without it). So with Trakt linked the token goes first, then the
// owner's own address, and the key alone stays as the last resort: a public
// list must keep opening with an expired token or no account at all.
static char *traktListPage(const ColSource *s, int page) {
  const char *type = !strcasecmp(s->media, "ALL") ? "movie,show"
                   : !strcasecmp(s->media, "TV") ? "show" : "movie";
  char tail[160], url[320], aut[200], key2[160], *body_text, *empty = NULL;
  const char *cab[4];
  int step;
  snprintf(tail, sizeof tail, "%ld/items/%s?page=%d&limit=40&sort_by=%s&sort_how=%s",
           s->traktList, type, page, s->sort[0] ? s->sort : "rank",
           s->order[0] ? s->order : "asc");
  for (step = 0; step < 3; step++) {
    if (step < 2 ? !trakt_headers(cab, aut, sizeof aut, key2, sizeof key2)
                 : !trakt_headers_public(cab, key2, sizeof key2)) continue;
    snprintf(url, sizeof url, "https://api.trakt.tv/%s/%s",
             step == 1 ? "users/me/lists" : "lists", tail);
    body_text = net_download_with(url, 12, cab);
    if (body_text && *body_text == '[' && js_root_array(body_text)) {
      free(empty);
      return body_text;
    }
    printf("[see_all] trakt list %ld page %d, try %d: %s\n", s->traktList, page,
           step + 1, !body_text ? "no reply" : *body_text == '[' ? "empty" : "not a list");
    fflush(stdout);
    // An empty answer is only believed when no other way brings titles. Past
    // the first page it is simply the end of the list.
    if (body_text && *body_text == '[' && !empty) empty = body_text;
    else free(body_text);
    if (empty && page > 1) break;
  }
  return empty;
}

static void *threadSeeAll(void *u) {
  (void)u;
  for (;;) {
  char url[ADD_REQUEST_URL_MAX], base[ADD_URL_MAX], type[8], id[96], genre[96], encoded[290], *body_text;
  int raw=0, skip, cap, prov;unsigned generation;
  ColSource source2;
  pthread_mutex_lock(&vtLock);
  skip=vtPage;generation=vtGen;prov=vtProvider;
  memset(&source2,0,sizeof source2);source2=vtSource;
  snprintf(base,sizeof base,"%s",vtBase);snprintf(type,sizeof type,"%s",vtKind);
  snprintf(id,sizeof id,"%s",vtCat);snprintf(genre,sizeof genre,"%s",vtGenre);
  pthread_mutex_unlock(&vtLock);

  // NON-ADDON SOURCE (issue #44): a site collection folder whose content comes
  // from TMDB or Trakt, not from an addon catalog. vtPage here is the page
  // NUMBER (starts at 1), not the item skip.
  if (prov) {
    CatItem batch[48]; int nl=0, noMore=0, ok=0;
    body_text=NULL;
    if (prov==1) {
      const char *vec=tmdbBuildUrl(&source2,skip,url,sizeof url);
      if (vec) body_text=net_download(url,12);
      if (body_text) {
        const char *default_=!strcasecmp(source2.media,"TV")?"series":"movie";
        const char *p=js_array(body_text,NULL,vec);
        for(;p&&nl<48;p=js_next(js_end(p))) {
          const char *f=js_end(p);raw++;
          // DIRECTOR: the answer is the whole crew[] and only those with
          // job=Director go in — the web filters the same.
          if (!strcasecmp(source2.tmdbKind,"DIRECTOR")) {
            char job[48]="";
            js_text(p,f,"job",job,sizeof job);
            if (strcasecmp(job,"director")) continue;
          }
          if (ofMetaTmdb(p,f,default_,&batch[nl])) nl++;
        }
        if (!strcasecmp(source2.tmdbKind,"COLLECTION")||
            !strcasecmp(source2.tmdbKind,"PERSON")||
            !strcasecmp(source2.tmdbKind,"DIRECTOR")) noMore=1;
        else {
          long tp=(long)js_num(body_text,NULL,"total_pages",0);
          long pg=(long)js_num(body_text,NULL,"page",skip);
          if (!tp||pg>=tp||!nl) noMore=1;
        }
        ok=1;
      }
    } else {
      body_text=traktListPage(&source2,skip);
      if (body_text) {
        const char *p=js_root_array(body_text);
        for(;p&&nl<48;p=js_next(js_end(p))) {
          const char *f=js_end(p);raw++;
          if (ofMetaTrakt(p,f,source2.media,&batch[nl])) nl++;
        }
        // net_download doesn't return headers; fewer than a full page is the
        // end of the list (the web reads X-Pagination-Page-Count, same
        // effect).
        if (raw<40) noMore=1;
        ok=1;
      }
    }
    free(body_text);
    // Trakt items arrive without posters: the whole batch gets art from
    // Cinemeta at once, as the "Continue watching" row already does.
    if (prov==2&&nl) trakt_decorate_batch(batch,nl);
    pthread_mutex_lock(&vtLock);
    if(generation!=vtGen){pthread_mutex_unlock(&vtLock);continue;}
    { int added=0;
      for(int i=0;i<nl&&vtN<VT_MAX;i++){
        int dup=0;
        for(int j=0;j<vtN;j++)
          if(batch[i].imdb[0]&&!strcmp(vtItems[j].imdb,batch[i].imdb)
             &&!strcmp(vtItems[j].kind,batch[i].kind)){dup=1;break;}
        if(!dup){vtItems[vtN++]=batch[i];added++;}
      }
      vtError=!ok;
      if(ok){if(noMore||!added||vtN>=VT_MAX)vtEnd=1;else vtPage=skip+1;}
      vtThreadLive=0; }
    pthread_mutex_unlock(&vtLock);
    return NULL;
  }

  // TRAKT HOME ROW ("See all" of a bn_trakt_ row): the whole list in one go,
  // newest first, straight from trakt.c. There is no second page to ask for.
  if (!strcmp(base, TRAKT_BASE)) {
    int nl = 0, resp = 0;
    CatItem *batch = malloc(sizeof(CatItem) * 200);
    if (batch && !skip) nl = trakt_row(id, type, batch, 200, &resp);
    pthread_mutex_lock(&vtLock);
    if (generation != vtGen) { pthread_mutex_unlock(&vtLock); free(batch); continue; }
    for (int i = 0; i < nl && vtN < VT_MAX; i++) vtItems[vtN++] = batch[i];
    vtError = batch && !skip && !resp;
    vtEnd = 1;
    vtThreadLive = 0;
    pthread_mutex_unlock(&vtLock);
    free(batch);
    return NULL;
  }

  int z=0;
  for(const unsigned char *c=(const unsigned char *)genre;*c&&z<(int)sizeof encoded-4;c++) {
    if((*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||(*c>='0'&&*c<='9')||*c=='-'||*c=='_')encoded[z++]=*c;
    else {snprintf(encoded+z,4,"%%%02X",*c);z+=3;}
  }encoded[z]=0;
  char resource[512], xp[160];
  // A catalog with a required filter (Cinemeta "New": genre=<year>) keeps it
  // in "See all" when the person did not pick a genre.
  extraPadOf(base, type, id, xp, sizeof xp);
  if(genre[0])snprintf(resource,sizeof resource,"/catalog/%s/%s/genre=%s&skip=%d.json",type,id,encoded,skip);
  else if(xp[0]&&skip)snprintf(resource,sizeof resource,"/catalog/%s/%s/%s&skip=%d.json",type,id,xp,skip);
  else if(xp[0])snprintf(resource,sizeof resource,"/catalog/%s/%s/%s.json",type,id,xp);
  else if(skip)snprintf(resource,sizeof resource,"/catalog/%s/%s/skip=%d.json",type,id,skip);
  else snprintf(resource,sizeof resource,"/catalog/%s/%s.json",type,id);
  int built = 0;
  for (int a = 0; a < addons_n(); a++)
    if (!strcmp(addons_base(a), base)) {
      built = addons_build_url(a, resource, url, sizeof url);
      break;
    }
  if (!built) built = snprintf(url, sizeof url, "%s%s", base, resource) < (int)sizeof url;
  if (!built) { pthread_mutex_lock(&vtLock); vtError=1; vtThreadLive=0; pthread_mutex_unlock(&vtLock); return NULL; }
  body_text=net_download(url,10);
  cap=strstr(id,"top100")?100:strstr(id,"top250")?250:VT_MAX;
  pthread_mutex_lock(&vtLock);
  if(generation!=vtGen){pthread_mutex_unlock(&vtLock);free(body_text);continue;}
  pthread_mutex_unlock(&vtLock);
  const char *first=body_text?js_array(body_text,NULL,"metas"):NULL;
  int valid=body_text&&strstr(body_text,"\"metas\"");
  int added=0;
  for(const char *p=first;p;p=js_next(js_end(p))) {
    const char *f=js_end(p);raw++;
    CatItem it;
    if (ofMeta(p, f, type, &it)) {
      pthread_mutex_lock(&vtLock);
      int duplicate=0;
      for(int i=0;i<vtN;i++)if(it.imdb[0]&&!strcmp(vtItems[i].imdb,it.imdb)&&!strcmp(vtItems[i].kind,it.kind)){duplicate=1;break;}
      if(generation==vtGen&&vtN<cap&&!duplicate){vtItems[vtN++]=it;added++;}
      pthread_mutex_unlock(&vtLock);
    }
  }
  free(body_text);
  pthread_mutex_lock(&vtLock);
  if(generation!=vtGen){pthread_mutex_unlock(&vtLock);continue;}
  vtError=!valid;
  // Skip uses the received count, not an assumed 100. Many addons deliver 20/50
  // per page. Repetition without new ids also ends pagination.
  if(valid){vtPage+=raw;if(!raw||!added||vtN>=cap)vtEnd=1;}
  vtThreadLive=0;
  pthread_mutex_unlock(&vtLock);
  return NULL;
  }
}

static void vtFire(void) {
  pthread_t t;
  pthread_attr_t at;
  pthread_mutex_lock(&vtLock);
  if (vtThreadLive || vtEnd || (!vtBase[0] && !vtProvider)) {pthread_mutex_unlock(&vtLock);return;}
  vtThreadLive = 1;
  vtError=0;
  // threadSeeAll empilha buffers grandes; no macOS o stack padrao do pthread
  // estoura (collections.sh: Bus error em ___chkstk_darwin).
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 2u * 1024u * 1024u);
  if (pthread_create(&t, &at, threadSeeAll, NULL) != 0) vtThreadLive = 0;
  else pthread_detach(t);
  pthread_attr_destroy(&at);
  pthread_mutex_unlock(&vtLock);
}

void desc_see_all_open(const char *base, const char *kind, const char *catId) {
  desc_see_all_filter(base,kind,catId,"");
}
void desc_see_all_filter(const char *base, const char *kind, const char *catId,const char *genre) {
  if (!base || !kind || !catId) return;
  pthread_mutex_lock(&vtLock);
  // Same catalog already open: keep what was already read instead of starting
  // from zero (the owner may have gone back and come in again).
  if (!vtProvider && !strcmp(vtBase, base) && !strcmp(vtKind, kind) && !strcmp(vtCat, catId)
      && !strcmp(vtGenre,genre?genre:"") && vtN > 0) {
    pthread_mutex_unlock(&vtLock);
    return;
  }
  snprintf(vtBase, sizeof vtBase, "%s", base);
  snprintf(vtKind, sizeof vtKind, "%s", kind);
  snprintf(vtCat,  sizeof vtCat,  "%s", catId);
  snprintf(vtGenre,sizeof vtGenre,"%s",genre?genre:"");
  vtProvider=0;
  vtN = 0; vtPage = 0; vtEnd = 0;vtError=0;vtGen++;
  pthread_mutex_unlock(&vtLock);
  vtFire();
}

// Opens a non-addon collection folder source (issue #44): "tmdb" or "trakt".
// Same protocol as the addon catalog — new generation, memory kept between
// opens of the same source — only who answers changes.
void desc_see_all_source(const ColSource *s) {
  ColSource copy;
  if (!s || !s->prov[0]) return;
  memset(&copy, 0, sizeof copy); copy = *s;
  pthread_mutex_lock(&vtLock);
  if (vtProvider && !memcmp(&vtSource, &copy, sizeof copy) && vtN > 0) {
    pthread_mutex_unlock(&vtLock); return;
  }
  vtSource = copy;
  vtProvider = !strcmp(s->prov, "trakt") ? 2 : 1;
  vtBase[0] = 0;
  vtN = 0; vtPage = 1; vtEnd = 0; vtError = 0; vtGen++;
  pthread_mutex_unlock(&vtLock);
  vtFire();
}

void desc_see_all_more(void) { vtFire(); }
int  desc_see_all_n(void) { pthread_mutex_lock(&vtLock);int n=vtN;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_loading(void) { pthread_mutex_lock(&vtLock);int n=vtThreadLive;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_end(void) { pthread_mutex_lock(&vtLock);int n=vtEnd;pthread_mutex_unlock(&vtLock);return n; }
int  desc_see_all_error(void) { pthread_mutex_lock(&vtLock);int n=vtError;pthread_mutex_unlock(&vtLock);return n; }
void desc_see_all_close(void) { /* keeps what it read; see desc_see_all_open */ }

int desc_see_all_item(int i, CatItem *dst) {
  int ok = 0;
  pthread_mutex_lock(&vtLock);
  if (dst && i >= 0 && i < vtN) { memcpy(dst, &vtItems[i], sizeof *dst); ok = 1; }
  pthread_mutex_unlock(&vtLock);
  return ok;
}

void desc_episodes(int indexItem, int season) {
  if (threadEpLive) { pendItem = indexItem; pendTemp = season; return; }
  // The list is now SINGLE and covers all seasons, so having any episode of
  // this title is enough — switching tabs asks for nothing.
  (void)season;
  if (cat_n_episodes(indexItem) > 0) return;
  epItem = indexItem; epTemp = season;
  threadEpLive = 1;
  if (pthread_create(&threadEp, NULL, fetchEps, NULL) != 0) threadEpLive = 0;
  else pthread_detach(threadEp);
}

int desc_episodes_loading(int indexItem) {
  return (threadEpLive && epItem == indexItem) || pendItem == indexItem;
}

// Called per frame by whoever draws, so the stored request goes out as soon as
// the previous thread frees up.
void desc_episodes_pending(void) {
  int i, t;
  if (threadEpLive || pendItem < 0) return;
  i = pendItem; t = pendTemp;
  pendItem = -1;
  desc_episodes(i, t);
}

// --- TITLE ON DEMAND ---------------------------------------------------------
//
// Opening a credit from an actor's filmography, or a "More like this" item,
// needs the meta of a title the owner's catalog does NOT have. Before, these
// items stayed greyed out and didn't open, which made the filmography
// decorative.
//
// The meta comes from Cinemeta, the same source as the rest of the catalog, and
// the item goes at the END of the array (cat_append). The type isn't known in
// advance — TMDB says "movie"/"tv" on the credit, but Trakt's related doesn't —,
// so movie is tried and, failing that, series. Two calls in the worst case, one
// in the common one.
static char underId[24];
static long underTmdb;          // when > 0, the IMDb id still needs resolving
static char underKind[8];
static int  underIndex = -1;   // resultado, consumido por desc_title_ready
static int  underThreadLive;
static pthread_t underThread;

static void *fetchTitle(void *arg) {
  char url[200], id[24], *body_text;
  int found = -1, step;
  (void)arg;
  snprintf(id, sizeof id, "%s", underId);

  // An actor's credit comes with the TMDB id, not the IMDb one —
  // combined_credits has no imdb_id. `external_ids` does the translation, and
  // it's a single call, made only when the owner opens the credit.
  if (underTmdb > 0) {
    const char *key2 = desc_key_tmdb_fallback();   // opening a filmography credit
    id[0] = 0;
    if (key2 && key2[0]) {
      snprintf(url, sizeof url, "%s/%s/%ld/external_ids?api_key=%s", TMDB,
               strcmp(underKind, "tv") ? "movie" : "tv", underTmdb, key2);
      body_text = net_download(url, 15);
      if (body_text) { js_text(body_text, NULL, "imdb_id", id, sizeof id); free(body_text); }
    }
    if (!id[0] || id[0] != 't') {
      printf("[desc] on demand tmdb %ld -> no imdb\n", underTmdb); fflush(stdout);
      underIndex = -1; underThreadLive = 0; return NULL;
    }
    // Already have it? Then just open.
    { int j = cat_index_by_imdb(id);
      if (j >= 0) { underIndex = j; underThreadLive = 0; return NULL; } }
  }

  for (step = 0; step < 2 && found < 0; step++) {
    // TMDB already said whether the credit is TV. Asking movie first could
    // bring a different work with the same number in the movies catalog.
    const char *kind = underTmdb > 0 && !strcmp(underKind, "tv") ?
                       (step ? "movie" : "series") :
                       (step ? "series" : "movie");
    snprintf(url, sizeof url, "%s/meta/%s/%s.json", CINEMETA, kind, id);
    body_text = net_download(url, 20);
    if (!body_text) continue;
    { const char *m = strstr(body_text, "\"meta\"");
      CatItem it;
      if (m && ofMeta(m, NULL, kind, &it)) {
        if (it.imdb[0] && strcmp(it.imdb, id)) { free(body_text); continue; }
        // The request's own id rules: Cinemeta sometimes returns the field
        // empty, and without it the title would enter the catalog keyless and
        // couldn't be reopened or matched with progress.
        if (!it.imdb[0]) snprintf(it.imdb, sizeof it.imdb, "%s", id);
        found = cat_append(&it);
      } }
    free(body_text);
  }
  printf("[desc] on demand %s -> index %d\n", id, found); fflush(stdout);
  underIndex = found;
  underThreadLive = 0;
  return NULL;
}

void desc_request_title_tmdb(long tmdbId, const char *kind) {
  if (tmdbId <= 0 || underThreadLive) return;
  underTmdb = tmdbId;
  snprintf(underKind, sizeof underKind, "%s", kind ? kind : "movie");
  underId[0] = 0;
  underIndex = -1;
  underThreadLive = 1;
  if (pthread_create(&underThread, NULL, fetchTitle, NULL) != 0) underThreadLive = 0;
  else pthread_detach(underThread);
}

void desc_request_title(const char *imdb) {
  char id[24];
  const char *dp;
  if (!imdb || imdb[0] != 't' || underThreadLive) return;
  // Corta o sufixo de episodio, se vier: o meta e do TITULO.
  dp = strchr(imdb, ':');
  if (dp) { size_t k = (size_t)(dp - imdb);
            if (k >= sizeof id) k = sizeof id - 1;
            memcpy(id, imdb, k); id[k] = 0; }
  else snprintf(id, sizeof id, "%s", imdb);
  if (cat_index_by_imdb(id) >= 0) return;   // already have it
  snprintf(underId, sizeof underId, "%s", id);
  underTmdb = 0;
  underIndex = -1;
  underThreadLive = 1;
  if (pthread_create(&underThread, NULL, fetchTitle, NULL) != 0) underThreadLive = 0;
  else pthread_detach(underThread);
}

int desc_title_ready(void) { int v = underIndex; underIndex = -1; return v; }
int desc_title_fetching(void) { return underThreadLive; }

// Language of TMDB texts. It used to be just the UI language; now the account
// can choose another in Settings -> Integrations (tmdb_language), and "From the
// interface" stays the default — see settings_tmdb_lang().
const char *desc_tmdb_lang(void) { return settings_tmdb_lang(); }
