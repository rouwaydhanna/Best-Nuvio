// AUTOMATIC PROFILE PER DEVICE: the ONLY table that says how much texture,
// how many art network threads and what hero cap each TV gets.
//
// It exists because the same rule lived in three places (budgetMB and
// ceilingAllowedMB in tex_cache.c, and the diagnostic optimizer in diagnostics.c) and they had
// already diverged once: the "< 1.2 GB" step of the cap in Settings was not
// the same as NV_TEX_MB_FIXED's. Here there is no SDL, GL or file: it's pure arithmetic,
// tested by tests/diagnostics.sh on both targets (LG and Tizen) without a device.
//
// The table, and where each number came from, is in tv_profile.c.
#ifndef NV_TV_PROFILE_H
#define NV_TV_PROFILE_H
#include <stddef.h>

typedef enum { PTV_LG = 0, PTV_TIZEN = 1 } PtvPlatform;
typedef enum { PTV_QUALITY = 0, PTV_PERF = 1 } PtvMode;

typedef struct {
  int texMb;      // orcamento de texturas, MB
  int threadsNet;   // active art cache network threads (the ones created are the cap)
  int heroLarg;  // decode cap of the full-screen art, px
} PtvProfile;

// Plataforma do build (Tizen = __EMSCRIPTEN__).
PtvPlatform ptv_platform(void);

// Automatic budget by RAM (MemTotal on LG, deviceMemory on Tizen). 0 =
// unknown RAM.
int ptv_tex_auto_mb(PtvPlatform p, long memMB);
// The MAXIMUM the RAM allows (Settings, NV_TEX_MB_FIXED and the optimizer). On
// Tizen it's the automatic itself: measured, a larger cap decodes more slowly.
int ptv_tex_ceiling_mb(PtvPlatform p, long memMB);
// Art network threads that the build CREATES (the cap of ptv_perfil*.threadsNet).
int ptv_threads_net_max(PtvPlatform p);
int ptv_hero_max(PtvPlatform p, long memMB);

// The device's defaults: what applies at startup with Settings on Automatic.
void ptv_default(PtvPlatform p, long memMB, PtvProfile *out);

// The diagnostic's CANDIDATE for the requested mode, ALWAYS within the caps
// above. `texLockedMb` > 0 = the budget was chosen by the person (Settings)
// or pinned in the build/environment: the candidate keeps it and only touches the rest.
void ptv_candidate(PtvPlatform p, long memMB, PtvMode mode,
                   int texLockedMb, PtvProfile *out);

// Clamps any profile (read from disk, for example) to the device's caps.
// Returns 1 if it had to change some field.
int ptv_limit(PtvPlatform p, long memMB, PtvProfile *pf);

// A measurement of the SAME art sample, with the disk cache warm.
typedef struct {
  int artsMs;          // from the request until the last texture is ready (or the deadline)
  int ready;
  int failures;           // failed or wasn't ready by the deadline
  int worstFrameMs;     // worst frame of the screen itself during the window
  int dumpsHot;  // on-screen art thrown away during the window
} PtvMeasure;

// 1 = the AFTER is worse than the BEFORE and the previous one must come back. `motivo` receives
// the KEY (Portuguese, i18n) of the first criterion that failed.
int ptv_after_worst(const PtvMeasure *before, const PtvMeasure *after,
                    const char **reason);

// THE RETEST VERDICT, with MARGIN (hysteresis). "Didn't get worse" is not enough to
// switch profile: with the network fluctuating, each round switched the TV's profile
// (96|4|1920 -> 160|4|1920 -> 96|2|1280 with 316/297/360 ms). The rule is in
// tv_profile.c, on top of ptv_decide.
//   PTV_DEC_APPLY   the candidate stays and goes to disk;
//   PTV_DEC_RESTORE the retest got worse (ptv_after_worst): the previous one returns;
//   PTV_DEC_NOISE     didn't get worse, but didn't gain enough either: the previous one
//                     returns and the report says `aplicacao=mantido_ruido`.
// `dumpsSession` = VISIBLE art evicted in this session before the test (the
// out-of-memory signal the aggregator uses; the peak is not a signal, the cache
// always fills up to the budget).
#define PTV_GAIN_PCT      15   // minimum gain in art time, % of the BEFORE
#define PTV_GAIN_MIN_MS   80   // ... and never less than this
#define PTV_FRAME_NOISE_MS 17  // one frame at 60 Hz of slack on the worst frame
typedef enum { PTV_DEC_APPLY = 0, PTV_DEC_RESTORE, PTV_DEC_NOISE } PtvDecision;
PtvDecision ptv_decide(const PtvProfile *perfBefore, const PtvProfile *perfCand,
                       const PtvMeasure *before, const PtvMeasure *after,
                       long dumpsSession, const char **reason);

