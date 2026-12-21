#include "hero_art.h"
#include "art_fallback.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// THREE RULES, in the order in which they are worth it.
//
// 1. metahub `background`: it is ALREADY 1920x1080 and costs 850 KB. Measured
//    on 17/09 with curl: /background/medium/, /big/, /large/ and /original/
//    return the SAME file, byte for byte. (Measured on 20/09: /background/small/
//    EXISTS and is another file, 480x270 and 12 KB — tex_cache.c uses it on
//    Tizen for cards.) When the
//    item has an IMDb id and no better background, this url is deterministic and
//    can be built without asking anyone.
// 2. TMDB `w1280` -> `original`: TMDB's backdrop ladder is
//    w300/w780/w1280/original, with nothing between 1280 and 3840. For the 1920
//    drawing, w1280 enlarges 1.5x; `original` is the only path to real pixels.
//    The decode is capped at 1920 by the cache ceiling (tex_get_hero), so the
//    cost is the download and the decoding, not the texture's memory.
// 3. What is already there. Includes the poster, which the home draws CONTAINED
//    on the right side instead of stretching — see drawArtHero.

// THE TITLE ID, WITHOUT THE EPISODE STUCK ON.
//
// A series "Continue watching" item stores `imdb` as "tt26545992:1:1" — id,
// season and episode in the same string, which is the key the app uses for
// progress. The metahub answers by PLAIN id: with the whole string the url comes
// out as "/tt26545992:1:1/1/1/original.jpg" and the server returns an empty
// body. MEASURED in the local log: three failed downloads before I noticed.
static const char *idClean(const char *imdb, char *dst, size_t size) {
  size_t i = 0;
  if (!imdb) return "";
  while (imdb[i] && imdb[i] != ':' && i + 1 < size) { dst[i] = imdb[i]; i++; }
  dst[i] = 0;
  return dst;
}

static int (*alreadyFailed)(const char *) = NULL;
void hero_art_set_failed(int (*failed)(const char *path_str)) {
  alreadyFailed = failed;
}
static int failed(const char *u) { return u && alreadyFailed && alreadyFailed(u); }

static int (*sameImage)(const char *, const char *) = NULL;
void hero_art_set_same(int (*same)(const char *a, const char *b)) {
  sameImage = same;
}

static int (*resolved)(const char *, char *, size_t) = NULL;
void hero_art_set_resolved(int (*f)(const char *url, char *out2, size_t size)) {
  resolved = f;
}

static int qualityImg = 1;
void hero_art_quality(int level) {
  if (level >= 0 && level <= 2) qualityImg = level;
}

// BACKGROUND IN `original` ONLY WHERE THE DECODE IS SCALED. On LG the JPEG goes
// through fast_jpeg.c (the TV's libjpeg, DCT reduction): a 3840x2160 backdrop
// comes out at 1920 without ever existing whole in memory. On Samsung the
// decode is the BROWSER's (createImageBitmap) and returns the full 3840x2160 —
// 33 MB in ABGR8888 — inside a 256 MiB WASM heap. MEASURED in record 1450
// (Tizen 6, 2 GB, 1.4.0): three `original` backgrounds decoded in 3 s, malloc
// from 21 to 68 MiB, 5.7 MiB free on the heap and `Aborted(OOM)` nine seconds
// later — the only fatal abort of 1.4.0. On Tizen HIGH stays at w1280 for
// background and still; the logo (small PNG) keeps going up.
static int bgOriginal(void) {
#ifdef __EMSCRIPTEN__
  return 0;
#else
  return qualityImg == 2;
#endif
}

const char *hero_art_url_card(const CatItem *item) {
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  if (item->poster[0]) return item->poster;
  return NULL;
}

// RING BUFFER, and not a single static one (issue #118, 1.4.2). The hero's
// drawing asks for the current art and the previous one in the SAME frame
// (home.c, artA/artB), and with a single `static char buf` the second request
// overwrote the first: the Continue watching hero drew the previous title's
// still. pin() is further below and is the same ring as the sources.
static const char *pin(const char *u, const char *tmp);

