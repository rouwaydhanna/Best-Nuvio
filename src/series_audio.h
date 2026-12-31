// SERIES AUDIENCE: three chart panels for the title page, all
// drawn with gfx_* (geometry), none with an image.
//
// WHAT EACH PANEL SAYS, AND WHERE THE NUMBER COMES FROM. This list is the part that
// can't be "improved" later without checking the source: PRODUCT.md forbids invented
// metadata, and a chart is the easiest place to invent — a generous label
// over an honest number is all it takes.
//
//   1. QUALITY ARC — TRAKT rating per episode of the season.
//      IT IS NOT IMDb. The mockup said "Nota do IMDb"; the app has no IMDb rating
//      per episode anywhere (mdbList returns the WORK's rating, not the
//      episode's), and what is in memory is the `rating` that Trakt sends in
//      /shows/<id>/seasons?extended=episodes,full — the same call that
//      extras.c already makes for the pills. COST: ZERO requests. The caller
//      passes the ratings that extras.h already exposes (extras_ep_rating, in tenths).
//
//   2. DROP-OFF RADAR — watchers(E_n) / watchers(E_1).
//      One /stats request PER EPISODE. It is the expensive panel; the budget is in the
//      note in series_audio.c. The label has to say that it counts WHO MARKS ON
//      TRAKT, not "the audience": they are tens of thousands of people, not the
//      millions who watched.
//
//   3. EPISODE FINGERPRINT — four stacked axes per episode.
//      REPLACES the mockup's "series DNA", which measured TONE and GENRE per
//      episode. That doesn't exist in any source this app consults:
//      genre belongs to the WORK (TMDB and Trakt), never to the episode. The four axes
//      here really vary per episode and are already in hand:
//        rating    = Trakt rating
//        retention = watchers / watchers(E1)          } from the same /stats
//        rewatch   = plays / watchers                 } as panel 2 —
//        chatter   = comments + votes                 } ZERO extra COST.
//
// THE SERIES' REVISIT INDEX (plays/watchers from /shows/<id>/stats) enters
// as ONE number in panel 3's footer, stated for what it is: plays per
// viewer SUMMING ALL EPISODES. The mockup broke this down by year ("1st year
// 68%, 2nd 54%") — Trakt publishes nothing per year, and no calculation with what
// we have gets there. That part of the mockup IS NOT DRAWN.
#ifndef NV_SERIES_AUDIO_H
#define NV_SERIES_AUDIO_H
#include "gfx.h"

// Cap on episodes PER SEASON, which is also the cap on /stats requests.
// See the budget calculation in series_audio.c.
#define SA_EP_MAX 24

// --- CICLO DE VIDA -----------------------------------------------------------

// Opens the section. ONLY CALL WHEN THE PERSON ENTERS IT — never when opening the
// page: the cost is one request per episode, and most visits to a
// series never scroll down to here.
//
// `imdb` accepts "tt1234567" and also the "tt1234567:2:4" of the episode list
// (what comes after the first ':' is ignored). `epNum` and `ratingTenths` are
// the vectors that extras.h already has for the season (rating in tenths, 0 = no
// rating); they may be NULL, and then panel 1 stays empty and the other two carry on.
//
// Repeating with the SAME series and season redoes nothing.
void series_audio_open(const char *imdb, int season, const int *epNum,
                    const int *ratingTenths, int n);

// Swaps panel 1's per-episode ratings for the open season without a new
// request (IMDb ratings arrive after the panel opens). `imdb` = 1 relabels the
// panel as IMDb's. Cheap: call it every frame while the panel is shown.
void series_audio_ratings(int season, const int *ratingTenths, int n, int imdb);

// The person left. The thread stops at the next episode boundary and discards what
// comes after. Doesn't block.
void series_audio_close(void);

// 1 while there is a request in flight. The drawer uses it to show "loading"
// instead of "no information" — the two states are the empty list.
int  series_audio_loading(void);

// 1 when E1 has already arrived, which is the minimum for retention to exist (it is
// the denominator). Before that, panel 2 has nothing to say.
int  series_audio_ready(void);

// --- RAW DATA ----------------------------------------------------------------
// They exist for the test and for anyone who wants the number without the drawing. All
// indices are 0..series_audio_n()-1, in episode order.

int  series_audio_n(void);
int  series_audio_season(void);
int  series_audio_ep(int i);            // numero do episodio
int  series_audio_rating(int i);          // tenths (83 = 8.3); 0 = no rating
int  series_audio_has_stats(int i);     // 0 when /stats didn't come or failed
long series_audio_watchers(int i);
long series_audio_plays(int i);
int  series_audio_comments(int i);
int  series_audio_votes(int i);

// RETENTION in THOUSANDTHS of E1 (1000 = 100%). -1 when the data is missing.
//
// IT CAN EXCEED 1000, and that is NOT an error to be trimmed: when the pilot is an
// episode that many people skip (a double episode counted as one, a recap,
// a premiere that aired out of order), E2 has more watchers than E1. MEASURED on
// Trakt on 16/09/2026: star-trek-deep-space-nine S1 has E1=25164 and E2=25245
// watchers — 100.3%. Clamping at 100% would hide precisely the interesting
// case, and would also make the curve lie about the start of the season.
int  series_audio_retention(int i);

// REWATCH = plays/watchers in HUNDREDTHS (119 = 1.19 plays per person).
// -1 when the data is missing. Always >= 100 when it exists.
int  series_audio_rewatch(int i);

// The same index for the WHOLE SERIES (/shows/<id>/stats), in hundredths.
// ATTENTION to what this number is: it sums the plays of ALL episodes
// over the SERIES' viewers, so it grows with the size of the series
// (Breaking Bad gives 5962, or 59.6x — it is 62 episodes). It is not comparable with
// an episode's and must not be drawn as if it were. -1 = hasn't arrived.
int  series_audio_rewatch_series(void);

int  series_audio_rating_media(void);     // tenths; 0 = cannot be computed
int  series_audio_best(void);         // indice do melhor episodio; -1
int  series_audio_worst(void);

// --- SELECTION ---------------------------------------------------------------
// Panel 3 highlights ONE episode. The vocabulary is this codebase's: selected =
// FILLED LIGHT SURFACE with DARK text, without an outline (layout.h,
// NV_COR_FOCO).
void series_audio_select(int i);
int  series_audio_selected(void);

// --- DRAWING -----------------------------------------------------------------
// Each one draws INSIDE `r` and returns the height used, for whoever stacks.
// They are only gfx_* primitives and text: no texture, not one byte of the image
// budget (NV_TEX_BUDGET_MB already lives pressed against the ceiling on the owner's TV).
float series_audio_arc(GfxRect r);
// Rating palette (tenths -> fill color, and the gray of text drawn on it),
// shared by the episode bars and the title page's whole-show grid.
void series_audio_color_rating(int ratingDec, float *r, float *g, float *b, float *tx);
// Its level: 0 "Absolute Cinema" (9.6 and up) .. 7 "Garbage", -1 = not rated; the lowest
// rating that belongs to it; and its word.
#define SA_LEVELS 8
int series_audio_level(int ratingTenths);
int series_audio_level_from(int level);
const char *series_audio_word(int level);
float series_audio_radar(GfxRect r);
float series_audio_digital(GfxRect r);

#endif