// Perfil aprovado em disco: "versao=2\ntex_mb=..\nfios_rede=..\nheroi=..\n".
int ptv_serialize(const PtvProfile *pf, const char *mode, char *dst, size_t cap);
// 1 if it read the three fields. Doesn't clamp: whoever reads calls ptv_limit.
int ptv_read(const char *txt, PtvProfile *pf);

// ART SOURCES (owner's request, 22/09: "Destaque com outra arte" on and
// "it's taking too long to download the art"). Indices 1..7 are the same
// ARTEHERO_* as hero_art.h (what's saved in "Background do hero"); 8 is the OTHER
// TMDB backdrop (HERO_ART_TMDB_OTHER, what "TMDB" becomes with another art
// on); the logo enters as 9 only to be measured, it's not a background source.
#define PTV_SOURCE_CATALOG   1
#define PTV_SOURCE_METAHUB    2
#define PTV_SOURCE_TMDB       3
#define PTV_SOURCE_TRAKT      4
#define PTV_SOURCE_APPLE      5
#define PTV_SOURCE_FANART     6
#define PTV_SOURCE_ANIME      7
#define PTV_SOURCE_TMDB_OTHER 8
#define PTV_SOURCE_LOGO       9
#define PTV_N_SOURCES        10
#define PTV_SOURCE_BG_MAX  8   // 1..8 are background; the rest don't enter into suggestions

typedef struct {
  int ok, failures;
  int resolveMs;    // consulta da url virtual (TMDB, Trakt, Apple, fanart, anime)
  int downloadMs;   // just the image download
  long bytes;
  int width, height_px;  // of the last image that responded
  // In how many titles of the sample the art was the SAME as the card's (same real url
  // or same bytes). Any > 0 is `igual_ao_card=1` in the report: with
  // "another art" on it isn't another art and is never suggested.
  int equal;
  // PER REQUEST, and not the sum (24/09/2026): downloadMs sums ALL
  // attempts, and a single blown deadline (6 s) added to two 300 ms arts
  // looked like "the source got 20x slower" (8718 ms in the C9 report).
  // downloadOkMs sums only the downloads that succeeded (average = /ok) and
  // downloadWorstMs is the worst request alone, with or without success.
  int downloadOkMs;
  int downloadWorstMs;
} PtvSource;

// Short name for the report ("catalog", "metahub", "tmdb", "trakt",
// "apple", "fanart", "anime", "tmdb_outro", "logo").
const char *ptv_source_name(int source2);
// i18n key (Portuguese) for the screen.
const char *ptv_source_label(int source2);
// Average cost per art that responded (resolution + download), ms; -1 with none.
int ptv_source_ms(const PtvSource *f);
// Background source by the url's HOST (metahub, TMDB, Trakt, Apple, fanart,
// anime, virtual); the rest is catalog. Only for when the url matches none
// of the measured ones.
int ptv_source_da_url(const char *url);
// The value of "Background do hero" that makes the highlight use the measured source `f`
// (the other TMDB one is "TMDB" with another art on). -1 = none.
int ptv_setting_da_source(int f, int different);

// PROPOSAL FOR THE HIGHLIGHT. "Clearly slower" = more than DOUBLE the base
// AND above 800 ms per art (or only failed where the base responded).
//   different on: base = the card's source. Fires when the highlight's is
//     SLOW compared to the card or is the SAME image as the card (iguais > 0). Proposes the
//     fastest background source that is really different (iguais == 0),
//     not slow compared to the card, and that isn't the current setting's; with none
//     and with the highlight's slow, proposes turning off "Destaque com outra arte".
//   different off with a chosen source: base = the fastest measured
//     source that isn't the current one; proposes switching to it.
// NEVER proposes the value the setting already has (report 1669 proposed
// "alvo:metahub" with the highlight already on Metahub).
#define PTV_REASON_SLOW 0
#define PTV_REASON_SAME 1
typedef struct {
  int active;
  int source2, different;      // what will stay in Settings
  int slow, base;           // fontes comparadas
  int msSlow, msBase;
  int target;                  // the MEASURED source the highlight starts using (0 = none)
  int reason;                // PTV_MOTIVO_*
} PtvSuggestion;
int ptv_suggest_highlight(const PtvSource f[PTV_N_SOURCES], int sourceHero,
                         int sourceCard, int sourceSetting, int different,
                         PtvSuggestion *out);

// Width and height from the header (JPEG, PNG, WebP, GIF). 1 if recognized.
int ptv_dimensions(const unsigned char *b, long n, int *w, int *h);

#endif
