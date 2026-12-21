#include "trailer_source.h"
#include "settings.h"
#include <stddef.h>

// Where each source plays. IMDb: the QUESTION to their API requires a Referer of
// imdb.com (403 without it) and does not send CORS to a wgt — on Samsung it goes
// through the recommendations service (/v1/trailer/imdb, #136); the MP4 that
// comes back plays in the <video> without Referer. Without that service in the
// build, IMDb does not exist there. YouTube: there is only an embedded player
// where there is a page (Samsung); on the LG the button opens the webOS browser
// (extras_trailer_open), which is not a trailer "in the app".
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
static int imdbTizen = -1;   // -1: what the build says (NV_REC_URL)
void trailer_source_set_imdb_tizen(int yes) { imdbTizen = yes ? 1 : 0; }
int  trailer_source_imdb_tizen(void) { return imdbTizen >= 0 ? imdbTizen : NV_REC_URL[0] != 0; }

static int exists(int source2, int tizen) {
  switch (source2) {
    case TRF_APPLE:   return 1;
    case TRF_IMDB:    return !tizen || trailer_source_imdb_tizen();
    case TRF_YOUTUBE: return tizen;
    default:          return 0;
  }
}

int trailer_source_order(int setting, int tizen, int order[3]) {
  // Today's order, and why: Apple is matted HLS up to 4K, no bar; IMDb is a 16:9
  // MP4 with the bar embedded, in the app's <video>; YouTube on Samsung is the
  // embed that fails on the AU7000 (#82/#86/#136). Best image first, the one
  // that fails most last — and everything INSIDE the app before the third-party
  // iframe.
  static const int AUTO[3] = { TRF_APPLE, TRF_IMDB, TRF_YOUTUBE };
  int i, n = 0;
  if (setting == TRF_APPLE || setting == TRF_IMDB || setting == TRF_YOUTUBE) {
    if (exists(setting, tizen)) order[n++] = setting;
    return n;
  }
  // Unknown value (ajustes.txt from another version) reads as Automatic.
  for (i = 0; i < 3; i++)
    if (exists(AUTO[i], tizen)) order[n++] = AUTO[i];
  return n;
}

TrailerDecision trailer_source_choose(int setting, int tizen, const TrailerCandidates *c,
                                     const char **url, int *which) {
  int order[3], n = trailer_source_order(setting, tizen, order), i;
  if (url) *url = NULL;
  if (which) *which = 0;
  if (!c) return TRF_NONE;
  for (i = 0; i < n; i++) {
    const char *u = NULL;
    int answered = 1;
    switch (order[i]) {
      case TRF_APPLE:
        if (c->appleFailed) continue;   // already failed in this attempt: yields
        u = c->apple; answered = c->appleAnswered; break;
      case TRF_IMDB:    u = c->imdb;    answered = c->imdbAnswered; break;
      case TRF_YOUTUBE: u = c->youtube; answered = c->youtubeAnswered; break;
    }
    if (u && u[0]) {
      if (url) *url = u;
      if (which) *which = order[i];
      return TRF_OPENS;
    }
    if (!answered) return TRF_WAIT;
  }
  return TRF_NONE;
}

int trailer_source_after(int setting, int tizen, int which) {
  int order[3], n = trailer_source_order(setting, tizen, order), i;
  for (i = 0; i + 1 < n; i++)
    if (order[i] == which) return order[i + 1];
  return 0;
}

const char *trailer_source_name(int which) {
  switch (which) {
    case TRF_APPLE:   return "apple";
    case TRF_IMDB:    return "imdb";
    case TRF_YOUTUBE: return "youtube";
    default:          return "-";
  }
}

int trailer_source_with_sound(int tizen) { return !tizen; }

int trailer_source_setting(void) { return settings_trailer_source(); }
int trailer_source_tizen(void) {
#ifdef __EMSCRIPTEN__
  return 1;
#else
  return 0;
#endif
}

// IMDb MP4s carry their audio muxed in. LG skipped them for muted autoplay
// until 1.5.96 made the stream's own volume the mute (Roro confirmed it
// silences, 09/12), so posters, hero and title page can use them too: many
// titles (new releases) exist only on IMDb.
int trailer_source_imdb_mute(void) { return 1; }
