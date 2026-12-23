// The rules for hiding bad sources. See source_filter.h.
#include "source_filter.h"
#include <ctype.h>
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

int source_text_cam(const char *t) {
  static const char *longs[] = {
    "HDCAM", "HD-CAM", "HQCAM", "HQ-CAM", "CAMRIP", "CAM-RIP", "HDCAMRIP",
    "TELESYNC", "TELE-SYNC", "HDTS", "HD-TS", "HQTS", "TSRIP", "HDTSRIP",
    "TELECINE", "HDTC", "HD-TC", "PREDVD", "PRE-DVD", "PREDVDRIP" };
  // A file that says where else it came from is not a recording: there TS is
  // the container and TC a group or a subtitle language.
  static const char *clean[] = { "WEB", "WEBDL", "WEBRIP", "BLURAY", "BLU-RAY",
                                 "BDRIP", "BRRIP", "REMUX", "HDTV", "DVDRIP" };
  const char *p;
  size_t i;
  if (!t || !*t) return 0;
  for (i = 0; i < sizeof longs / sizeof *longs; i++) if (word(t, longs[i], 0)) return 1;
  for (p = t; (p = word(p, "CAM", 1)) != NULL; p += 3) if (!isTheTitle(t, p)) return 1;
  for (i = 0; i < sizeof clean / sizeof *clean; i++) if (word(t, clean[i], 0)) return 0;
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

int source_filter(Stream *list, int n, SourceHidden *h) {
  int i, k = 0;
  for (i = 0; i < n; i++) {
    if (source_is_cam(&list[i])) { h->cam++; continue; }
    if (source_few_seeders(&list[i])) { h->seeds++; continue; }
    if (k != i) list[k] = list[i];
    k++;
  }
  return k;
}
