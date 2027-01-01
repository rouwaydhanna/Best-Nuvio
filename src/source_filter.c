// The rules for hiding bad sources. See source_filter.h.
#include "source_filter.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Next whole-word `w` in `t`, or NULL. `box` = upper and lower case matter.
static const char *word(const char *t, const char *w, int box) {
  size_t n = strlen(w);
  const char *p;
  for (p = t; *p; p++) {
    if (box ? strncmp(p, w, n) : strncasecmp(p, w, n)) continue;
    if (p > t && isalnum((unsigned char)p[-1])) continue;
    if (isalnum((unsigned char)p[n])) continue;
    return p;
  }
  return NULL;
}

// A year (19xx or 20xx) as a word at `p`.
static int yearAt(const char *p) {
  return (!strncmp(p, "19", 2) || !strncmp(p, "20", 2)) &&
         isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3]) &&
         !isalnum((unsigned char)p[4]);
}
static const char *afterYear(const char *t) {
  const char *p;
  for (p = t; *p; p++)
    if (yearAt(p) && (p == t || !isalnum((unsigned char)p[-1]))) return p + 4;
  return NULL;
}

// "CAM.2018.1080p...": the film called Cam, not a recording of another one.
static int isTheTitle(const char *t, const char *p) {
  const char *q = p + 3;
  while (*q && *q != '\n' && !isalnum((unsigned char)*q)) q++;
  if (!yearAt(q)) return 0;
  for (q = p; q > t && q[-1] != '\n'; q--)
    if (isalnum((unsigned char)q[-1])) return 0;
  return 1;
}

static int textHome(const char *t) {
  static const char *homes[] = { "WEB", "WEBDL", "WEBRIP", "WEBDLRIP", "BLURAY", "BLU-RAY",
                                 "BDRIP", "BRRIP", "BDREMUX", "REMUX", "UHD", "HDTV",
                                 "HDRIP", "DVDRIP", "DVD" };
  size_t i;
  for (i = 0; i < sizeof homes / sizeof *homes; i++) if (word(t, homes[i], 0)) return 1;
  return 0;
}

int source_text_cam(const char *t) {
  static const char *longs[] = {
    "HDCAM", "HD-CAM", "HQCAM", "HQ-CAM", "CAMRIP", "CAM-RIP", "HDCAMRIP",
    "TELESYNC", "TELE-SYNC", "HDTS", "HD-TS", "HQTS", "TSRIP", "HDTSRIP",
    "TELECINE", "HDTC", "HD-TC", "PREDVD", "PRE-DVD", "PREDVDRIP" };
  const char *p;
  size_t i;
  if (!t || !*t) return 0;
  for (i = 0; i < sizeof longs / sizeof *longs; i++) if (word(t, longs[i], 0)) return 1;
  for (p = t; (p = word(p, "CAM", 1)) != NULL; p += 3) if (!isTheTitle(t, p)) return 1;
  // A file that says where else it came from is not a recording: there TS is
  // the container and TC a group or a subtitle language.
  if (textHome(t)) return 0;
  if (word(t, "TS", 1) || word(t, "TC", 1)) return 1;
  // "Movie.2025.Cam.x264": in small letters only after the year, where the
  // title is over.
  p = afterYear(t);
  return p && word(p, "CAM", 0) != NULL;
}

int source_is_cam(const Stream *s) {
  return source_text_cam(s->label2) || source_text_cam(s->title_text) ||
         source_text_cam(s->description) || source_text_cam(s->file);
}

int source_few_seeders(const Stream *s) {
  return s->hasSeeders && s->seeders < SOURCE_MIN_SEEDERS;
}

int source_says_home(const Stream *s) {
  return textHome(s->label2) || textHome(s->title_text) || textHome(s->description) ||
         textHome(s->file);
}

// Letters and digits only, small: "Read Me!.mkv" is "readme". The name ends at its
// extension or at the line.
static void stem(const char *from, char *dst, size_t size) {
  const char *end = from + strcspn(from, "\n"), *p, *dot = NULL;
  size_t k = 0;
  for (p = from; p < end; p++) {
    if (*p == '/' || *p == '\\') { from = p + 1; dot = NULL; }
    else if (*p == '.') dot = p;
  }
  if (dot && dot > from && end - dot <= 5) end = dot;
  for (p = from; p < end && k + 1 < size; p++)
    if (isalnum((unsigned char)*p) || (unsigned char)*p >= 0x80) dst[k++] = (char)tolower((unsigned char)*p);
  dst[k] = 0;
}