const char *hero_art_url_episode(const CatItem *item) {
  char buf[512];
  if (!item) return NULL;
  // ON LOW THE STILL COMES IN w780: it is the same image, at the size the
  // metahub serves fastest. The highlight enlarges it, and at this level that
  // is what was asked for.
  if (qualityImg == 0) {
    if (item->season <= 0 || item->episode2 <= 0) return NULL;
    if (strncmp(item->imdb, "tt", 2)) return NULL;
    { char id[32];
      idClean(item->imdb, id, sizeof id);
      snprintf(buf, sizeof buf,
               "https://episodes.metahub.space/%s/%d/%d/w780.jpg",
               id, item->season, item->episode2); }
    return pin(buf, buf);
  }
  if (item->season <= 0 || item->episode2 <= 0) return NULL;
  if (strncmp(item->imdb, "tt", 2)) return NULL;
  // THE STILL'S SIZE FOLLOWS THE CHOSEN QUALITY, and here the reason is MEASURED
  // on C9 with the slow-decode line:
  //
  //   metahub background   1920x1080  ->   348, 379, 348 ms
  //   still `original`     3840x2160  ->  1596, 1627, 1966 ms
  //
  // Two seconds is the art arriving after the person has already moved past it,
  // and that is what the owner saw ("taking much longer to load the art"). The
  // metahub has no fixed size for stills: `original` is whatever the source has,
  // and for several series that is 3840.
  //
  // On STANDARD the still comes in w1280 (1280x720, ~0.9 MP, on the order of
  // 150 ms) and the drawing enlarges it 1.5x — the same reasoning TMDB's
  // background used before, and that on an episode still costs less than
  // waiting two seconds for it. On HIGH the wait is worth it: that is what the
  // level exists for.
  { char id[32];
    const char *size = bgOriginal() ? "original" : "w1280";
    idClean(item->imdb, id, sizeof id);
    snprintf(buf, sizeof buf,
             "https://episodes.metahub.space/%s/%d/%d/%s.jpg",
             id, item->season, item->episode2, size); }
  return pin(buf, buf);
}

const char *hero_art_url(const CatItem *item) {
  char buf[512];   // goes out through the ring (pin): see hero_art_url_episode
  const char *b;
  if (!item) return NULL;
  // THE HAND-PICKED CHOICE WINS (#142): player, pause background and the detail
  // all go through here.
  if ((b = hero_art_url_chosen(item)) != NULL) return b;
  b = item->backdrop;
  // THE SAME IMAGE AS THE CARD, ALWAYS (19/09, owner's request): "clicking the
  // card and things simply getting positioned, not a page change". Until now
  // the hero and the detail asked for the METAHUB background for every title
  // with an IMDb id — another photo, another download, and when the metahub did
  // not have the title (404) the detail opened with NO art while the card showed
  // one. Now hero and detail are the file the card already downloaded, decoded
  // whole (tex_cache's promotion): zero new downloads, zero photo swaps. TMDB's
  // w1280 enlarges 1.5x on full screen; the metahub background (Cinemeta rows)
  // is already 1920. On HIGH TMDB goes up to `original`, which with the scaled
  // decode (fast_jpeg.c) comes out at 1920 without costing the whole 3840.
  if (b[0]) {
    if (bgOriginal()) {
      const char *p = strstr(b, "/t/p/w1280/");
      if (!p) p = strstr(b, "/t/p/w780/");
      if (p) {
        size_t pre = (size_t)(p - b);
        const char *rest = strchr(p + 5, '/');   // after the size
        if (pre < sizeof buf && rest && rest[1]) {
          snprintf(buf, sizeof buf, "%.*s/t/p/original/%s", (int)pre, b, rest + 1);
          return pin(buf, buf);
        }
      }
      { const char *p2 = strstr(b, "/medium/");
        if (p2 && strstr(b, "media.trakt.tv")) {
          size_t pre = (size_t)(p2 - b);
          if (pre < sizeof buf) {
            snprintf(buf, sizeof buf, "%.*s/full/%s", (int)pre, b, p2 + strlen("/medium/"));
            return pin(buf, buf);
          }
        } }
    }
    return b;
  }
  // NO BACKGROUND AT ALL: the metahub builds one by IMDb id — a real background
  // instead of the stretched poster. If it already failed, the poster.
  if (!strncmp(item->imdb, "tt", 2)) {
    char id[32];
    idClean(item->imdb, id, sizeof id);
    snprintf(buf, sizeof buf,
             "https://images.metahub.space/background/medium/%s/img", id);
    if (!failed(buf)) return pin(buf, buf);
  }
  if (item->poster[0]) return item->poster;
  return NULL;
}

