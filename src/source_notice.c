// See source_notice.h.
#include "source_notice.h"
#include "net.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Torrentio's, all nine asked for and watched on 2026-12-25. They come as
// "/videos/failed_opening_v3.mp4": the version at the end is not part of the name.
static const struct { const char *name; int kind; } NOTICES[] = {
  { "failed_opening", NOTICE_FAILED },          // "Failed opening torrent due to low seeds"
  { "download_failed", NOTICE_FAILED },         // "Torrent download failed. Trying to start download again"
  { "failed_unexpected", NOTICE_FAILED },       // "An unexpected error occurred, please try again later"
  { "downloading", NOTICE_LOADING },            // "Torrent is being downloaded to debrid" (Debridio's too)
  { "failed_infringement", NOTICE_GONE },       // "File was removed from debrid service due to copyright"
  { "failed_rar", NOTICE_GONE },                // "Debrid failed to split torrent into single videos"
  { "failed_access", NOTICE_ACCOUNT },          // "Please check if you have a valid debrid subscription"
  { "blocked_access", NOTICE_ACCOUNT },         // "Access to debrid API is blocked"
  { "limits_exceeded", NOTICE_ACCOUNT },        // "Some usage limit exceeded"
};

// "https://x/videos/Failed-Opening_v3.mp4?k=1" -> "failed_opening". 0 when it is no video file.
static int nameOf(const char *u, char *dst, size_t size) {
  size_t whole = strcspn(u, "?#"), from = whole, n, i, v;
  while (from > 0 && u[from - 1] != '/') from--;
  n = whole - from;
  if (n < 5 || strncasecmp(u + whole - 4, ".mp4", 4) || n - 4 >= size) return 0;
  n -= 4;
  for (i = 0; i < n; i++) dst[i] = u[from + i] == '-' ? '_' : (char)tolower((unsigned char)u[from + i]);
  dst[n] = 0;
  for (v = n; v > 0 && isdigit((unsigned char)dst[v - 1]); v--) {}
  if (v < n && v > 2 && dst[v - 1] == 'v' && dst[v - 2] == '_') dst[v - 2] = 0;
  return 1;
}

int source_notice(const char *u) {
  char name[48];
  size_t i;
  if (!u) return NOTICE_NONE;
  if (nameOf(u, name, sizeof name)) {
    for (i = 0; i < sizeof NOTICES / sizeof *NOTICES; i++) if (!strcmp(name, NOTICES[i].name)) return NOTICES[i].kind;
    // A new one of theirs.
    if (!strncmp(name, "failed_", 7) && strstr(u, "/videos/failed_")) return NOTICE_FAILED;
  }
  // AIOStreams' slate.mp4 and slate.m3u8 ("This playback link couldn't be verified") and
  // Debridio's numbered ones: measured on the device.
  return strstr(u, "/slate") || strstr(u, "slate.mp4") || strstr(u, "slate.m3u8") ||
         strstr(u, "static.debridio.com") ? NOTICE_OTHER : NOTICE_NONE;
}

int source_notice_by_size(double sec, long sizeMB) {
  // 200 Mbps: a 4K disc copy has 130 at most. A clip of 30 s passes for any file under 715 MB.
  return sec >= 1.0 && sec < NOTICE_MAX_SEC && sizeMB > 0 && sizeMB * 8.388608 > sec * 200.0;
}

void source_notice_words(int kind, const char **what, const char **hint) {
  switch (kind) {
    case NOTICE_FAILED:
      // Not "your debrid service couldn't": it may well have the file ready.
      *what = "The add-on couldn't open this source";
      *hint = "It answered with a notice instead of the video. Try it again in a minute, or use another source."; break;
    case NOTICE_LOADING:
      *what = "Your debrid service is still downloading this file";
      *hint = "It isn't ready to play yet. Try again in a few minutes, or use another source."; break;
    case NOTICE_GONE:
      *what = "Your debrid service can't play this source";
      *hint = "The file was taken down there, or is packed in a way it can't play. Another source usually works."; break;
    case NOTICE_ACCOUNT:
      *what = "Your debrid service turned this down";
      *hint = "The account may have run out or reached a limit. Its website says which."; break;
    default:
      *what = "This source played a short notice, not the video";
      *hint = "The service may still be fetching the file. Try again in a few minutes, or use another source."; break;
  }
}
const char *source_notice_skipped(int kind) {
  return kind == NOTICE_FAILED || kind == NOTICE_GONE ? "Skipped a source the add-on couldn't open"
       : kind == NOTICE_LOADING ? "Skipped a source that isn't downloaded yet"
       : "Skipped a source that only played a short notice";
}

// --- where a link leads ----------------------------------------------------------

typedef struct { unsigned turn; char link[4096]; } Look;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char asked[4096];
static int answer;
static unsigned turn;

static void *look(void *u) {
  Look *l = u;
  char end[900];
  int kind = net_url_final(l->link, 8, end, sizeof end) ? source_notice(end) : NOTICE_NONE;
  pthread_mutex_lock(&lock);
  if (l->turn == turn) answer = kind;
  pthread_mutex_unlock(&lock);
  free(l);
  return NULL;
}

int source_notice_look(const char *link) {
  int r;
  if (!link || strncmp(link, "http", 4) || strlen(link) >= sizeof asked) return NOTICE_NONE;
  pthread_mutex_lock(&lock);
  if (strcmp(asked, link)) {
    Look *l = NULL;
    pthread_t t;
    snprintf(asked, sizeof asked, "%s", link);
    turn++;
    answer = source_notice(link);
    if (!answer && (l = malloc(sizeof *l)) != NULL) {
      l->turn = turn;
      snprintf(l->link, sizeof l->link, "%s", link);
      if (pthread_create(&t, NULL, look, l)) free(l);
      else { pthread_detach(t); answer = -1; }
    }
  }
  r = answer;
  pthread_mutex_unlock(&lock);
  return r;
}

void source_notice_learn(const char *link, int kind) {
  if (!link || strlen(link) >= sizeof asked) return;
  pthread_mutex_lock(&lock);
  snprintf(asked, sizeof asked, "%s", link);
  answer = kind;
  turn++;
  pthread_mutex_unlock(&lock);
}