int source_is_lure(const Stream *s) {
  static const char *lures[] = { "sample", "trailer", "teaser", "openme", "password",
    "passwords", "instructions", "howtoplay", "howtowatch", "howtoopen", "codec", "codecs",
    "rarbg", "rarbgcom" };
  char name[64], release[512];
  const char *path = strstr(s->title_text, "\ndat/video.");
  size_t i;
  // A second family, seen on films of 2025: 232 MB in dat/video.mkv.
  if (path || strstr(s->description, "\ndat/video.")) return 1;
  stem(s->file, name, sizeof name);
  if (!name[0]) return 0;
  if (!strncmp(name, "readme", 6)) return 1;
  for (i = 0; i < sizeof lures / sizeof *lures; i++) {
    if (strcmp(name, lures[i])) continue;
    // Unless that is what the film is called.
    snprintf(release, sizeof release, "%.*s", (int)strcspn(s->title_text, "\n"), s->title_text);
    return !word(release, lures[i], 0);
  }
  return 0;
}

static int trailerIn(const char *text) {
  static const char *what[] = { "trailer", "teaser" }, *before[] = { "official", "teaser", "theatrical", "final" };
  char t[512];
  const char *year, *p;
  size_t i, j;
  snprintf(t, sizeof t, "%.*s", (int)strcspn(text, "\n"), text);
  year = afterYear(t);
  for (i = 0; i < sizeof what / sizeof *what; i++)
    for (p = t; (p = word(p, what[i], 0)) != NULL; p++) {
      const char *e = p, *b;
      while (e > t && !isalnum((unsigned char)e[-1]) && e[-1] != '+' && e[-1] != '&') e--;
      if (e > t && (e[-1] == '+' || e[-1] == '&')) continue;      // comes with the film
      for (b = e; b > t && isalnum((unsigned char)b[-1]);) b--;
      for (j = 0; j < sizeof before / sizeof *before; j++)
        if ((size_t)(e - b) == strlen(before[j]) && !strncasecmp(b, before[j], (size_t)(e - b))) return 1;
      // Behind the year the film's own name is over.
      if (year && p > year) return 1;
    }
  return 0;
}
int source_is_trailer(const Stream *s) {
  return trailerIn(s->title_text) || trailerIn(s->description) || trailerIn(s->file);
}

int source_too_small(const Stream *s, int minutes) {
  double least = s->height_px >= 2160 ? 5.0 : s->height_px >= 1080 ? 2.0 : 1.5;
  return minutes > 0 && s->sizeMB > 0 && (double)s->sizeMB / minutes < least;
}

int source_cams(const Stream *list, int n, int enough) {
  int i, k = 0;
  for (i = 0; i < n && k < enough; i++) k += source_is_cam(&list[i]);
  return k;
}

void source_hash(const Stream *s, char dst[41]) {
  const char *p = s->infoHash[0] ? s->infoHash : s->url;
  dst[0] = 0;
  while (*p) {
    size_t k = strspn(p, "0123456789abcdefABCDEF"), i;
    int alone = k == 40 && !isalnum((unsigned char)p[40]);
    if (alone) {
      for (i = 0; i < 40; i++) dst[i] = (char)tolower((unsigned char)p[i]);
      dst[40] = 0;
      return;
    }
    p += k;
    while (isalnum((unsigned char)*p)) p++;      // the rest of a longer word
    while (*p && !isalnum((unsigned char)*p)) p++;
  }
}

