// WHERE THE TRAILER COMES FROM: the rule, with no network, no screen and no
// hard-coded platform.
//
// The owner's request (22/09/2026): "leave a toggle in settings for which the
// trailer source is". Ajustes › Detalhes › "Fonte do trailer" (AJ_TRAILER_FONTE):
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
// written four times diverges at the first change. tests/trailer-fonte.sh
// exercises these functions with both platforms in the same binary.
#ifndef NV_TRAILERFONTE_H
#define NV_TRAILERFONTE_H

// Setting values = index stored in ajustes.txt ("trailerFonteLocal N").
// DO NOT reorder: the file stores the number.
enum { TRF_AUTO = 0, TRF_APPLE = 1, TRF_IMDB = 2, TRF_YOUTUBE = 3 };

// What each source has for the title right now. `*_respondeu` = the search
// finished (with or without a trailer); while 0, the source may still arrive.
// YouTube has no "respondeu" (the TMDB list arrives without an end marker):
// whoever calls sets 1 when it has already given up waiting.
typedef struct {
  const char *apple;   int appleRespondeu, appleFalhou;
  const char *imdb;    int imdbRespondeu;
  const char *youtube; int youtubeRespondeu;
} TrailerCandidatos;

typedef enum {
  TRF_ESPERA  = 0,   // the current source may still arrive: do not open anything
  TRF_ABRE    = 1,   // *url/*qual preenchidos
  TRF_NENHUMA = 2    // the list ended: no trailer (log once)
} TrailerDecisao;

// The order that setting `ajuste` asks for on the platform (`tizen` 1 =
// Samsung). Writes up to 3 TRF_* sources into `ordem` and returns how many.
int  trailerfonte_ordem(int ajuste, int tizen, int ordem[3]);
// Walks the order: the first source with a trailer opens; one that has not yet
// answered holds the queue (otherwise the fastest would always win, and Apple,
// which is the best, is the slowest); one that answered empty (or failed) yields
// its turn.
TrailerDecisao trailerfonte_escolher(int ajuste, int tizen, const TrailerCandidatos *c,
                                     const char **url, int *qual);
// Next source in the order after `qual`, or 0: it is what decides whether the
// expired deadline "tries the next" or "stays on the art".
int  trailerfonte_depois(int ajuste, int tizen, int qual);
// "apple" / "imdb" / "youtube", for the log.
const char *trailerfonte_nome(int qual);
// 1 when the full-screen trailer can have sound. Samsung: NEVER (owner's
// decision, 22/09/2026, "trailer fica mudo"): Apple there is a video-only
// variant (trailerapple.c, varianteMidia) and switching to YouTube just for the
// sound put on screen the player that falls into "Video player configuration
// error".
int  trailerfonte_com_som(int tizen);

// 1 when IMDb plays on Samsung: the build has the recommendations service,
// through which the request that requires a Referer passes (#136). The set
// function is for the tests.
int  trailerfonte_imdb_tizen(void);
// 1 where a MUTED trailer may come from IMDb. Not on the LG: the IMDb MP4 has
// its audio muxed in, and the TV ignored every way of muting it (Roro's C4,
// 06/12/2026), while Apple has a silent playlist (trailer.c, gemea). So muted
// trailers (hero, poster, title page background) are Apple-only there; IMDb
// stays for the full-screen trailer the person asks for.
int  trailerfonte_imdb_mudo(void);
void trailerfonte_definir_imdb_tizen(int sim);

// Shortcuts with the stored setting and this build's platform.
int  trailerfonte_ajuste(void);
int  trailerfonte_tizen(void);

#endif