// WHY THE "HERO BACKGROUND" SETTING DID NOTHING (22/09, owner: "the settings
// for selecting the art source is not working").
//
// The previous version only returned TMDB/Trakt when the item ALREADY carried
// that source's url (backdropTmdb/backdropTrakt), and NULL otherwise — and the
// caller (home.c, art_hero_of_item) fell back to hero_art_url(), the automatic
// art. A Cinemeta item arrives with `background` = metahub/<tt> (curl on the
// top movies on 22/09: the first three, all three like this) and nothing else:
//   1 Catalog   = backdropCatalog = backdrop = metahub/<tt>
//   2 Metahub   = metahub/<tt>, built by id: the SAME file
//   3 TMDB      = NULL -> automatic -> metahub/<tt>
//   4 Trakt     = NULL -> automatic -> metahub/<tt>
// Five choices, one image. backdropTmdb is only born when the title is OPENED
// (photosOfCast, discovery.c) or comes from a TMDB catalog; backdropTrakt only
// on an item coming from a Trakt list. And the card never read the setting.
//
// Now TMDB and Trakt with no url on the item become a VIRTUAL url by IMDb id
// (art_fallback.h), resolved on tex_cache's network thread: one query per title,
// cached on disk under the virtual one.
// The title's YEAR, from the catalog's "2022 · 3 temporadas" line. 0 = none.
static int yearOfItem(const CatItem *item) {
  const char *p = item->meta;
  for (; p && p[0]; p++)
    if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9' &&
        !(p[4] >= '0' && p[4] <= '9')) {
      int a = atoi(p);
      if (a > 1880 && a < 2100) return a;
    }
  return 0;
}

static int ehSeries(const CatItem *item) { return !strcmp(item->kind, "series"); }

