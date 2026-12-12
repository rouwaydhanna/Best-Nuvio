// WHERE THE TRAILER COMES FROM: the rule, with no network, no screen and no
// hard-coded platform.
//
// The owner's request (22/09/2026): "leave a toggle in settings for which the
// trailer source is". Ajustes › Detalhes › "Fonte do trailer" (AJ_TRAILER_SOURCE):
//   0 Automatico  the usual order, Apple -> IMDb -> YouTube, skipping what the
//                 platform does not play (IMDb on Samsung only with the
//                 recommendations service in the build, which makes the request
//                 with the Referer that the browser does not let through;
//                 YouTube only on Samsung: the LG's native app has nowhere to
//                 embed its player);
//   1 Apple TV, 2 IMDb, 3 YouTube  ONLY that one. Without it for the title (or
//                 without it on this TV), no trailer — with a log line saying
//                 why, so "the trailer disappeared" does not become guesswork.
//
// The choice lives here, and not duplicated in detail.c and home.c, because
// there are two consumers (title page and hero) x two targets, and the same rule
// written four times diverges at the first change. tests/trailer-source.sh
// exercises these functions with both platforms in the same binary.
#ifndef NV_TRAILER_SOURCE_H
#define NV_TRAILER_SOURCE_H

// Setting values = index stored in ajustes.txt ("trailerFonteLocal N").
// DO NOT reorder: the file stores the number.
enum { TRF_AUTO = 0, TRF_APPLE = 1, TRF_IMDB = 2, TRF_YOUTUBE = 3 };

// What each source has for the title right now. `*_respondeu` = the search
// finished (with or without a trailer); while 0, the source may still arrive.
// YouTube has no "respondeu" (the TMDB list arrives without an end marker):
// whoever calls sets 1 when it has already given up waiting.
typedef struct {
  const char *apple;   int appleAnswered, appleFailed;
  const char *imdb;    int imdbAnswered;
  const char *youtube; int youtubeAnswered;
} TrailerCandidates;

typedef enum {
  TRF_WAIT  = 0,   // the current source may still arrive: do not open anything
  TRF_OPENS    = 1,   // *url/*qual preenchidos
  TRF_NONE = 2    // the list ended: no trailer (log once)
} TrailerDecision;

// The order that setting `ajuste` asks for on the platform (`tizen` 1 =
// Samsung). Writes up to 3 TRF_* sources into `ordem` and returns how many.
int  trailer_source_order(int setting, int tizen, int order[3]);
// Walks the order: the first source with a trailer opens; one that has not yet
// answered holds the queue (otherwise the fastest would always win, and Apple,
// which is the best, is the slowest); one that answered empty (or failed) yields
// its turn.
TrailerDecision trailer_source_choose(int setting, int tizen, const TrailerCandidates *c,
                                     const char **url, int *which);
// Next source in the order after `qual`, or 0: it is what decides whether the
// expired deadline "tries the next" or "stays on the art".
int  trailer_source_after(int setting, int tizen, int which);
// "apple" / "imdb" / "youtube", for the log.
const char *trailer_source_name(int which);
// 1 when the full-screen trailer can have sound. Samsung: NEVER (owner's
// decision, 22/09/2026, "trailer fica mudo"): Apple there is a video-only
// variant (trailer_apple.c, variantMedia) and switching to YouTube just for the
// sound put on screen the player that falls into "Video player configuration
// error".
int  trailer_source_with_sound(int tizen);

// 1 when IMDb plays on Samsung: the build has the recommendations service,
// through which the request that requires a Referer passes (#136). The set
// function is for the tests.
int  trailer_source_imdb_tizen(void);
// 1 where a MUTED trailer may come from IMDb. Not on the LG: the IMDb MP4 has
// its audio muxed in, and the TV ignored every way of muting it (Roro's C4,
// 06/12/2026), while Apple has a silent playlist (trailer.c, gemea). So muted
// trailers (hero, poster, title page background) are Apple-only there; IMDb
// stays for the full-screen trailer the person asks for.
int  trailer_source_imdb_mute(void);
void trailer_source_set_imdb_tizen(int yes);

// Shortcuts with the stored setting and this build's platform.
int  trailer_source_setting(void);
int  trailer_source_tizen(void);

#endif
