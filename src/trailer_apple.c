#include "trailer_apple.h"
#include "discovery.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "settings.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>
#include <dirent.h>

#define TA_MAX 32
typedef struct {
  char imdb[16];
  char url[1024];       // Apple master (full ABR)
  char plays[600];       // LG: file:// of the master reduced to ONE variant; Samsung: URL of its media playlist (variantMedia); or empty
  int  playsWhich;        // quality ceiling with which `toca` was built
  int  refreshing;       // a fresh copy of the master is being fetched
  int  swappedH264;      // premium died and was swapped for H.264 this run
  int  premium;         // `toca` holds a 4K/HEVC/HDR variant (not the H.264 SDR one)
  long expires;
  int  emFlight, answered;
  char reason[64];      // why there's no trailer, for the on-screen notice (not on disk)
} Entry;
static Entry tab[TA_MAX];
static int nTab, next;
static SDL_mutex *mtx;

#define UTS_HOST "https://tv.apple.com/api/uts/v3"
#define UTS_QUERY "caller=web&sf=143441&v=76&pfm=appletv&locale=en-US&l=en&utsk=6e3013c6d6fae3c2::::::235656c069bb0efb"
static const char *const CABS[] = { "Accept: application/json", "Origin: https://tv.apple.com", NULL };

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
  if (nTab < TA_MAX) e = &tab[nTab++];
  else { e = &tab[next]; next = (next + 1) % TA_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

static void pathDisk(const char *imdb, char *dst, unsigned size) {
  char folder[512];
  dst[0] = 0;
  if (!data_path(folder, sizeof folder, "trailer")) return;
  mkdir(folder, 0755);
  snprintf(dst, size, "%s/%s-apple", folder, imdb);
}
static int readDisk(Entry *e) {
  char c[600], line[1200];
  FILE *f;
  pathDisk(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(line, sizeof line, f)) { fclose(f); return 0; }
  e->expires = atol(line);
  e->url[0] = 0;
  // The playable playlist is rebuilt from the master on disk on first use.
  // Without this the entry kept playsWhich 0 from the memset, which IS the
  // default ceiling ("Máxima" = 0): trailer_apple_url never rebuilt it and every
  // Apple trailer remembered from an earlier session never played — the
  // "trailers stop after reopening the app" (Roro, 06/12/2026).
  e->plays[0] = 0; e->playsWhich = -1;
  if (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; if (strcmp(line, "-")) snprintf(e->url, sizeof e->url, "%s", line); }
#ifdef __EMSCRIPTEN__
  e->plays[0] = 0;
  if (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; if (strcmp(line, "-")) snprintf(e->plays, sizeof e->plays, "%s", line); }
#endif
  fclose(f);
  return 1;
}
static void writeDisk(const Entry *e) {
  char c[600];
  FILE *f;
  pathDisk(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  // Third line: Samsung's media variant ("-" on the LG, which builds the reduced
  // one from the master on disk). An old cache without it is redone (see
  // trailer_apple_request).
  fprintf(f, "%ld\n%s\n%s\n", e->expires, e->url[0] ? e->url : "-", e->plays[0] && strncmp(e->plays, "file://", 7) ? e->plays : "-");
  fclose(f);
  data_mark_dirty(1);   // IDBFS (Samsung): cache re-obtivel, descarga leve
}
static int valid(const Entry *e) { return e->answered && e->expires > (long)time(NULL); }

static void pathMaster(const char *imdb, char *dst, unsigned size, const char *suffix) {
  char folder[512];
  dst[0] = 0;
  if (!data_path(folder, sizeof folder, "trailer")) return;
  snprintf(dst, size, "%s/%s-apple%s", folder, imdb, suffix);
}

// ONE VARIANT, NOT THE ABR. Measured on the C9 (20/09/2026): given the whole
// master, the uMS starts with the lowest variant (556x232) and climbs
// gradually — and each switch changes the frame size, which invalidates the
// source crop calculated in the previous videoInfo. A master reduced to one
// variant (with its audio group) plays fixed at the chosen definition from the
// first frame. Choice: the largest width that fits under the Settings ceiling,
// without Dolby Vision (dvh1/dvhe: a muted background trailer is no place to
// change the TV's mode), avc1 preferred over hvc1 at the same width (decodes on
// any LG).
static int attr(const char *line, const char *name_str, char *dst, unsigned size) {
  const char *p = line;
  size_t n = strlen(name_str);
  unsigned k = 0;
  while ((p = strstr(p, name_str)) != NULL) {
    if ((p == line || p[-1] == ',' || p[-1] == ':') && p[n] == '=') {
      p += n + 1;
      if (*p == '"') { p++; while (*p && *p != '"' && k + 1 < size) dst[k++] = *p++; }
      else while (*p && *p != ',' && *p != '\r' && *p != '\n' && k + 1 < size) dst[k++] = *p++;
      dst[k] = 0;
      return 1;
    }
    p += n;
  }
  dst[0] = 0;
  return 0;
}

// 4K, HEVC AND HDR, WITH THE H.264 SAFETY NET (Roro, 09/12, after 1.6.18's
// The Dark Knight). With the ceiling at Maximum the widest non-Dolby-Vision
// variant is tried first, as before. If its pipeline dies before the first
// frame (trailer.c asks trailer_apple_premium_failed), the same trailer is
// rebuilt on the best H.264 SDR variant and reloaded in place. The TV's
// verdict is kept in trailer/.premium ("failures successes"): two failures
// with no success ever and this TV gets H.264 straight away from then on.
static int premiumFailures = -1, premiumOk;
#define PF_MAX 16
static char premiumNot[PF_MAX][24];   // titles whose premium variant died here
static int nPremiumNot;
static void premiumRead(void) {
  char c[600];
  FILE *f;
  if (premiumFailures >= 0) return;
  premiumFailures = 0; premiumOk = 0;
  if (!data_path(c, sizeof c, "trailer/.premium-v2")) return;
  if ((f = fopen(c, "r")) != NULL) { if (fscanf(f, "%d %d", &premiumFailures, &premiumOk) < 1) premiumFailures = 0; fclose(f); }
}
static void premiumWrite(void) {
  char c[600];
  FILE *f;
  if (!data_path(c, sizeof c, "trailer/.premium-v2")) return;
  if ((f = fopen(c, "w")) != NULL) { fprintf(f, "%d %d\n", premiumFailures, premiumOk); fclose(f); }
}
static int premiumAllowed(const char *imdb) {
  int i;
  premiumRead();
  if (premiumFailures >= 2 && !premiumOk) return 0;
  for (i = 0; i < nPremiumNot; i++) if (!strcmp(premiumNot[i], imdb)) return 0;
  return 1;
}

// Drops NAME=value (quoted or not) and its comma from an EXT-X-STREAM-INF line.
static void removeAttr(char *inf, const char *name_str) {
  size_t n = strlen(name_str);
  char *p = inf;
  while ((p = strstr(p, name_str)) != NULL) {
    char *endA;
    if (!((p > inf && (p[-1] == ',' || p[-1] == ':')) && p[n] == '=')) { p += n; continue; }
    endA = p + n + 1;
    if (*endA == '"') { endA = strchr(endA + 1, '"'); endA = endA ? endA + 1 : p + strlen(p); }
    else while (*endA && *endA != ',' && *endA != '\r' && *endA != '\n') endA++;
    if (p[-1] == ',') p--;            // ",NAME=v" -> ""
    else if (*endA == ',') endA++;    // ":NAME=v," -> ":"
    memmove(p, endA, strlen(endA) + 1);
  }
}

static int buildReduced(const char *imdb, int ceiling, char *out2, unsigned size, int *premium) {
  char cm[600], cr[600], line[2048];
  char bestInf[2048] = "", bestUri[1024] = "", bestAudio[128] = "";
  int bestW = 0, bestAvc = 0, bestClass = 0;
  int triesPremium = !ceiling && premiumAllowed(imdb);
  FILE *f, *g;
  if (premium) *premium = 0;
  pathMaster(imdb, cm, sizeof cm, ".m3u8");
  pathMaster(imdb, cr, sizeof cr, "-play.m3u8");
  if (!cm[0] || !(f = fopen(cm, "r"))) return 0;
  // Passo 1: escolher a variante.
  while (fgets(line, sizeof line, f)) {
    char res[32], cod[128], aud[128], uri[1024], track[16];
    int w = 0, avc, class;
    if (strncmp(line, "#EXT-X-STREAM-INF:", 18)) continue;
    attr(line, "RESOLUTION", res, sizeof res);
    attr(line, "CODECS", cod, sizeof cod);
    attr(line, "AUDIO", aud, sizeof aud);
    attr(line, "VIDEO-RANGE", track, sizeof track);
    w = atoi(res);
    if (w <= 0) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (ceiling && w > (ceiling >= 1080 ? 1920 : ceiling >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    // H.264 SDR FIRST, AT ANY WIDTH (Roro, 09/12, 1.6.18): The Dark Knight's
    // master has a 3840px HEVC variant, which won on width, and the C4's
    // pipeline died on it before the first frame, every reload. Apple's avc1
    // variants go up to 1920, plenty for a trailer. Class: 3 avc1 SDR,
    // 2 HEVC SDR, 1 anything HDR (PQ/HLG); higher class wins, then width.
    class = (track[0] && strcmp(track, "SDR")) ? 1 : avc ? 3 : 2;
    // Premium first: width decides, any class (avc1 still wins a tie).
    if (triesPremium) class = avc ? 1 : 0;
    if (!fgets(uri, sizeof uri, f)) break;
    uri[strcspn(uri, "\r\n")] = 0;
    if (uri[0] == '#' || strncmp(uri, "http", 4)) continue;
    if (triesPremium ? (w > bestW || (w == bestW && class > bestClass))
                     : (class > bestClass || (class == bestClass && w > bestW))) {
      bestClass = class;
      bestW = w; bestAvc = avc;
      snprintf(bestInf, sizeof bestInf, "%s", line);
      snprintf(bestUri, sizeof bestUri, "%s", uri);
      snprintf(bestAudio, sizeof bestAudio, "%s", aud);
    }
  }
  if (!bestW) { fclose(f); return 0; }
  // GROUPS THE REDUCED PLAYLIST DOESN'T CARRY (Roro, 12/12, 1.6.29: The Dark
  // Knight died before the first frame on the 4K HEVC AND on the 1080p H.264
  // variant, so the codec was never it). Apple's line names SUBTITLES and
  // CLOSED-CAPTIONS groups, and the reduced master only copies the audio
  // EXT-X-MEDIA: a variant pointing at groups that don't exist is invalid HLS,
  // and the LG engine kills the pipeline over it. Content steering's
  // PATHWAY-ID / STABLE-VARIANT-ID go too (no steering manifest here).
  removeAttr(bestInf, "SUBTITLES");
  removeAttr(bestInf, "CLOSED-CAPTIONS");
  removeAttr(bestInf, "PATHWAY-ID");
  removeAttr(bestInf, "STABLE-VARIANT-ID");
  // Step 2: write the reduced one with the variant's audio group.
  g = fopen(cr, "w");
  if (!g) { fclose(f); return 0; }
  fprintf(g, "#EXTM3U\n#EXT-X-VERSION:6\n#EXT-X-INDEPENDENT-SEGMENTS\n");
  rewind(f);
  while (fgets(line, sizeof line, f)) {
    char grp[128];
    if (strncmp(line, "#EXT-X-MEDIA:", 13)) continue;
    if (!strstr(line, "TYPE=AUDIO")) continue;
    attr(line, "GROUP-ID", grp, sizeof grp);
    if (bestAudio[0] && !strcmp(grp, bestAudio)) { fputs(line, g); break; }
  }
  fputs(bestInf, g);
  fprintf(g, "%s\n", bestUri);
  fclose(g);
  // THE SILENT TWIN, "-mudo.m3u8": the same variant with no audio group, so the
  // pipeline has no audio to play at all. Every trailer opens muted, and on
  // Roro's C4 (webOS 24) neither setVolume nor audioOutput:false silenced it
  // (06/12/2026). Apple ships the audio as a separate rendition, which is what
  // makes this possible; trailer.c swaps to "-play" when the sound is turned on.
  { char cs[600], inf[2048];
    char *a;
    pathMaster(imdb, cs, sizeof cs, "-mudo.m3u8");
    snprintf(inf, sizeof inf, "%s", bestInf);
    // Drops the AUDIO="..." attribute (and the comma before it).
    if ((a = strstr(inf, ",AUDIO=")) != NULL || (a = strstr(inf, "AUDIO=")) != NULL) {
      char *endA = a + (a[0] == ',' ? 7 : 6);
      if (*endA == '"') { endA = strchr(endA + 1, '"'); endA = endA ? endA + 1 : a + strlen(a); }
      else while (*endA && *endA != ',' && *endA != '\r' && *endA != '\n') endA++;
      if (a[0] != ',' && *endA == ',') endA++;
      memmove(a, endA, strlen(endA) + 1);
    }
    // CODECS keeps only the video codec: a declared audio codec with no audio
    // rendition made some HLS engines wait for audio that never comes.
    { char cod[128];
      if (attr(inf, "CODECS", cod, sizeof cod)) {
        char so[128] = "", *t, *saved = NULL;
        for (t = strtok_r(cod, ",", &saved); t; t = strtok_r(NULL, ",", &saved))
          if (!strncmp(t, "avc1", 4) || !strncmp(t, "hvc1", 4) || !strncmp(t, "hev1", 4) ||
              !strncmp(t, "dvh", 3)) { snprintf(so, sizeof so, "%s", t); break; }
        if (so[0]) {
          char *c0 = strstr(inf, "CODECS=\"");
          char *c1 = c0 ? strchr(c0 + 8, '"') : NULL;
          if (c0 && c1) {
            char new_one[2048];
            snprintf(new_one, sizeof new_one, "%.*sCODECS=\"%s\"%s", (int)(c0 - inf), inf, so, c1 + 1);
            snprintf(inf, sizeof inf, "%s", new_one);
          }
        }
      } }
    if (cs[0] && (g = fopen(cs, "w")) != NULL) {
      fprintf(g, "#EXTM3U\n#EXT-X-VERSION:6\n#EXT-X-INDEPENDENT-SEGMENTS\n");
      fputs(inf, g);
      if (inf[0] && inf[strlen(inf) - 1] != '\n') fputc('\n', g);
      fprintf(g, "%s\n", bestUri);
      fclose(g);
    }
  }
  fclose(f);
  // The whole chosen line, so a failing variant names its codec, range and rate.
  { char inf[2048]; snprintf(inf, sizeof inf, "%s", bestInf); inf[strcspn(inf, "\r\n")] = 0;
    printf("[trailer] apple %s: variant %dpx %s%s (cap %d): %s\n", imdb, bestW, bestAvc ? "avc1" : "hvc1",
           triesPremium ? " premium" : "", ceiling, inf + 18); }
  if (premium) *premium = triesPremium && !(bestAvc && !strstr(bestInf, "VIDEO-RANGE=PQ") &&
                                           !strstr(bestInf, "VIDEO-RANGE=HLG") && bestW <= 1920);
  fflush(stdout);
  // The silent one is what plays by default (see above).
  { char cs[600]; struct stat st;
    pathMaster(imdb, cs, sizeof cs, "-mudo.m3u8");
    if (cs[0] && stat(cs, &st) == 0) snprintf(out2, size, "file://%s", cs);
    else snprintf(out2, size, "file://%s", cr); }
  return 1;
}

#ifdef __EMSCRIPTEN__
// SAMSUNG: NEVER THE MASTER IN THE <video>. Proven on the Tizen 10 emulator
// (winpc, 22/09/2026, muse-server klog): given Apple's master (93 to 165
// #EXT-X-STREAM-INF, three CDN "pathways", content steering), Samsung's HLS
// engine (STREAMING_ENGINE, inside muse-server — the SYSTEM's media server, not
// the app's) sometimes builds the wrong variant table ("total streams are = 4"
// for the same master that another time gave 7) and, on the first ABR switch
// ("Bitrate Change: 0 -> 3"), asks for variant 3 with a garbage-memory URL
// (".../MZPlayLocal.woa/hls/%A5%DE%96..."). From then on it repeats the request
// every 10 ms forever; the closing of the element gets stuck on it and
// muse-server complains "[DEADLOCK] player ... does not return value within
// (90) second" and restarts itself. Meanwhile NO <video> plays: it is the
// owner's "played a trailer and then none plays anymore", and the total silence
// of log 1646 (neither error nor playing).
//
// The remedy is the same as the LG's reduced one, by another path: the MEDIA
// playlist of a single variant (video only, avc1, at the ceiling's width).
// Without a master there is no table, no ABR switch, no corrupted URL. Measured
// on the same emulator, four titles in a row creating and destroying the
// element: `playing` at 1,1 to 3,2 s, at the chosen definition from the first
// frame (the master took 10,5 s and started at 556x232). The price: no audio —
// Apple delivers the audio in a separate playlist, and an <audio> next to the
// <video> froze the video on the emulator (two players at once). In the
// background the trailer is muted, and full screen too (owner, 22/09/2026:
// "trailer fica mudo" — nothing switches to YouTube because of sound; see
// trailer_source.h).
//
// Choice: same as buildReduced (largest width that fits under the ceiling,
// without Dolby Vision), but avc1 MANDATORY when it exists: it decodes on any
// Samsung and it is what the emulator proved. hvc1 only when the title has no
// avc1. The master's URIs are absolute; a relative one is discarded (resolving
// it against the master would be redoing precisely what Samsung's engine gets
// wrong).
static int variantMedia(const char *master, int ceiling, char *dst, unsigned size) {
  const char *p = master;
  char bestUri[1024] = "";
  int bestW = 0, bestAvc = 0;
  if (!master) return 0;
  while ((p = strstr(p, "#EXT-X-STREAM-INF:")) != NULL) {
    char line[2048], res[32], cod[128], uri[1024];
    const char *endLine = strchr(p, '\n'), *u, *endU;
    size_t n;
    int w, avc;
    if (!endLine) break;
    n = (size_t)(endLine - p);
    if (n >= sizeof line) n = sizeof line - 1;
    memcpy(line, p, n); line[n] = 0;
    u = endLine + 1;
    endU = strchr(u, '\n');
    n = endU ? (size_t)(endU - u) : strlen(u);
    if (n >= sizeof uri) n = sizeof uri - 1;
    memcpy(uri, u, n); uri[n] = 0;
    uri[strcspn(uri, "\r")] = 0;
    p = endLine;
    attr(line, "RESOLUTION", res, sizeof res);
    attr(line, "CODECS", cod, sizeof cod);
    w = atoi(res);
    if (w <= 0 || strncmp(uri, "http", 4)) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (ceiling && w > (ceiling >= 1080 ? 1920 : ceiling >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    if ((avc && !bestAvc) || (avc == bestAvc && w > bestW)) {
      bestW = w; bestAvc = avc;
      snprintf(bestUri, sizeof bestUri, "%s", uri);
    }
  }
  if (!bestW) return 0;
  snprintf(dst, size, "%s", bestUri);
  printf("[trailer] apple: media variant %dpx %s (cap %d), no master\n", bestW, bestAvc ? "avc1" : "hvc1", ceiling);
  fflush(stdout);
  return 1;
}
#endif

// NORMALIZATION same as tvOS's: lowercase, no accents (only the two-byte Latin
// block, which is what a movie title has), "&" becomes " and ", everything that
// is not a letter or digit becomes a space, spaces collapsed. Articles STAY:
// "The Batman" and "Batman" are different movies.
static void normalize(const char *s, char *dst, unsigned size) {
  static const char *const accent = "ÀÁÂÃÄÅàáâãäåÈÉÊËèéêëÌÍÎÏìíîïÒÓÔÕÖØòóôõöøÙÚÛÜùúûüÝýÿÑñÇç";
  static const char *const base  = "AAAAAAaaaaaaEEEEeeeeIIIIiiiiOOOOOOooooooUUUUuuuuYyyNnCc";
  unsigned k = 0;
  int space = 1;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && k + 2 < size) {
    int c = -1;
    if (*p == '&') { c = ' '; /* " and " abaixo */
      if (!space && k + 1 < size) dst[k++] = ' ';
      if (k + 4 < size) { memcpy(dst + k, "and ", 4); k += 4; }
      space = 1; p++; continue; }
    if (*p < 0x80) { c = *p++; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) {
      const char *q = accent; int i = 0; c = ' ';
      while (*q) { if ((unsigned char)q[0] == p[0] && (unsigned char)q[1] == p[1]) { c = base[i]; break; } q += 2; i++; }
      p += 2;
    } else { c = ' '; while ((*p & 0xC0) == 0x80 || *p >= 0xC0) { p++; if (!*p) break; if ((*p & 0xC0) != 0x80) break; } }
    if (isalnum(c)) { dst[k++] = (char)tolower(c); space = 0; }
    else if (!space) { dst[k++] = ' '; space = 1; }
  }
  while (k && dst[k - 1] == ' ') k--;
  dst[k] = 0;
}

static int yearOf(const char *meta) {
  const char *p = meta;
  while (p && *p) {
    if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3]) &&
        !isdigit((unsigned char)p[4])) { int a = atoi(p); if (a > 1880 && a < 2100) return a; }
    p++;
  }
  return 0;
}

static void urlEncode(const char *s, char *dst, unsigned size) {
  static const char hex[] = "0123456789ABCDEF";
  unsigned k = 0;
  for (; *s && k + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  dst[k] = 0;
}

static int yearCurrent(void) {
  time_t t = time(NULL);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  return tmv.tm_year + 1900;
}

static int yearOfEra(double ms) {
  time_t t = (time_t)(ms / 1000.0);
  struct tm tmv;
  if (ms <= 0) return 0;
  gmtime_r(&t, &tmv);
  return tmv.tm_year + 1900;
}

// THE KEY AT THE TOP LEVEL of the object, and not the first occurrence: a
// search item carries genres[0].type="Genre" and genres[0].id BEFORE its own
// type/id, and js_text (which finds the first) returned the genre. Walks the
// object skipping each nested value whole. Returns the pointer to the key (for
// js_text/js_num to read from there) or NULL.
static const char *keyTop(const char *obj, const char *end_pos, const char *key2) {
  const char *p = obj;
  size_t n = strlen(key2);
  if (!p || *p != '{') return NULL;
  p++;
  while (p < end_pos && *p) {
    const char *k;
    while (p < end_pos && (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    if (p >= end_pos || *p == '}') return NULL;
    if (*p != '"') return NULL;
    k = p + 1;
    p = k;
    while (p < end_pos && *p && *p != '"') { if (*p == '\\' && p + 1 < end_pos && p[1]) p++; p++; }
    if (p >= end_pos) return NULL;
    if ((size_t)(p - k) == n && !strncmp(k, key2, n)) return k - 1;
    p++;
    while (p < end_pos && (*p == ' ' || *p == ':')) p++;
    if (*p == '{' || *p == '[') p = js_end(p);
    else if (*p == '"') { p++; while (p < end_pos && *p && *p != '"') { if (*p == '\\' && p + 1 < end_pos && p[1]) p++; p++; } if (p < end_pos) p++; }
    else while (p < end_pos && *p && *p != ',' && *p != '}') p++;
  }
  return NULL;
}

// THE ART THAT THE SAME SEARCH ALREADY BRINGS (23/09/2026). Each search item
// comes with images.shelfImageBackground: the title's key art, 3840x2160,
// WITHOUT the name written on it (checked on Dune: Part Two — two figures
// against the sunset, no lettering), served by mzstatic at any size through the
// "{w}x{h}.{f}" template. MEASURED on the C9: 1920x1080.jpg = 300 KB in
// 0,25-0,29 s with a new connection (mzstatic is at 30 ms; TMDB at 150). It is
// the "Apple TV" source of the hero: no extra request when the trailer has
// already looked up the title.
static void artOfItem(const char *it, const char *ie, char *art_img, unsigned size) {
  const char *b = strstr(it, "\"shelfImageBackground\"");
  if (!art_img || !size) return;
  art_img[0] = 0;
  if (!b || b > ie) return;
  if (!js_text(b, ie, "url", art_img, size) || !strstr(art_img, "{w}x{h}") ||
      strncmp(art_img, "https://", 8)) art_img[0] = 0;
}

// Search: a single id with the right type, same normalized title and year +-1.
// Two distinct candidates = none (a same-year remake is the case where guessing
// goes wrong). No network: `corpo` is the /search response.
// How many matching titles the last search on THIS thread found (0, 1 or 2+).
static __thread int searchFound;
static int chooseInSearch(const char *body_text, const char *title_text, int year, int series2,
                           char *id, unsigned size, char *art_img, unsigned sizeArt) {
  char norm[256], found[80] = "", artFound[600] = "";
  const char *end_pos, *shelves, *sh;
  int n = 0;
  if (art_img && sizeArt) art_img[0] = 0;
  normalize(title_text, norm, sizeof norm);
  if (!norm[0] || !body_text) return 0;
  end_pos = body_text + strlen(body_text);
  shelves = js_array(body_text, end_pos, "shelves");
  for (sh = shelves; sh; sh = js_next(js_end(sh))) {
    const char *she = js_end(sh), *it;
    for (it = js_array(sh, she, "items"); it; it = js_next(js_end(it))) {
      const char *ie = js_end(it);
      char kind[16] = "", iid[80], ttl[256], tn[256];
      const char *kt = keyTop(it, ie, "type"), *ki = keyTop(it, ie, "id"),
                 *kn = keyTop(it, ie, "title"), *kd = keyTop(it, ie, "releaseDate");
      int a;
      if (kt) js_text(kt, ie, "type", kind, sizeof kind);
      if (strcmp(kind, series2 ? "Show" : "Movie")) continue;
      if (!ki || !kn || !js_text(ki, ie, "id", iid, sizeof iid) || !js_text(kn, ie, "title", ttl, sizeof ttl)) continue;
      normalize(ttl, tn, sizeof tn);
      if (strcmp(tn, norm)) continue;
      a = kd ? yearOfEra(js_num(kd, ie, "releaseDate", 0)) : 0;
      // An upcoming movie can be listed with no release date yet (Spider-Man:
      // Beyond the Spider-Verse, 12/2026): accepted only when the catalog's
      // year is this year or later; two matches still count as none.
      if (!a ? year < yearCurrent() : abs(a - year) > 1) continue;
      if (found[0] && strcmp(found, iid)) { n = 2; break; }
      if (!found[0]) {
        snprintf(found, sizeof found, "%s", iid); n = 1;
        artOfItem(it, ie, artFound, sizeof artFound);
      }
    }
    if (n > 1) break;
  }
  searchFound = n;
  if (n != 1) return 0;
  snprintf(id, size, "%s", found);
  if (art_img && sizeArt) snprintf(art_img, sizeArt, "%s", artFound);
  return 1;
}

static int fetchId(const char *title_text, int year, int series2, char *id, unsigned size,
                    char *art_img, unsigned sizeArt) {
  char norm[256], enc[768], url[1100];
  char *body_text;
  int r;
  normalize(title_text, norm, sizeof norm);
  if (!norm[0]) return 0;
  urlEncode(title_text, enc, sizeof enc);
  snprintf(url, sizeof url, UTS_HOST "/search?" UTS_QUERY "&searchTerm=%s", enc);
  body_text = net_download_with(url, 12, CABS);
  if (!body_text) return -1;
  // A refusal can come back as a 200 with no results (throttling). Only a
  // body that has the search's own shape may count as "no trailer": anything
  // else is "no answer", which is not remembered.
  if (!strstr(body_text, "\"shelves\"")) { free(body_text); return -1; }
  r = chooseInSearch(body_text, title_text, year, series2, id, size, art_img, sizeArt);
  free(body_text);
  return r;
}

// ART BY IMDb, filled in by the trailer search (at no cost) or by
// trailer_apple_art (one search, without the movie page or the HLS master).
#define TA_ART_MAX 64
typedef struct { char imdb[16]; char model[600]; int known; } ArtApple;
static ArtApple tabArt[TA_ART_MAX];
static int nextArt;
// Its OWN static lock: trailer_apple_art runs on tex_cache's network threads,
// which can arrive before any trailer_apple_request — and lock()'s SDL_mutex is
// born lazily, with no protection against two threads.
static pthread_mutex_t artLock = PTHREAD_MUTEX_INITIALIZER;
static void storeArt(const char *imdb, const char *model) {
  int i;
  ArtApple *a = NULL;
  for (i = 0; i < TA_ART_MAX; i++) if (tabArt[i].known && !strcmp(tabArt[i].imdb, imdb)) { a = &tabArt[i]; break; }
  if (!a) { a = &tabArt[nextArt]; nextArt = (nextArt + 1) % TA_ART_MAX; }
  snprintf(a->imdb, sizeof a->imdb, "%s", imdb);
  snprintf(a->model, sizeof a->model, "%s", model ? model : "");
  a->known = 1;
}

int trailer_apple_art(const char *imdb, const char *title_text, int year, int series2,
                      char *model, size_t n) {
  char id[80], art_img[600] = "";
  int i, r;
  if (!imdb || !imdb[0] || !title_text || !title_text[0] || year <= 0 || !model || !n) return 0;
  pthread_mutex_lock(&artLock);
  for (i = 0; i < TA_ART_MAX; i++)
    if (tabArt[i].known && !strcmp(tabArt[i].imdb, imdb)) {
      snprintf(model, n, "%s", tabArt[i].model);
      pthread_mutex_unlock(&artLock);
      return model[0] ? 1 : 0;
    }
  pthread_mutex_unlock(&artLock);
  r = fetchId(title_text, year, series2, id, sizeof id, art_img, sizeof art_img);
  // Without a type tag the catalog gets it wrong (see buscar): try the other.
  if (r == 0) r = fetchId(title_text, year, !series2, id, sizeof id, art_img, sizeof art_img);
  if (r < 0) return -1;
  pthread_mutex_lock(&artLock);
  storeArt(imdb, r > 0 ? art_img : "");
  pthread_mutex_unlock(&artLock);
  snprintf(model, n, "%s", r > 0 ? art_img : "");
  return model[0] ? 1 : 0;
}

// backgroundVideo first (it is the loop that Apple itself plays behind the title
// and brings the 4K more often), movieClips after. canvas.shelves NOT: it is
// "more like this", the trailer of ANOTHER movie.
static int hlsOf(const char *id, int series2, char *url, unsigned size) {
  char u[1100];
  char *body_text;
  const char *end_pos, *data, *content, *bg, *assets, *pl;
  int ok = 0;
  snprintf(u, sizeof u, UTS_HOST "/%s/%s?" UTS_QUERY, series2 ? "shows" : "movies", id);
  body_text = net_download_with(u, 12, CABS);
  if (!body_text) return -1;
  if (!strstr(body_text, "\"data\"")) { free(body_text); return -1; }
  end_pos = body_text + strlen(body_text);
  data = strstr(body_text, "\"data\"");
  content = data ? strstr(data, "\"content\"") : NULL;
  bg = content ? strstr(content, "\"backgroundVideo\"") : NULL;
  assets = bg ? strstr(bg, "\"assets\"") : NULL;
  if (assets && js_text(assets, end_pos, "hlsUrl", url, size) && url[0]) ok = 1;
  if (!ok) {
    pl = data ? strstr(data, "\"playables\"") : NULL;
    if (pl) { const char *mc = strstr(pl, "\"movieClips\"");
      if (mc && js_text(mc, end_pos, "hlsUrl", url, size) && url[0]) ok = 1; }
  }
  free(body_text);
  return ok;
}

typedef struct { char imdb[16], title_text[200], meta[96]; int series2; } Request;

// THE YEAR FROM TMDB when the catalog has none (Roro's photo on Werwulf,
// 09/12: "Apple: no year in catalog"). Upcoming titles often come without a
// year in the addon's meta; the Apple search needs one to tell remakes apart.
// Uses the app's TMDB key directly (like the art fallback), not the setting.
static int yearTmdb(const char *id, int series2) {
  const char *ch = desc_key_tmdb_fallback();
  char url[400], data[16] = "";
  char *body_text;
  if (!ch || !ch[0] || !id) return 0;
  if (!strncmp(id, "tmdb:", 5))
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld?api_key=%s",
             series2 ? "tv" : "movie", atol(id + 5), ch);
  else if (!strncmp(id, "tt", 2))
    snprintf(url, sizeof url, "https://api.themoviedb.org/3/find/%s?api_key=%s&external_source=imdb_id", id, ch);
  else return 0;
  body_text = net_download(url, 12);
  if (!body_text) return 0;
  if (!js_text(body_text, NULL, "release_date", data, sizeof data) || !data[0])
    js_text(body_text, NULL, "first_air_date", data, sizeof data);
  free(body_text);
  return yearOf(data);
}

static void *fetch(void *arg) {
  Request *p = arg;
  char id[80], url[1024] = "";
  int year = yearOf(p->meta), r = 0, noReply = 0, found = 0, hasPage = 0;
  Entry *e;
  if (!year) {
    year = yearTmdb(p->imdb, p->series2);
    printf("[trailer] apple %s: catalog year missing, TMDB says %d\n", p->imdb, year);
  }
  if (year) {
    int series2 = p->series2;
    char art_img[600] = "";
    r = fetchId(p->title_text, year, series2, id, sizeof id, art_img, sizeof art_img);
    // The catalog does not always tag the type ("continue watching" item
    // without `tipo`, collection): without matching as requested, it tries the
    // other type. A movie and a series with the same name and year is a rare
    // case; not finding the trailer of an Apple series for lack of a tag was the
    // common case.
    found = searchFound;
    if (r == 0) { series2 = !series2; r = fetchId(p->title_text, year, series2, id, sizeof id, art_img, sizeof art_img);
                  if (searchFound > found) found = searchFound; }
    if (r >= 0) { pthread_mutex_lock(&artLock); storeArt(p->imdb, r > 0 ? art_img : ""); pthread_mutex_unlock(&artLock); }
    if (r < 0) noReply = 1;
    else if (r == 1) { hasPage = 1; r = hlsOf(id, series2, url, sizeof url); if (r < 0) noReply = 1; }
  }
#ifdef __EMSCRIPTEN__
  char media[600] = "";
  if (url[0]) {
    // Samsung: the master is only READ here, never handed to the <video> (see
    // variantMedia). Without a usable variant Apple counts as "no trailer" and
    // the caller falls to YouTube.
    char *m = net_download_with(url, 12, NULL);
    if (!m) noReply = 1;
    else if (!variantMedia(m, settings_trailer_quality(), media, sizeof media)) url[0] = 0;
    free(m);
  }
#else
  if (url[0]) {
    // The master goes to disk: it is what the reduced one of a variant comes from.
    // (On Samsung the master does not go to the <video>: see variantMedia.)
    char cm[600];
    char *m = net_download_with(url, 12, CABS);
    pathMaster(p->imdb, cm, sizeof cm, ".m3u8");
    if (m && cm[0] && strstr(m, "#EXT-X-STREAM-INF")) {
      FILE *g = fopen(cm, "w"); if (g) { fputs(m, g); fclose(g); }
    } else noReply = 1;   // no master on disk = nothing to play; ask again later
    free(m);
  }
#endif
  printf("[trailer] apple %s (%s %d): %s\n", p->imdb, p->title_text, year,
         noReply ? "no reply" : url[0] ? "HLS" : !year ? "no year" : "no trailer");
  fflush(stdout);
  lock();
  e = reserve(p->imdb);
  e->emFlight = 0; e->answered = 1;
  snprintf(e->url, sizeof e->url, "%s", url);
  e->plays[0] = 0; e->playsWhich = -1;
  snprintf(e->reason, sizeof e->reason, "%s",
           noReply ? "no answer" : url[0] ? "found" : !year ? "no year in catalog" :
           hasPage ? "listed, but no trailer video" :
           found > 1 ? "several titles match" : "not in Apple TV search");
#ifdef __EMSCRIPTEN__
  // The variant is valid for the ceiling at the time of the search. Changing the
  // ceiling in Settings only takes effect on the next search (a hit lasts 1 h):
  // keeping the whole master per title to redo the choice would cost ~80 KB x
  // TA_MAX of heap on the TV.
  if (url[0]) { snprintf(e->plays, sizeof e->plays, "%s", media); e->playsWhich = settings_trailer_quality(); }
#endif
  // Found: a week (Apple's HLS address does not change for a title; the lookup
  // is three requests, and doing them hourly for every poster is what got the
  // app throttled). Not found: three days. No answer: not kept, and new
  // lookups wait a minute (coolUntil) instead of hammering a refusing server.
  // An upcoming title gets its trailer any day now: "not found" lasts one day.
  e->expires = noReply ? 0 : (long)time(NULL) + (url[0] ? 7 * 86400 : !year ? 3600 : year >= yearCurrent() ? 86400 : 3 * 86400);
  if (!noReply) writeDisk(e);
  else { coolUntil = time(NULL) + 60; snprintf(lastCrash, sizeof lastCrash, "%s", e->reason); }
  unlock();
  free(p);
  return NULL;
}

// ONE-TIME CLEANUP (1.5.44): earlier builds remembered a refused lookup as "no
// trailer" for 12 h (Apple) or a day (IMDb). After a burst of poster trailers
// that left whole sessions without trailers ("trailer not found" on every
// title). The trailer folder is only a cache, so it is emptied once.
void trailer_cache_clear_one_turn(void) {
  static int made_it;
  char folder[512], brand[600];
  struct stat st;
  if (made_it) return;
  made_it = 1;
  if (!data_path(folder, sizeof folder, "trailer")) return;
  // v3 (1.6.5, Roro 09/12): "Apple: none (saved answer)" on an upcoming movie
  // whose trailer came out after the answer was saved. Emptied once more.
  // v4 (1.6.7): "no year in catalog" answers were kept 3 days; the year now
  // comes from TMDB, so they are asked again.
  snprintf(brand, sizeof brand, "%s/.limpo-v4", folder);
  if (stat(brand, &st) == 0) return;
  { DIR *d = opendir(folder);
    int n = 0;
    if (d) {
      struct dirent *of;
      while ((of = readdir(d)) != NULL) {
        char c[1100];
        if (of->d_name[0] == '.') continue;
        snprintf(c, sizeof c, "%s/%s", folder, of->d_name);
        if (remove(c) == 0) n++;
      }
      closedir(d);
    }
    printf("[trailer] old cache cleared: %d file(s)\n", n);
    fflush(stdout); }
  mkdir(folder, 0755);
  { FILE *f = fopen(brand, "w"); if (f) { fputs("4\n", f); fclose(f); } }
}

#ifndef __EMSCRIPTEN__
// A FRESH MASTER BEFORE IT IS USED (Roro, 12/12: The Dark Knight's trailer
// died before the first frame on every variant, while the lookup answer and
// its master on disk were up to a week old). The HLS address of a title is
// stable, but the variant URLs inside Apple's master are not guaranteed to
// be: an expired one is a 403 for the TV's player, and the pipeline dies with
// no reason given. A master older than 3 hours is fetched again (one request)
// and the reduced playlists rebuilt from it. The first variant's own playlist
// is fetched too and logged (status, key, map), so the next log says whether
// Apple refuses it.
typedef struct { char imdb[24]; char url[1024]; } Refresh;
static void *refreshMaster(void *arg) {
  Refresh *r = arg;
  char cm[600], tmp[620];
  char *m = net_download_with(r->url, 12, CABS);
  int ok = 0;
  pathMaster(r->imdb, cm, sizeof cm, ".m3u8");
  if (m && cm[0] && strstr(m, "#EXT-X-STREAM-INF")) {
    FILE *g;
    snprintf(tmp, sizeof tmp, "%s.new", cm);
    if ((g = fopen(tmp, "w")) != NULL) { fputs(m, g); fclose(g); ok = rename(tmp, cm) == 0; }
  }
  printf("[trailer] apple %s: master refreshed: %s\n", r->imdb, ok ? "ok" : m ? "unusable answer" : "no answer");
  if (m) {
    // Diagnostic: the first variant's media playlist, as the TV would ask it.
    const char *v = strstr(m, "#EXT-X-STREAM-INF");
    const char *u = v ? strchr(v, '\n') : NULL;
    if (u) {
      char vu[1024];
      int st = 0;
      char *mp;
      size_t k = strcspn(u + 1, "\r\n");
      snprintf(vu, sizeof vu, "%.*s", (int)(k < sizeof vu ? k : sizeof vu - 1), u + 1);
      if (!strncmp(vu, "http", 4)) {
        mp = net_download_st(vu, 12, NULL, &st);
        printf("[trailer] apple %s: variant playlist -> HTTP %d, %s%s%s\n", r->imdb, st,
               mp && strstr(mp, "#EXTINF") ? "segments" : "no segments",
               mp && strstr(mp, "#EXT-X-KEY") ? ", EXT-X-KEY" : "",
               mp && strstr(mp, "#EXT-X-MAP") ? ", EXT-X-MAP (fMP4)" : "");
        free(mp);
      }
    }
  }
  fflush(stdout);
  free(m);
  lock();
  { Entry *e = find(r->imdb);
    if (e) { e->refreshing = 0; if (ok) e->playsWhich = -1; } }
  unlock();
  free(r);
  return NULL;
}
static void refreshIfOld(Entry *e) {
  char cm[600];
  struct stat st;
  Refresh *r;
  pthread_t f;
  if (e->refreshing || !e->url[0]) return;
  pathMaster(e->imdb, cm, sizeof cm, ".m3u8");
  if (!cm[0] || stat(cm, &st) != 0 || time(NULL) - st.st_mtime < 3 * 3600) return;
  if (!(r = calloc(1, sizeof *r))) return;
  snprintf(r->imdb, sizeof r->imdb, "%s", e->imdb);
  snprintf(r->url, sizeof r->url, "%s", e->url);
  e->refreshing = 1;
  if (pthread_create(&f, NULL, refreshMaster, r) == 0) pthread_detach(f);
  else { e->refreshing = 0; free(r); }
}
#endif

void trailer_apple_request(const char *imdb, const char *title_text, const char *meta, int series2) {
  trailer_cache_clear_one_turn();
  Entry *e;
  Request *p;
  pthread_t f;
  if (!imdb || !imdb[0] || !title_text || !title_text[0]) return;
  lock();
  e = reserve(imdb);
  if (!e->answered && !e->emFlight && readDisk(e)) {
    // The disk answer is only valid with the master alongside: without it there is
    // no reduced one, and the whole master (ABR) will not do — the frame changes
    // size midway and the crop comes out wrong.
    char cm[600];
    struct stat st;
    pathMaster(imdb, cm, sizeof cm, ".m3u8");
#ifdef __EMSCRIPTEN__
    // A cache from before this version keeps only the master: without a media
    // variant it is no use (the master no longer goes to the <video>), so it
    // searches again.
    (void)st; (void)cm; e->answered = !e->url[0] || e->plays[0];
#else
    e->answered = !e->url[0] || (cm[0] && stat(cm, &st) == 0);
#endif
  }
#ifndef __EMSCRIPTEN__
  if (!e->emFlight && valid(e)) refreshIfOld(e);
#endif
  if (e->emFlight || valid(e)) { unlock(); return; }
  // COOLING DOWN after a lookup got no answer: say "no trailer for now" without
  // asking (not saved, expira 0), so the screen moves on and the next request
  // for this title after the pause asks again.
  if (time(NULL) < coolUntil) { e->answered = 1; e->expires = 0; e->url[0] = 0; snprintf(e->reason, sizeof e->reason, "paused, last: %s", lastCrash[0] ? lastCrash : "?"); unlock(); return; }
  e->emFlight = 1; e->answered = 0;
  unlock();
  p = calloc(1, sizeof *p);
  if (!p) return;
  snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
  snprintf(p->title_text, sizeof p->title_text, "%s", title_text);
  snprintf(p->meta, sizeof p->meta, "%s", meta ? meta : "");
  p->series2 = series2;
  if (pthread_create(&f, NULL, fetch, p) == 0) pthread_detach(f);
  else { free(p); lock(); e->emFlight = 0; unlock(); }
}

#ifndef __EMSCRIPTEN__
// The imdb id from a reduced playlist's path: ".../trailer/<id>-apple-play.m3u8".
static int idOfPath(const char *url, char *id, size_t n) {
  const char *b = url ? strrchr(url, '/') : NULL, *end_pos;
  if (!b || !(end_pos = strstr(b, "-apple-")) || (size_t)(end_pos - b - 1) >= n) return 0;
  snprintf(id, n, "%.*s", (int)(end_pos - b - 1), b + 1);
  return id[0] != 0;
}
int trailer_apple_premium_failed(const char *url) {
  char id[24];
  Entry *e;
  int r = 0;
  if (!idOfPath(url, id, sizeof id)) return 0;
  lock();
  e = find(id);
  if (e && e->premium) {
    premiumRead();
    premiumFailures++;
    premiumWrite();
    if (nPremiumNot < PF_MAX) snprintf(premiumNot[nPremiumNot++], sizeof premiumNot[0], "%s", id);
    e->playsWhich = settings_trailer_quality();
    r = buildReduced(id, e->playsWhich, e->plays, sizeof e->plays, &e->premium);
    e->swappedH264 = r;
    if (!r) e->plays[0] = 0;
    printf("[trailer] apple %s: premium variant died on this TV (failures %d, successes %d): %s\n",
           id, premiumFailures, premiumOk, r ? "H.264 instead" : "no other");
    fflush(stdout);
  }
  unlock();
  return r;
}
// The H.264 stand-in died too: the premium variant wasn't the culprit, so its
// failure is taken back off the TV's record.
void trailer_apple_h264_failed(const char *url) {
  char id[24];
  Entry *e;
  if (!idOfPath(url, id, sizeof id)) return;
  lock();
  e = find(id);
  if (e && e->swappedH264) {
    e->swappedH264 = 0;
    premiumRead();
    if (premiumFailures > 0) { premiumFailures--; premiumWrite(); }
    if (nPremiumNot > 0 && !strcmp(premiumNot[nPremiumNot - 1], id)) nPremiumNot--;
    printf("[trailer] apple %s: H.264 died too, the failure wasn't the premium variant\n", id);
    fflush(stdout);
  }
  unlock();
}
void trailer_apple_premium_played(const char *url) {
  char id[24];
  Entry *e;
  if (!idOfPath(url, id, sizeof id)) return;
  lock();
  e = find(id);
  if (e && e->premium) {
    premiumRead();
    if (!premiumOk) { premiumOk = 1; premiumWrite(); }
  }
  unlock();
}
#endif

const char *trailer_apple_url(const char *imdb) {
  // A COPY, not a pointer into the table: a lookup thread can recycle the slot
  // (reservar) between this return and the caller's use. Main thread only.
  static char copy[2][600];
  static int turn;
  Entry *e;
  const char *r = NULL;
  if (!imdb || !imdb[0]) return NULL;
  lock();
  e = find(imdb);
  if (e && valid(e) && e->url[0]) {
#ifdef __EMSCRIPTEN__
    r = e->plays[0] ? e->plays : NULL;
#else
    int ceiling = settings_trailer_quality();
    if (e->playsWhich != ceiling) {
      e->playsWhich = ceiling;
      if (!buildReduced(imdb, ceiling, e->plays, sizeof e->plays, &e->premium)) e->plays[0] = 0;
    }
    // Without a reduced one, without Apple: the caller falls to IMDb.
    r = e->plays[0] ? e->plays : NULL;
#endif
  }
  if (r) { turn ^= 1; snprintf(copy[turn], sizeof copy[turn], "%s", r); r = copy[turn]; }
  unlock();
  return r;
}

const char *trailer_apple_reason(const char *imdb) {
  static char copy[64];
  Entry *e = NULL;
  int i;
  copy[0] = 0;
  if (!imdb || !imdb[0]) return copy;
  lock();
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].imdb, imdb)) { e = &tab[i]; break; }
  if (!e) snprintf(copy, sizeof copy, "not asked");
  else if (!e->answered) snprintf(copy, sizeof copy, "asking");
  else if (e->reason[0]) snprintf(copy, sizeof copy, "%s", e->reason);
  else snprintf(copy, sizeof copy, "%s", e->url[0] ? "found" : "none (saved answer)");
  unlock();
  return copy;
}

int trailer_apple_answered(const char *imdb) {
  Entry *e;
  int r;
  if (!imdb || !imdb[0]) return 1;
  lock();
  e = find(imdb);
  r = !e || e->answered;
  unlock();
  return r;
}