// THE BAIT'S TORRENTS. Torrentio says the file is called readme.mkv; Comet gives the
// torrent's name as the file's ("Dune.Part.Three.2026.1080p.WEB.h264-KOGi"), and the same
// torrent passes for a real copy there. What one add-on gives away counts for all.
#define BAIT_MAX 64
typedef struct { char hash[BAIT_MAX][41]; int n; } Baits;
static int isBait(const Stream *s, const Baits *b) {
  char h[41];
  int i;
  if (source_is_lure(s)) return 1;
  if (!b->n) return 0;
  source_hash(s, h);
  for (i = 0; h[0] && i < b->n; i++) if (!strcmp(h, b->hash[i])) return 1;
  return 0;
}
static void readBaits(const Stream *list, int n, Baits *b) {
  int i;
  b->n = 0;
  for (i = 0; i < n && b->n < BAIT_MAX; i++) {
    if (!source_is_lure(&list[i])) continue;
    source_hash(&list[i], b->hash[b->n]);
    if (b->hash[b->n][0]) b->n++;
  }
}

static int homeCopies(const Stream *list, int n, int enough, const Baits *b) {
  int i, k = 0;
  for (i = 0; i < n && k < enough; i++)
    if (source_says_home(&list[i]) && !source_few_seeders(&list[i]) && !source_is_cam(&list[i]) &&
        !source_is_trailer(&list[i]) && !isBait(&list[i], b)) k++;
  return k;
}
int source_home_copies(const Stream *list, int n, int enough) {
  Baits b;
  readBaits(list, n, &b);
  return homeCopies(list, n, enough, &b);
}

// The same file from two add-ons.
static int sameFile(const Stream *a, const Stream *b) {
  char ha[41], hb[41];
  long apart = labs(a->sizeMB - b->sizeMB);
  source_hash(a, ha); source_hash(b, hb);
  if (ha[0] && hb[0]) return !strcmp(ha, hb);
  return a->file[0] && !strcasecmp(a->file, b->file) && a->sizeMB > 0 && apart * 50 <= a->sizeMB;
}

int source_filter(Stream *list, int n, const SourceRules *r, SourceHidden *h) {
  static const SourceRules nothing = { 0, 0, -1, NULL, NULL };
  Baits baits;
  int i, k = 0, onlyCinema, quiet;
  if (!r) r = &nothing;
  onlyCinema = r->film && r->onlyCinema == 1;
  readBaits(list, n, &baits);
  // What the list itself says: a pile of recordings and next to nothing else. When nobody
  // could say whether the film is out, that is the answer. When it is said to be out, what
  // does not say where it comes from is still one more recording.
  quiet = onlyCinema;
  if (r->film && !onlyCinema) {
    int cams = source_cams(list, n, n);
    quiet = cams >= SOURCE_CAM_PILE && homeCopies(list, n, cams, &baits) * 3 < cams;
    if (r->onlyCinema < 0) onlyCinema = quiet;
  }
  h->onlyCinema = onlyCinema;
  for (i = 0; i < n; i++) {
    const Stream *s = &list[i];
    if (source_is_cam(s)) { h->cam++; continue; }
    if (isBait(s, &baits) || (r->film && (source_is_trailer(s) || source_too_small(s, r->minutes))) ||
        (r->known && r->known(s, r->ctx))) { h->fake++; continue; }
    if (quiet && !source_says_home(s)) { h->early++; continue; }
    if (source_few_seeders(s)) { h->seeds++; continue; }
    if (k != i) list[k] = list[i];
    k++;
  }
  return k;
}

int source_enough(const Stream *list, int n, const SourceHidden *h) {
  int least = h->onlyCinema ? SOURCE_MIN_EARLY : SOURCE_MIN_GOOD, i, j, k = 0;
  if (n < least) return 0;
  for (i = 0; i < n && k < least; i++) {
    for (j = 0; j < i && !sameFile(&list[i], &list[j]); j++) {}
    k += j == i;
  }
  return k >= least;
}

int source_wrong_length(double sec, int minutes, int episode) {
  double whole = minutes * 60.0;
  if (sec < 1.0 || minutes <= 0) return 0;       // not known: plenty of things are short
  if (sec < 125.0 && whole > sec * 3.0) return 1;
  if (episode) return minutes >= 15 && sec < whole * 0.2;
  return minutes >= 40 && sec < whole * 0.35 && sec < 40 * 60.0;
}

int source_fake_for_good(double sec, int minutes, int episode) {
  return sec >= 125.0 && source_wrong_length(sec, minutes, episode);
}