// The title in a virtual url segment: the same code as af_encode
// (art_sources.c, which the resolver uses to decode), repeated here so this
// module stays dependency-free — several tests compile it on its own.
static void encode(const char *s, char *dst, size_t n) {
  static const char hex[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; s && *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  if (n) dst[k] = 0;
}

// ANIME: an anime addon id (kitsu:, mal:, anilist:) or, for a tt, genre
// Animation/Anime AND country Japan. Genre alone would catch Pixar and Disney,
// and each would cost two searches (Kitsu and AniList) for nothing.
static int ehAnime(const CatItem *item) {
  if (!strncmp(item->imdb, "kitsu:", 6) || !strncmp(item->imdb, "mal:", 4) ||
      !strncmp(item->imdb, "anilist:", 8)) return 1;
  if (strncmp(item->imdb, "tt", 2)) return 0;
  if (!strstr(item->genre_name, "Anima") && !strstr(item->genre_name, "Anime")) return 0;
  return strstr(item->country, "Jap") != NULL;
}

// TMDB size per device and quality (23/09/2026). MEASURED on C9 with a fresh
// connection, backdrop of The Shawshank Redemption: w780 63 KB 0.84-1.05 s,
// w1280 208 KB 1.14-1.19 s, original (1920 on this title) 446 KB 1.23-1.34 s;
// with the connection reused 0.26 / 0.32 / 0.37 s. The network barely
// separates the three: what separates them is the decode (the original of
// several titles is 3840, ~1.6 s on C9). Low = w780, Standard = w1280, High on
// LG = original; Samsung never original (bgOriginal).
static const char *sizeTmdb(int big) {
  if (qualityImg == 0) return "w780";
  return big && bgOriginal() ? "original" : "w1280";
}

// "/m278" or "/t1399" when the item already knows the TMDB id (Cinemeta's
// moviedb_id): the resolver skips the /find. "" when it does not know.
static const char *suffixTmdb(const CatItem *item, char *buf, size_t n) {
  buf[0] = 0;
  if (item->tmdb > 0 && item->kind[0])
    snprintf(buf, n, "/%c%ld", ehSeries(item) ? 't' : 'm', item->tmdb);
  return buf;
}

static const char *urlDaSource(const CatItem *item, int source2, int big,
                              char *out2, size_t size) {
  const char *b = NULL;
  char id[32], suf[24];
  int hasTt;
  if (!item) return NULL;
  hasTt = !strncmp(item->imdb, "tt", 2);
  if (hasTt) idClean(item->imdb, id, sizeof id);
  switch (source2) {
    case HERO_ART_TMDB_OTHER:
      if (!hasTt) return NULL;
      snprintf(out2, size, "%s" "tmdbalt/%s/%s%s", ART_VIRTUAL_PREFIX,
               sizeTmdb(big), id, suffixTmdb(item, suf, sizeof suf));
      return out2;
    case HERO_ART_APPLE: {
      // One size for card and highlight (the same file): 1920 on LG, 1280
      // on Samsung and on Low.
      char enc[200];
      int year = yearOfItem(item);
#ifdef __EMSCRIPTEN__
      const char *t = "1280";
#else
      const char *t = qualityImg == 0 ? "1280" : "1920";
#endif
      if (!hasTt || !year || !item->title_text[0]) return NULL;
      encode(item->title_text, enc, sizeof enc);
      snprintf(out2, size, "%s" "apple/%s/%s/%c/%d/%s", ART_VIRTUAL_PREFIX,
               t, id, ehSeries(item) ? 's' : 'm', year, enc);
      return out2;
    }
    case HERO_ART_ANIME: {
      char enc[200], aid[40];
      if (!ehAnime(item)) return NULL;
      if (hasTt) snprintf(aid, sizeof aid, "%s", id);
      else {
        // the whole "kitsu:7442"; a ":<episode>" after it is dropped.
        const char *d = strchr(item->imdb, ':');
        const char *d2 = d ? strchr(d + 1, ':') : NULL;
        size_t n = d2 ? (size_t)(d2 - item->imdb) : strlen(item->imdb);
        if (n >= sizeof aid) return NULL;
        memcpy(aid, item->imdb, n); aid[n] = 0;
      }
      encode(item->title_text, enc, sizeof enc);
      snprintf(out2, size, "%s" "anime/large/%s/%c/%d/%s", ART_VIRTUAL_PREFIX,
               aid, ehSeries(item) ? 's' : 'm', yearOfItem(item), enc);
      return out2;
    }
    case HERO_ART_CATALOG:
      b = item->backdropCatalog[0] ? item->backdropCatalog
        : item->backdrop[0] ? item->backdrop : NULL;
      break;
    case HERO_ART_METAHUB:
      // A single size (medium = 1920, see rule 1 at the top); the card on Tizen
      // drops to /small/ inside tex_cache.
      if (!hasTt) return NULL;
      snprintf(out2, size, "https://images.metahub.space/background/medium/%s/img", id);
      return out2;
    case HERO_ART_TMDB:
      b = item->backdropTmdb[0] ? item->backdropTmdb :
          strstr(item->backdrop, "image.tmdb.org/t/p/") ? item->backdrop : NULL;
      if (!b && hasTt) {
        snprintf(out2, size, "%s" "tmdb/%s/%s%s", ART_VIRTUAL_PREFIX,
                 sizeTmdb(big), id, suffixTmdb(item, suf, sizeof suf));
        return out2;
      }
      break;
    case HERO_ART_TRAKT:
      b = item->backdropTrakt[0] ? item->backdropTrakt :
          strstr(item->backdrop, "media.trakt.tv/") ? item->backdrop : NULL;
      if (!b && hasTt) {
        snprintf(out2, size, "%s" "trakt/%s/%s", ART_VIRTUAL_PREFIX,
                 big && bgOriginal() ? "full" : "medium", id);
        return out2;
      }
      break;
    default: return NULL;
  }
  if (!b || !b[0]) return NULL;
  if (!big || !bgOriginal()) return b;
  // Full screen on HIGH: the same step up to the original that hero_art_url
// makes.
  { const char *p = strstr(b, "/t/p/w1280/");
    if (!p) p = strstr(b, "/t/p/w780/");
    if (p) {
      size_t pre = (size_t)(p - b);
      const char *rest = strchr(p + 5, '/');
      if (pre < size && rest && rest[1]) {
        snprintf(out2, size, "%.*s/t/p/original/%s", (int)pre, b, rest + 1);
        return out2;
      }
    } }
  { const char *p2 = strstr(b, "/medium/");
    if (p2 && strstr(b, "media.trakt.tv/")) {
      size_t pre = (size_t)(p2 - b);
      if (pre < size) {
        snprintf(out2, size, "%.*s/full/%s", (int)pre, b, p2 + strlen("/medium/"));
        return out2;
      }
    } }
  return b;
}

// The hero asks for the current and the previous art in the same frame during
// the blend, and the card and highlight of the same title do too. A single
// buffer would make the last url built overwrite the others. The attempts are
// built in a LOCAL buffer and only the winner takes up the ring — this way each
// call spends ONE slot, and 16 covers current/previous highlight, prefetch and
// the frame's cards with room to spare.
static const char *pin(const char *u, const char *tmp) {
  static char ring[16][512];
  static int turn;
  char *b;
  if (u != tmp) return u;              // the item's own url: already stable
  b = ring[turn++ % 16];
  snprintf(b, sizeof ring[0], "%s", tmp);
  return b;
}

// --- THE HAND-PICKED CHOICE (#142) -------------------------------------------
// See hero_art.h. Everything here is cheap on purpose: with the table empty the
// two registered functions return NULL on the first line, and that is the home
// case for almost everyone.
static const char *(*escBg)(const char *) = NULL;
static const char *(*escLogo)(const char *) = NULL;
static int escSuspended;

void hero_art_set_choice(const char *(*bg)(const char *id),
                              const char *(*logo)(const char *id)) {
  escBg = bg;
  escLogo = logo;
}
void hero_art_choice_suspend(int yes) { escSuspended = yes ? 1 : 0; }

void hero_art_id_choice(const CatItem *item, char *dst, size_t n) {
  if (!n) return;
  dst[0] = 0;
  if (!item) return;
  if (item->imdb[0]) snprintf(dst, n, "%s", item->imdb);
  else if (item->tmdb > 0)
    snprintf(dst, n, "tmdb:%c%ld", ehSeries(item) ? 't' : 'm', item->tmdb);
}

const char *hero_art_url_chosen(const CatItem *item) {
  char id[64];
  const char *u;
  if (!item || !escBg || escSuspended) return NULL;
  hero_art_id_choice(item, id, sizeof id);
  if (!id[0] || !(u = escBg(id)) || !u[0]) return NULL;
  u = hero_art_url_choice_big(u);
  return failed(u) ? NULL : u;
}

// STORED AT THE CARD'S SIZE (TMDB w1280), REQUESTED AT THE FULL-SCREEN ONE: the
// same ladder as sizeTmdb — w780 on low, original on LG's high. Without this a
// choice made on Samsung would request original on LG and vice versa. The
// choice screen requests the preview through here too: the texture it loads is
// the same one the highlight will request after OK.
const char *hero_art_url_choice_big(const char *u) {
  char buf[512];
  const char *p;
  if (!u || !u[0]) return u;
  if ((p = strstr(u, "/t/p/")) != NULL) {
    const char *name_str = strchr(p + 5, '/');
    size_t pre = (size_t)(p - u);
    if (name_str && name_str[1] && pre < 300) {
      snprintf(buf, sizeof buf, "%.*s/t/p/%s%s", (int)pre, u, sizeTmdb(1), name_str);
      return pin(buf, buf);
    }
  }
  return u;
}

const char *hero_art_logo_chosen(const CatItem *item) {
  char id[64];
  const char *u;
  if (!item || !escLogo || escSuspended) return NULL;
  hero_art_id_choice(item, id, sizeof id);
  if (!id[0] || !(u = escLogo(id)) || !u[0]) return NULL;
  u = hero_art_url_logo(u);
  return u && !failed(u) ? u : NULL;
}

const char *hero_art_url_source(const CatItem *item, int source2) {
  char tmp[512];
  if (!item) return NULL;
  if (source2 <= HERO_ART_AUTO) return hero_art_url(item);
  return pin(urlDaSource(item, source2, 1, tmp, sizeof tmp), tmp);
}

// THE SAME PHOTO at different sizes counts as equal: TMDB w1280 and original
// of the same file, Trakt medium and full, metahub by id. Without this the
// "different" mode would accept the card's own original as "another art".
static void keyPhoto(const char *u, char *k, size_t n) {
  const char *p;
  if (!u) { k[0] = 0; return; }
  if ((p = strstr(u, "/t/p/")) != NULL && (p = strchr(p + 5, '/')) != NULL) {
    snprintf(k, n, "tmdb%s", p); return;
  }
  if (strstr(u, "media.trakt.tv/") &&
      ((p = strstr(u, "/medium/")) != NULL || (p = strstr(u, "/full/")) != NULL)) {
    snprintf(k, n, "trakt%s", strchr(p + 1, '/')); return;
  }
  if ((p = strstr(u, "images.metahub.space/background/")) != NULL &&
      (p = strchr(p + 32, '/')) != NULL) {
    snprintf(k, n, "metahub%s", p); return;
  }
  if (!strncmp(u, ART_VIRTUAL_PREFIX, strlen(ART_VIRTUAL_PREFIX))) {
    const char *f = u + strlen(ART_VIRTUAL_PREFIX), *t = strchr(f, '/');
    if (t && (p = strchr(t + 1, '/')) != NULL) {
      snprintf(k, n, "v%.*s%s", (int)(t - f), f, p); return;
    }
  }
  snprintf(k, n, "%s", u);
}
static int samePhoto(const char *a, const char *b) {
  char ka[512], kb[512];
  if (!a || !b) return 0;
  keyPhoto(a, ka, sizeof ka);
  keyPhoto(b, kb, sizeof kb);
  if (!strcmp(ka, kb)) return 1;
  // An already resolved virtual one compares by the REAL url: TMDB's other that
  // landed on the same backdrop as the card (at another size) is the same photo.
  if (resolved) {
    char ra[600], rb[600];
    const char *xa = resolved(a, ra, sizeof ra) ? ra : a;
    const char *xb = resolved(b, rb, sizeof rb) ? rb : b;
    if (xa != a || xb != b) {
      keyPhoto(xa, ka, sizeof ka);
      keyPhoto(xb, kb, sizeof kb);
      if (!strcmp(ka, kb)) return 1;
    }
  }
  // Different paths, same file: the Cinemeta catalog x metahub by id (1763947
  // bytes in both in report 1669), or a virtual one that resolved to the card's
  // url. It is only known after the download.
  return sameImage && sameImage(a, b);
}

const char *hero_art_url_card_source(const CatItem *item, int source2, int different) {
  char tmp[512];
  const char *u;
  if (!item) return NULL;
  // Different ON: the card keeps the catalog art, always; the chosen source
  // goes only to the highlight and the detail (rule in the .h).
  if (different || source2 <= HERO_ART_AUTO) return hero_art_url_card(item);
  u = urlDaSource(item, source2, 0, tmp, sizeof tmp);
  if (u && !failed(u)) return pin(u, tmp);
  return hero_art_url_card(item);
}

const char *hero_art_url_highlight(const CatItem *item, int source2, int different) {
  // Search order for "another art" when the chosen one does not work: TMDB and
  // Trakt first because they are the ones that usually are ANOTHER photo from
  // the metahub/Cinemeta; the metahub and the catalog last.
  // (23/09) Apple and TMDB's OTHER first: they are the only ones that do not come
  // from the same pile of TMDB backdrops the metahub uses (see HERO_ART_TMDB_OTHER
  // in the .h). Apple is also the fastest measured on C9 (search 0.4-0.5 s +
  // image 0.25-0.29 s, against TMDB's 0.7 + 1.2 s with a fresh connection).
  // (23/09) Trakt LEFT the automatic search: its fanart says neither the language
  // nor whether it has lettering, and on C9 a poster came with a title on top
  // (The Runner in Polish, Batman Knightfall with the giant name behind our
  // logo). It still applies when the owner picks Trakt by hand (`fonte` above).
  static const int ORDER[] = { HERO_ART_APPLE, HERO_ART_TMDB_OTHER,
                               HERO_ART_ANIME,
                               HERO_ART_TMDB,
                               HERO_ART_METAHUB, HERO_ART_CATALOG };
  char tmp[512];
  const char *card, *u;
  int i;
  if (!item) return NULL;
  // The hand-picked choice wins over the Settings source and "another art"
  // (#142).
  if ((u = hero_art_url_chosen(item)) != NULL) return u;
  if (!different) {
    // STANDARD: the same image as the card (19/09), now with the chosen source
    // applying to both. With no source, the automatic art.
    if (source2 <= HERO_ART_AUTO) return hero_art_url(item);
    u = urlDaSource(item, source2, 1, tmp, sizeof tmp);
    if (u && !failed(u)) return pin(u, tmp);
    return hero_art_url(item);
  }
  card = hero_art_url_card(item);
  // With another art, TMDB is TMDB's OTHER backdrop, not the default.
  if (source2 == HERO_ART_TMDB) source2 = HERO_ART_TMDB_OTHER;
  if (source2 > HERO_ART_AUTO) {
    u = urlDaSource(item, source2, 1, tmp, sizeof tmp);
    if (u && !failed(u) && !samePhoto(u, card)) return pin(u, tmp);
  }
  for (i = 0; i < (int)(sizeof ORDER / sizeof *ORDER); i++) {
    if (ORDER[i] == source2) continue;
    u = urlDaSource(item, ORDER[i], 1, tmp, sizeof tmp);
    if (u && !failed(u) && !samePhoto(u, card)) return pin(u, tmp);
  }
  // No other exists (no IMDb id, everything failed): the card's, which is
  // better than an empty screen.
  return hero_art_url(item);
}

// THE TITLE'S LOGO. The same problem as the background, on a different ladder.
//
// Cinemeta returns TMDB's logo at `/t/p/original/`, and the largest drawing
// that exists for it is 1000 px wide (NV_DETW_LOGO_MAXW). MEASURED on 17/09
// with curl on a real title's logo (xSj9QrjsR8fZnSuEt6e7QZvrqSy.png):
// `original` is 4127x2000 and 11.9 MB, `w1280` is 1279x620 and 828 KB, `w780`
// is 780x378 and 321 KB, `w500` is 499x242 and 144 KB. That is ten times fewer
// pixels to decode, reaching the same drawing — in C9's log that `original` took
// 1303, 1464 and 1480 ms, three times, to come out at 480, 512 and 640 px wide.
//
// TMDB's documented logo ladder stops at w500, but the CDN answers w780 and
// w1280 (checked above, both with 200 and a PNG of the requested size) — the
// resizer is the same for all types.
//
// On high the interface is drawn at 2x, so the logo may take up 2000 px and only
// `original` has the pixels for that.
// WHY A RING OF BUFFERS and not a single static one, like the rest of this file:
// the full-screen background is ONE per frame, but the logo is not. The home
// draws the highlight's, the collection's and the focused card's in the SAME
// frame, and each calls tex_get, tex_aspect and tex_brand_dark with the
// string — if all shared one buffer, the second drawing would overwrite the url
// the first is still using and the textures would come out swapped. Four covers
// the simultaneous drawings that exist today with room to spare.
#define LOGO_RING 4
const char *hero_art_url_logo(const char *logo) {
  return hero_art_url_logo_larg(logo, 0.0f);
}

// SIZE BY DRAWING. TMDB serves the same logo in w300, w500, w780, w1280
// and original; a row card draws the logo at ~300 px and the detail at up to
// 1000. MEASURED on C9 on 19/09: logos of 1280x1152 and 1280x1307 (PNG, w1280)
// took 300 to 460 ms to become a 480 to 640 px texture — the decode of a whole
// backdrop for a card's logo. `larg` 0 = not known: the quality's ceiling
// stays, as before. Low quality goes down one step; high always asks for the
// original.
const char *hero_art_url_logo_larg(const char *logo, float larg) {
  static char ring[LOGO_RING][512];
  static int turn;
  char *buf;
  const char *p, *name_str;
  const char *size;
  // ONE SIZE ONLY, for everywhere (owner, 20/09/2026: "the title art takes a
  // long time to load and we already have the art on the card — can't we use
  // one in high for everything?"). Before, the w300/w500/w780/w1280 ladder
  // followed the requested width: the open card asked for w500, the hero and
  // the detail w1280 — three different FILES of the same logo, and opening the
  // title downloaded the w1280 from scratch even with the w500 already on
  // screen. Now the URL is the same everywhere: the first to show it downloads
  // once, the others reuse the file (the decode scales up locally, with no
  // network). The card pays for a bigger PNG (~150 KB against ~60), once per
  // title.
  (void)larg;
  if (qualityImg == 2) size = "original";
  else size = qualityImg == 0 ? "w500" : "w1280";
  if (!logo || !logo[0]) return logo;
  // SVG DOES NOT DECODE. An item with a .svg logo may already be stored in the
  // catalog cache (entered before the discovery filter); returning the url would
  // make the drawing ask for a texture that dies at "resposta nao e imagem"
  // (response is not an image) and stays FAILED forever — and meanwhile the
  // logo's box stayed empty instead of falling back to the written name,
  // because to whoever draws, "svg" and "loading" are indistinguishable. NULL
  // returns the usual fallback.
  { size_t n = strlen(logo);
    if (n > 4 && !strcmp(logo + n - 4, ".svg")) return NULL; }
  p = strstr(logo, "/t/p/");
  if (!p) return logo;                       // metahub, local file, etc.
  name_str = strchr(p + 5, '/');                 // skips the size that came along
  if (!name_str || !name_str[1]) return logo;
  buf = ring[turn];
  turn = (turn + 1) % LOGO_RING;
  { size_t pre = (size_t)(p - logo);
    if (pre >= sizeof ring[0]) return logo;
    snprintf(buf, sizeof ring[0], "%.*s/t/p/%s%s", (int)pre, logo, size, name_str); }
  return buf;
}

typedef struct {
  char imdb[sizeof(((CatItem *)0)->imdb)];
  char kind[sizeof(((CatItem *)0)->kind)];
  char url[512];
  int active;
} LogoSession;

static LogoSession logoSession;

static int logo_session_same(const CatItem *item) {
  return item && item->imdb[0] && logoSession.active &&
         !strcmp(logoSession.imdb, item->imdb) &&
         !strcmp(logoSession.kind, item->kind);
}

static void logo_session_store(const char *url) {
  if (url && url[0]) snprintf(logoSession.url, sizeof logoSession.url, "%s", url);
}

void hero_art_logo_session_start(const CatItem *item) {
  const char *url;
  if (!item || !item->imdb[0]) {
    memset(&logoSession, 0, sizeof logoSession);
    return;
  }
  if (logo_session_same(item)) {
    // Only a definitive failure releases the selection. While it is pending, the
    // screen keeps pointing at the art that was already chosen.
    if (logoSession.url[0] && failed(logoSession.url)) logoSession.url[0] = 0;
  } else {
    memset(&logoSession, 0, sizeof logoSession);
    logoSession.active = 1;
    snprintf(logoSession.imdb, sizeof logoSession.imdb, "%s", item->imdb);
    snprintf(logoSession.kind, sizeof logoSession.kind, "%s", item->kind);
  }
  if (!logoSession.url[0] && item->logo[0]) {
    url = hero_art_url_logo(item->logo);
    if (url && !failed(url)) logo_session_store(url);
  }
}

const char *hero_art_logo_session(const CatItem *item) {
  const char *url;
  if ((url = hero_art_logo_chosen(item)) != NULL) return url;
  if (!item || !item->logo[0])
    return logo_session_same(item) && logoSession.url[0] &&
                   !failed(logoSession.url) ? logoSession.url : NULL;
  if (logo_session_same(item)) {
    if (logoSession.url[0] && !failed(logoSession.url)) return logoSession.url;
    logoSession.url[0] = 0;
    url = hero_art_url_logo(item->logo);
    if (url && !failed(url)) logo_session_store(url);
    return url;
  }
  // The Home without an open session only normalizes the current item; it does
  // not turn it into a snapshot, so a neighboring card never steals the
  // identity.
  return hero_art_url_logo(item->logo);
}

const char *hero_art_logo_session_observe(const CatItem *item) {
  { const char *e = hero_art_logo_chosen(item); if (e) return e; }
  if (!item || !item->imdb[0])
    return item && item->logo[0] ? hero_art_url_logo(item->logo) : NULL;
  if (!logo_session_same(item)) {
    memset(&logoSession, 0, sizeof logoSession);
    logoSession.active = 1;
    snprintf(logoSession.imdb, sizeof logoSession.imdb, "%s", item->imdb);
    snprintf(logoSession.kind, sizeof logoSession.kind, "%s", item->kind);
  }
  if (logoSession.url[0] && !failed(logoSession.url)) return logoSession.url;
  logoSession.url[0] = 0;
  if (item->logo[0]) {
    const char *url = hero_art_url_logo(item->logo);
    if (url && !failed(url)) logo_session_store(url);
    return url;
  }
  return NULL;
}

const char *hero_art_logo_session_larg(const CatItem *item, float larg) {
  { const char *e = hero_art_logo_chosen(item); if (e) return e; }
  if (logo_session_same(item)) return hero_art_logo_session(item);
  return item && item->logo[0] ? hero_art_url_logo_larg(item->logo, larg) : NULL;
}
