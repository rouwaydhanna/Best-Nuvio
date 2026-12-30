// Title detail screen, in the layout of the WEB APP (LOGGED-IN session).
//
// The port started by copying the Apple TV app, and every piece of that
// heritage has been handed back as the web app was MEASURED. What was left of
// it until now was everything below the fold — 236x63 season pills, an episode
// card with the text BELOW the thumbnail, "Trailers", "Como assistir" and
// "Sobre" sections. None of that exists on the web. What does exist, measured
// at 1920x1080 on the series "Silo" with the owner's profile:
//
//   1. The screen is ONE scrollable document 2144px tall. The hero takes the
//      first 1080 and SCROLLS along: there is no fixed header nor a centered
//      logo at the top. Going down does not "stretch" anything — it just
//      scrolls.
//   2. There are four sections: season tabs (269x80), row of episodes
//      (640x422 cards with the text INSIDE the thumbnail), information tabs
//      ("Criador e elenco | Avaliacoes | Mais como este | Trailer") and the
//      cast row (round 140 avatar).
//   3. Scrolling takes the top of the focused group to 33% of the usable
//      height (40% on the information tabs). This is in the web source
//      (DETAIL_ROW_FOCUS_TARGET) and was verified by measuring scrollTop in
//      the four groups.
//   4. When scrolling, the background art does NOT blur: it goes to 15%
//      opacity in 0.8s. The gaussian blur belonged to the Apple TV app.
#include "skeleton.h"
#include "restriction.h"
#include "detail.h"
#include "okkey.h"
#include "eyes.h"
#include "app.h"
#include "episodes.h"
#include "card_label.h"
#include "source_pref.h"
#include "lang.h"
#include "badges.h"
#include "imdb_ep.h"
#include "milestone.h"
#include "settings.h"
#include "home.h"
#include "extras.h"
#include "trailer.h"
#include "trailer_player.h"
#include "video.h"
#include "screensaver.h"
#include "trailer_imdb.h"
#include "trailer_apple.h"
#include "trailer_ytb.h"
#include "trailer_source.h"
#include "player.h"
#include "schedule.h"
#include <stdlib.h>
#include "schedule_ui.h"
#include "watched_ep.h"
#include "progress.h"
#include "profiles.h"
#include "person.h"
#include "known_from.h"
#include "streams.h"
#include "addons.h"
#include "discovery.h"
#include "director.h"
#include "gfx.h"
#include "art_choice.h"
#include "buttons.h"
#include "film_light.h"
#include "source_card.h"
#include "title_word.h"
#include "see_all.h"
#include "text.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "live_color.h"
#include "art_swap.h"
#include "catalog.h"
#include "series_alias.h"
#include "hero_art.h"
#include "recommend.h"
#include "rec_send.h"
#include "series_audio.h"
#include "series_quotes.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "pointer.h"
static void pointerDetail(int r, int c);   // ponteiro do Magic Remote (#99)

// Ceiling of items per section. 24 and not 8: one season of "Silo" has 10
// episodes and the array of 8 hid the last two — the list looked shorter than
// the series was.
// OLD ceiling: 24. Since the episode list is SINGLE (all seasons together, see
// goToSeason), 24 does not even cover an average series: from the third
// season on the episodes dropped out of focus and the season tab found nowhere
// to go.
#define N_ITEMS    240
// SIX sections, but no title uses all six: a series lights up the first four
// and a movie lights up the last three. The ones that do not apply to the type
// return 0 in sectionN, and focus_move SKIPS an empty row — so the enum order
// already delivers the right visual order in both cases, with no translation
// table in between:
//   series -> Seasons, Episodes, Tabs, Cast
//   movie  -> Cast, Trailers, Details
// "Recomendacoes" and "Comentarios" cards. They used to sit next to the
// functions that draw them, down below; they moved up because widthItem and
// xItem, at the top, need them to position the new SECTIONS.
// THE 2.0 PAGE (Settings > Look > One row at a time): the title's picture
// fills the screen, its text stays put over it and ONE group of the page sits on
// the lower third, the same arrangement as Home. Down swaps the group instead of
// scrolling the text away. See layoutOne().
static int   onePg(void) { return settings_one_row(); }
#define ONE_PG_TOP     (NV_ONE_TOP + 12.0f)   // where the group starts
#define ONE_PG_PITCH   NV_ONE_PITCH   // at least this much from one group to the next
#define ONE_PG_BOTTOM 1056.0f   // a taller group starts higher so it ends here
#define ONE_PG_LOGO    NV_ONE_LOGO_BASE   // the logo stands on this line, as on Home
#define ONE_PG_BTN     (NV_ONE_TOP - 76.0f)
// AT REST, with the buttons in focus, all of it stands lower (Roro, 2026-12-24: "a bit
// too high up everything is. Maybe the tabs below play could be moved down"): the
// picture has the screen, the title's text its lower part, and the names of the
// seasons or of the tabs wait at the foot. Down brings the page up to the places
// above, in one movement. These are the places on the screen, for any card size.
#define ONE_PG_REST_BTN 822.0f                          // the buttons
#define ONE_PG_REST_EPS 928.0f     // the seasons, with their episodes peeking under them
#define ONE_PG_REST_BAR 988.0f     // the tabs, when they come first (films): names only
#define ONE_PG_DROP     (restBar - ONE_PG_TOP)
#define ONE_PG_NEAR     64.0f   // the text over the tabs, once the buttons are gone
// Card size (Settings > Home): episodes and recommendations follow it.
#define ONE_PG_K       (NV_ONE_CARD_H / 276.0f)
// The page's left edge. In 2.0 it is Home's, so the logo does not step sideways
// when a title opens.
static float pageX(void) { return onePg() ? settings_content_x() : 96.0f; }
#undef  NV_DETP_X
#define NV_DETP_X  pageX()
#undef  NV_DETW2_X
#define NV_DETW2_X pageX()

#define REL_CARD_W   (onePg() ? 160.0f * ONE_PG_K : 212.0f)
#define REL_CARD_H   (onePg() ? 240.0f * ONE_PG_K : 318.0f)
#define REL_CARD_GAP  32.0f

// Production company/network card: roughly double the web's
// `.detail-company-card` (180x70 CSS px) — on a 1080p TV the cards measure
// around this.
#define EST_CARD_W   240.0f
#define EST_CARD_H   100.0f
#define EST_GAP       18.0f
#define EST_TITLE_H  46.0f   // line of the series' own title
// MEASURED on the reference (TCL, 1920x1080): card 722x466, gap 25, corner 20.
// 722x466 was what was MEASURED on the TCL; the owner, looking at the C9 on
// 19/09/2026, said to shrink it ("ta gigante") — the same verdict as the
// detail buttons in 1.3.2. 600x340 keeps the proportion and the six lines of
// text with a leading of 30.
#define WITH_CARD_W   600.0f
#define WITH_CARD_H   340.0f
#define WITH_PAD       24.0f
#define WITH_CARD_GAP  22.0f
// Height of the HEADER of the two on-demand sections: the title line
// (TXT_HEADLINE, 38), the provenance line and the cost line (TXT_DET_META2,
// 23), with the same gaps that the modules' own header uses. A constant and
// not measured by txt_line because it goes into heightSection, which runs in
// the stacking of every frame.
#define CALL_H    124.0f
// Gap between the three audience charts. The same NV_DETF_SEC_GAP that
// separates movie sections: the three panels have their own header and read as
// three blocks, not as one block of three parts.
#define AUD_GAP       64.0f
// Split of the quotes | fact-sheet pair. 1040 is the width of the hero's text
// block (NV_DETW2_TEXT_W) and of the "Detalhes do Filme", and the 592 left
// over is exactly the width at which the production sheet was drawn and judged
// (see the note at the end of series_quotes.c). 1040 + 96 + 592 = 1728, the
// whole strip.
#define FR_COL_W    1040.0f
#define FR_COL_GAP    96.0f

#define N_SECTIONS    13
#define N_CAST    6

static HomeItem item;
static int  is_open = 0, leaving = 0;
static int  idx = 0;                 // titulo atual dentro do acervo
// The IDENTITY of the open title, and a copy of it. See revalidateIdx.
static char idxImdb[24];
static CatItem idxCopy;
static int  idxHasCopy;
// Last catalog revision this page has already handled. See detail_update.
static unsigned revisedView;
// The type (series or not) with which the extras were requested in this
// opening. An item of uncertain type ("anime" from the AIOMetadata catalog)
// opens as a movie and /meta resolves it as a series later (discovery.c,
// fetchEps): then the extras are re-requested via /tv and /shows. See the
// update loop.
static int extrasSeries;
static float t = 0.0f;               // 0 = card on the home, 1 = full screen
// Two states, not three: the hero (level 0) and the scrolled page (level 1).
// The intermediate level "card becomes full screen" only made sense while
// there was a card; on the web the screen is born full.
static int  level = 0;
// Person sheet on top of the title screen. It is not one more `nivel` because
// it is not a state of the SAME page: it is another screen, which appears and
// leaves whole.
static int  personIsOpen;
static int  personFocus;
// First visible ROW of the filmography. The grid has 6 per row and two rows
// fit on screen; without this the rest of the credits was cut off without
// warning.
static int  personLine;
static int  pedOpen = -1;
// Focus INSIDE the "Mais como este" tab, which is its own vertical list and
// not one of the horizontal rows of focus.c.
static int  relFocus;
// Season chosen in the per-episode rating panel (index into extras).
static int  ratTemp;
// 1 after ratTemp was reconciled with the PAGE's season using the Trakt list
// already loaded. Zero while the list has not arrived — see detail_update.
static int  ratSync;
#define PES_PHOTO_W   280.0f
#define PES_PHOTO_H   420.0f
#define PES_COL_X    (NV_DETP_X + PES_PHOTO_W + 56.0f)
#define PES_CARD_W   212.0f
#define PES_CARD_H   318.0f
#define PES_CARD_GAP  32.0f
#define PES_BY_LINE  6

static int  button = 0;      // botao em foco no hero
static char askedDates[24];   // the movie whose release days were asked for
static int  pedPlay = 0, pedMark = 0, pedSources = 0;
// Mark as WATCHED. Separate from pedMark, which is "add to the list".
static int  pedWatched = 0;
static int  pedOfStart = 0;         // botao "Reproduzir desde o inicio"
static Uint32 okDownEm = 0;
static unsigned okOpened;   // the OK that opened this page (okkey.h)
// HOLD ON AN EPISODE CARD OR SEASON TAB (Roro, 2026-12-07: "you can hold it
// however long you want and nothing happens until you release"). The menu now
// opens AT the threshold, like the Home poster, and a ring fills on the card
// while the key is down. holdVis is the eased ring (0..1) and holdWeight fades the
// whole cue in after a short delay, so a plain tap never flashes it.
static float holdVis = 0.0f, holdWeight = 0.0f;
#define DET_HOLD_DELAY_MS 140

static float pg = 0.0f;              // 0..1: hero -> pagina rolada
static Focus focus;
static float animFocus[N_SECTIONS][N_ITEMS];
// FOCUS EASES ON THE HERO BUTTONS TOO. They were binary (focused or not), so
// moving left/right on the title page snapped scale, fill and ink in one frame,
// while the sections below, the top bar and the player all ease (Roro, 1.5.62:
// "it feels like the animation jumps through the navigation"). focusBtnA[] is
// the same spring as the rest of the app (NV_SPRING_FOCUS), and each button is
// drawn as its rest skin with the focus skin faded in on top at `f`, at a
// scale that grows with `f`. btnScaleF hands that scale to the drawing
// functions (-1 = use their own focused/rest flag).
#define DET_NBTN_ANIM 16
// Shuffle pick (see hasDraw); 0 = none.
static int drawT, drawE;
static float focusBtnA[DET_NBTN_ANIM];
// 1.6 info tabs: how much each tab is the chosen one (accent underline).
static float tabSelA[8];
// THE NAMES OF A GROUP on the 2.0 page: the seasons, the tabs. Quiet and small while the
// focus is elsewhere; in their group they grow, and the one in focus is the brightest
// thing on the page. barK = how awake; checkK = a season's watched mark, which makes room.
#define BAR_H      56.0f
#define BAR_PAD    24.0f
#define BAR_GAP    10.0f
#define BAR_SMALL  0.82f
#define BAR_CHECKS 40
static float barK[N_SECTIONS], checkK[BAR_CHECKS];
// 1.6: how much each section row is THE focused row (rows not in focus dim).
static float lineFocusA[16];
static float btnScaleF = -1.0f;
static float scrollSec[N_SECTIONS];    // HORIZONTAL scroll of each row
// EPISODE SPOTLIGHT 0..1 (Nuvio KE): while the seasons or the episodes have the
// focus, the space above them talks about the focused EPISODE, over the show's
// own art, instead of holding the scrolled-off end of the title's details.
#define EP_SPOT_CARDS_Y 632.0f   // screen y of the episode cards in this mode
static float epSpotA = 0.0f;
// THE TEXT OVER THE CARDS CHANGES IN TIME, not with the scroll (2.0): the title's
// facts and buttons leave first and the episode's words come in after them. Both
// go 0..1 in SWITCH_MS; shown() is the half in which each one is on screen.
#define SWITCH_MS 280.0f
static float restK = 1.0f, spotK = 0.0f, logoK = 1.0f;
static float shown(float k) { return anim_smooth(anim_clamp((k - 0.45f) / 0.55f, 0.0f, 1.0f)); }
static float towards(float k, int on, float ms) {
  return anim_clamp(k + (on ? ms : -ms) / SWITCH_MS, 0.0f, 1.0f);
}

// WHAT ARRIVES LATE FADES IN AND THE REST MAKES ROOM (2.0): a rating or a longer
// button used to push the whole line in one frame. One slot per piece.
enum { GL_PLAY, GL_START, GL_REMEMBER, GL_READY, GL_BUTTONS, GL_SHIFT = GL_BUTTONS + 16, GL_SHADE, GL_SYNOPSIS, GL_WATCHED, GL_WIDE, GL_FACTS = GL_WIDE + 16, GL_N = GL_FACTS + 24 };
static struct { float x, vel, a; Uint32 seen; } glides[GL_N];
static int glideSettle;     // frames left in which everything is simply there
static unsigned pageFrame;  // frames of this page: a slow one is not an absence
static unsigned glideFrame[GL_N];
static float glide(int slot, float target, float *alpha) {
  Uint32 now = SDL_GetTicks();
  float ms;
  int absent;
  if (slot < 0 || slot >= GL_N) { *alpha = 1.0f; return target; }
  ms = (float)(now - glides[slot].seen);
  absent = !glides[slot].seen || pageFrame - glideFrame[slot] > 1u;
  glideFrame[slot] = pageFrame;
  if (glideSettle > 0 || app_snap_held_whole() || anim_policy_reduced) {
    glides[slot].x = target; glides[slot].vel = 0.0f; glides[slot].a = 1.0f;
  } else if (absent) {
    glides[slot].x = target; glides[slot].vel = 0.0f; glides[slot].a = 0.0f;
  } else if (ms > 0.0f) {
    if (ms > 33.0f) ms = 33.0f;
    glides[slot].x = anim_spring2(&glides[slot].vel, glides[slot].x, target, ms / 1000.0f, 22.0f);
    glides[slot].a = anim_clamp(glides[slot].a + ms / 200.0f, 0.0f, 1.0f);
  }
  glides[slot].seen = now ? now : 1u;
  *alpha = anim_smooth(glides[slot].a);
  return glides[slot].x;
}
static float scrollY = 0.0f;         // rolagem VERTICAL do documento
// Speed of the scroll's 2nd-order spring (anim_spring2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that
// was here started at maximum speed and the first frame already jumped 12%.
static float velSec[N_SECTIONS], velY = 0.0f;
// Episode thumbnail and related poster arriving: they fade in over the
// skeleton instead of swapping in a single frame (reveal.h). One record per
// column.
#define DET_REV_EP 64
static RevealArt revEp[DET_REV_EP], revRel[8];
// TRAILER IN THE BACKGROUND (trailer.h). `trailerSince` is the instant the
// page settled, so the autoplay waits for the person to read before the art
// turns into video; `trailerTried` guarantees one attempt per opening (the
// video ends, the art comes back and stays); `trailerFade` is the art -> video
// blend.
static Uint32 trailerSince = 0;
static int    trailerTried = 0;
// TRAILER BUTTON: when OK asked for it (0 = no request) and until when the
// "no trailer" banner shows. The lookups may still be on their way when OK
// arrives: detail_update opens it as soon as there is a source.
static Uint32 buttonTrailerRequest, noTrailerUntil;
// APPLE PLAYED AND DIED ON THIS PAGE (Roro, 12/12: The Dark Knight's Apple
// trailer goes dark and drops back, on every variant). The title's Apple
// trailer is skipped for the rest of the visit, and a trailer the person
// asked for moves on to the next source (IMDb/iTunes MP4, then YouTube).
static int appleDeadIdx = -1;
static Uint32 buttonPlayingSince;   // the button's trailer is loading/playing
static int buttonPlayingApple;
// WHY NO TRAILER, on the notice itself (Roro, 09/12: The Dark Knight, the new
// Spider-Man and Werwulf found nothing, and the sandbox can't reach Apple or
// IMDb to see why). One line per source, readable in a photo of the TV.
static char noTrailerBecause[200];
static Uint32 ytReleasedEm;
static void noTrailerReason(const char *yt) {
  const CatItem *ci = cat_item(idx);
  const char *id = ci ? ci->imdb : "";
  snprintf(noTrailerBecause, sizeof noTrailerBecause, "Apple: %s  ·  IMDb: %s  ·  YouTube: %s",
           trailer_apple_reason(id), trailer_imdb_reason(id), yt);
  printf("[trailer] detail: no trailer for %s: %s\n", id, noTrailerBecause);
  fflush(stdout);
}
// autoplay LADDER WITH A DEADLINE: the open source (TRF_APPLE,
// TRF_YOUTUBE from trailer_source.h), 0 = nothing open, -1 = ladder exhausted. Before, the page opened Apple and waited
// forever — log 1646 shows the HLS requested and no line after it. Now,
// without `playing` within NV_TRAILER_PREPARES_MS (or on error), it closes,
// logs and tries the next rung once. The LG has one step only, from Apple to
// the iTunes preview (trailer_imdb.c), as Home's spotlight does.
static int    trailerStage = 0;
static Uint32 trailerDeadline = 0;
static float  trailerFade = 0.0f;
// How far the full-screen trailer has taken the page over (0..1): the page fades off
// the video and back, instead of being cut.
static float  fullK = 0.0f;
#define DET_FULL_MS 320.0f       // as Home's and Find's
#define DET_NEXT_SOURCE_MS 500u  // from a trailer that died to the next source's (as trailer.c's sound swap)
static int   fullBack;           // Back was pressed: the page returns over the video, then it closes
static int pageFull(void) { return trailer_full() && fullK >= 1.0f; }
// TRAILER CINEMA MODE (owner, 21/09/2026, with the photo of the other app:
// "when the trailer starts playing lower the title art and leave it like
// that"). With the trailer playing, the hero's text block drops down and fades
// and only the logo stays, small, in the bottom-left corner. Any key brings the
// block back (the trailer keeps going); Back closes the trailer without
// leaving the page.
static float  trailerCopy = 0.0f;      // 0 = block in place, 1 = only the logo below
static int    trailerCopyHidden = 0;   // the intent; trailerCopy is the spring
static void trailerRequest(const char *u);
// The SOURCE of trailer `k` for this page, in the format trailer_open
// expects: URL (Apple HLS on both targets, IMDb MP4 on LG) or YouTube id
// (Samsung, TMDB list). NULL when there is none yet — or when there will be
// none, and then it logs once per page. `*qual` receives the chosen TRF_*.
//
// The ORDER comes from the "Fonte do trailer" setting (trailer_source.h).
// Automatic: Apple, and only after Apple RESPONDS the next one — otherwise
// IMDb/YouTube would always win by arriving first. On Samsung YouTube is the
// fallback and not first: the embed falls into "Video player configuration
// error" (file:// wgt, no Referer; #82/#86 on the AU7000).
//
// NO "WITH SOUND -> YOUTUBE". Up to 965bea2 the Samsung full screen skipped
// Apple (video only, trailer_apple.c variantMedia) in pursuit of YouTube's
// sound; the owner decided (22/09/2026) "trailer stays muted": the full screen
// follows the same order as the background, and trailer.c forces mute on that
// target.
static int trailerNoSourceLogged = 0;
// 1 while asking for the MUTED background trailer: IMDb is left out where it
// cannot be muted (trailer_source_imdb_mute).
static int sourceChanges = 0;
static const char *trailerSource(int k, int *which) {
  const CatItem *ci = cat_item(idx);
  TrailerCandidates c;
  const char *u = NULL;
  int q = 0, aj = trailer_source_setting(), tz = trailer_source_tizen();
  TrailerDecision d;
  memset(&c, 0, sizeof c);
  if (which) *which = 0;
  if (ci && ci->imdb[0]) {
    c.apple = appleDeadIdx == idx ? NULL : trailer_apple_url(ci->imdb);
    c.appleAnswered = appleDeadIdx == idx || trailer_apple_answered(ci->imdb);
    // IMDb also on Samsung when the build has a way to ask (#136):
    // MP4 straight in the app's <video>, before the YouTube iframe.
    if ((!tz || trailer_source_imdb_tizen()) && (!sourceChanges || trailer_source_imdb_mute())) {
      c.imdb = trailer_imdb_url(ci->imdb, NULL);
      c.imdbAnswered = trailer_imdb_answered(ci->imdb);
    } else c.imdbAnswered = 1;
  } else c.appleAnswered = c.imdbAnswered = 1;   // without an id there is nothing to wait for
#ifdef __EMSCRIPTEN__
  if (k >= 0 && k < extras_n_trailers() && extras_trailer_yt(k)[0]) c.youtube = extras_trailer_yt(k);
  else if (extras_n_trailers() > 0 && extras_trailer_yt(0)[0]) c.youtube = extras_trailer_yt(0);
#else
  (void)k;
#endif
  c.youtubeAnswered = !extras_loading();
  d = trailer_source_choose(aj, tz, &c, &u, &q);
  if (d == TRF_OPENS) { if (which) *which = q; return u; }
  if (d == TRF_NONE && !trailerNoSourceLogged && !sourceChanges) {
    trailerNoSourceLogged = 1;
    printf("[trailer] detail: no trailer (setting %d, apple %s, imdb %s, youtube %s)\n", aj,
           c.apple ? "has" : c.appleAnswered ? "no" : "?",
           tz && !trailer_source_imdb_tizen() ? "n/a" : c.imdb ? "has" : c.imdbAnswered ? "no" : "?",
           !tz ? "n/a" : c.youtube ? "has" : "no");
    fflush(stdout);
  }
  return NULL;
}
// The URL that source `qual` has for the title right now, or NULL. It is the
// next rung of the background's deadline (detail_update): there the order
// has already been decided, it only remains to know whether that source has
// anything to play.
#ifdef __EMSCRIPTEN__
static const char *trailerUrlDaSource(int which) {
  const CatItem *ci = cat_item(idx);
  switch (which) {
    case TRF_APPLE: return ci && ci->imdb[0] ? trailer_apple_url(ci->imdb) : NULL;
    case TRF_IMDB:  return ci && ci->imdb[0] && trailer_source_imdb_tizen() ? trailer_imdb_url(ci->imdb, NULL) : NULL;
    case TRF_YOUTUBE:
      return extras_n_trailers() > 0 && extras_trailer_yt(0)[0] ? extras_trailer_yt(0) : NULL;
    default: return NULL;
  }
}
#endif
static int season = 0;            // CHOSEN season (not the focused one)
// Rest of the focus on the seasons row, to switch season when STOPPING on a
// pill instead of at every pill passed through.
// Episode the season tab POINTS to. The episode row's scroll uses this index
// while the focus is on the seasons row — before, switching season dragged the
// FOCUS to the episode, and with that the D-pad left the tabs row: it was not
// possible to get past the second season.
static int    epAnchor = 0;
// Comments: 0 = of the SERIES, 1 = of the EPISODE. It is the selector the
// reference puts under "Avaliações do Trakt". On a movie it does not exist and
// is pinned to 0.
static int commentEp = 0;
// THE COMMENTS' EPISODE: the last one the focus stepped on in the episode row
// (season/number), 0 while the focus has not been through there. The owner
// (20/09/2026): "nao ta seguindo o episodio selecionado" — episodeTarget() only
// reads the focus WHILE it is in the row; going down to the cards the focus
// has already left there and the logic fell back on "retomar"/"proximo", which
// is another episode.
static int withEpT = 0, withEpE = 0;
// See anchorNoTarget.
static int anchorManual, anchorT, anchorE;
static unsigned anchorRev;
static int tabInfo = 0;              // aba de informacao escolhida

// THE TWO SECTIONS THAT ONLY LOAD WHEN SOMEONE ENTERS THEM.
//
// serieaud costs 1 request of the series' /stats PLUS 1 per episode (ceiling
// 24); seriefrases costs 2 (one SPARQL on Wikidata, one Wikiquote parse).
// Neither can go out when the page opens: most visits to a title never scroll
// down to here, and whoever just wants to press "Reproduzir" would pay 25
// round trips for nothing. The discipline is the one the comments section
// already has for EPISODE comments (extras.h): the content that costs is only
// requested — and only DRAWN — when the person chooses to see it.
//
// "Choosing to see" here is the FOCUS ENTERING the section, and not it
// appearing on screen. The difference matters because on this page there is
// no free scrolling: the scroll chases the focused section, so the section
// below stays half visible the whole time the focus is on the one above.
// Firing on visibility would make the 25 requests just because someone is
// looking at the tabs.
//
// Until it is entered, the section shows the HEADER (title + provenance + the
// cost) and nothing more. It is not decoration: the two modules draw "no data"
// with an empty list and no thread in flight, and that sentence would be a LIE
// before the first request — the app would be saying the title has no quotes
// without ever having asked.
static int audIsOpen;         // the season opened below has already been requested
static int audTempIsOpen = -1;// NUMBER of the season that audIsOpen describes
// Last season NUMBER the page showed. It serves two things at once: closing
// the audience when the choice changes and keeping the pill grid of the
// "Avaliações" tab on the SAME season as the charts.
static int audTempView = -1;
static int phrasesIsOpen;
// Height MEASURED on the last draw. The two modules only say how much they
// occupied AFTER drawing (it is each panel's return value), and the stacking
// needs the number beforehand. One frame of delay is the price, and it only
// shows on the two state changes that exist (header -> loading -> ready),
// never per frame: the quotes section is the last in the document (it only
// moves docEnd) and the audience one only changes height with the focus INSIDE
// it, where the scroll already aims at its top, which does not move.
static float audAlt[3] = { 380.0f, 402.0f, 484.0f }, phrasesAlt = 520.0f;
// HEIGHT FLOOR OF EACH BAND, and it is not cosmetic — it is what prevents the
// one serious defect that height-measured-on-the-last-draw can cause.
//
// MEASURED in the capture (tests/detail_sections_shot.sh, 1920x1080): with the
// whole season in hand the arc takes 380, the radar 402 and the fingerprint
// 484. The three are dominated by fixed constants of the module (the chart box
// measures 210, 200 and 200) — what varies with the content is a few footer
// lines, and always UPWARD.
//
// THE DEFECT THIS FIXES showed up in the capture of the "loading" state: in the
// frame where the band switches from empty to full, the stacking still uses the
// previous frame's height (~140, that of the empty notice) and the RADAR'S
// HEADER was drawn OVER the arc curve. It is the same accident the Trakt
// section already had against the cast avatars, and a single frame of it is
// enough for the person to see two overlapping texts when entering the section.
//
// With the floor, the empty band RESERVES the space the chart will occupy —
// which is the same discipline as the episode and cast skeletons in this file
// ("occupies exactly the final coordinates, so the response only fills in and
// does not shift the page"). The measurement can only make the band GROW.
static const float AUD_FLOOR[3] = { 380.0f, 402.0f, 484.0f };
// 1 when row `r` is one of the three audience bands. Becomes an index into
// audAlt with `r - SEC_AUD_ARC`.
#define EH_AUD(r) ((r) >= SEC_AUD_ARC && (r) <= SEC_AUD_DIGITAL)

// The four web sections, with the top of the GROUP in document coordinates —
// and not a stack of summed heights, which was the Apple TV app's model. The
// positions are fixed because on the web they are too: the document has a
// known size and scrolling only changes how much of it you see.
// THE AUDIENCE IS THREE ROWS AND NOT ONE, and this came from the capture, not
// from the design: the three charts stacked measure ~1290 px and the screen is
// 1080. This page's scroll chases the TOP of the focused row (33% of the usable
// height) and nothing else — inside a row the D-pad only moves horizontally.
// With the three in a single row, the radar and the fingerprint were BELOW THE
// FOLD with no way to reach them: a reachable section whose greater part was
// unreachable. Three rows give the D-pad the missing step, and each descent
// brings the next one to the same 33%. It is also the grammar of the rest of
// the page: one focusable row per band.
//
// SEC_AUDIENCIA and SEC_PHRASES came in LATER and their position in the enum is
// not arbitrary: the enum order IS the D-pad order and the movie's stacking
// order (recomputeLayout walks 0..N_SECTIONS). Audience sits right below the
// tabs slot because it is the continuation of what the "Avaliações" tab
// starts — numbers for this season.
//
// FRASES MOVED UP ABOVE "Detalhes do Filme" on 16/09, at the owner's request
// looking at the running screen: "quotes pode ser pra cima do movie details".
// It had been put LAST with the argument of being the only section that holds
// for both types and the only one whose source is neither Trakt nor TMDB —
// provenance, which is an architect's criterion and not that of whoever is
// watching. Read the other way the argument flips: a famous line is about the
// MOVIE, and "Detalhes do Filme" is the technical sheet, the natural footer of
// any title page. A technical sheet does not deserve to come before a
// memorable line.
//
// The SERIES order does not change with this: that path stacks section by
// section with an explicit topSec in recomputeLayout, and SEC_DETAILS does
// not even exist there.
typedef enum { SEC_SEASONS, SEC_EPISODES, SEC_TABS_INFO, SEC_CAST,
               SEC_AUD_ARC, SEC_AUD_RADAR, SEC_AUD_DIGITAL,
               SEC_TRAILERS, SEC_RELATED, SEC_COMMENTS,
               SEC_STUDIOS, SEC_PHRASES, SEC_DETAILS } KindSection;
static int isBar(int r) { return onePg() && (r == SEC_SEASONS || r == SEC_TABS_INFO); }
// Defined further on, together with the rest of the catalog queries; declared
// here because recomputeLayout, headerOf and nRatable, all above it,
// need to tell series from movie.
static int ehSeries(void);
static int outsideDaTabMovie(int r);   // 1.6.24 movie tabs, see pgTabsMovie
static int pgTabsMovie(void);
// 1.6.1 CLEAN EPISODE CARDS (Settings > Title page): a 16:9 picture with
// nothing on it, number + name and runtime + ratings BELOW it, four to a row
// instead of three. The synopsis comes up over the picture of the focused
// card only. Off = the 640x414 card with all the text over the still.
static int epClean(void)       { return settings_ep_thin(); }
// In the 2.0 page they are smaller still: the seasons and the episodes have to
// fit together in the band under the title's text.
static float epW(void)         { return epClean() ? (onePg() ? 400.0f * ONE_PG_K : 480.0f) : NV_DETP_EP_W; }
static float epThumbH(void)    { return epClean() ? (onePg() ? 225.0f * ONE_PG_K : 270.0f) : NV_DETP_EP_THUMB_H; }
static float epH(void)         { return epClean() ? (onePg() ? 225.0f * ONE_PG_K + 86.0f : 366.0f) : NV_DETP_EP_H; }
static float epStep(void)     { return epClean() ? (onePg() ? 400.0f * ONE_PG_K + 26.0f : 508.0f) : NV_DETP_EP_STEP; }
static float seasonH(void)    { return onePg() ? BAR_H : NV_DETP_TEMP_H; }
static float heightCabComments(void);
static int seasonEm(int c);
static int epAbsolute(int c);
static int epVisible(void);
static float baseDaTabActive(void);
// THE SEASON CHOSEN ON THE PAGE, translated to the extras.h index.
//
// These are two different counts and mixing them is the same defect that
// tests/detail_eps.sh guards for the episode row: `temporada` is the position
// of the PILL (0,1,2...) and extras keeps the seasons in the order Trakt
// returned them, without the "Especiais" (extras.c filters `number > 0`). In a
// series with specials the two indices diverge by one, and the chart would come
// out with the right look and the episodes of another season.
//
// Returns -1 when the chosen season is not in the Trakt list — and then the
// audience section does not exist, because there is no episode at all to plot.
static int audTemp(void) {
  int target, t, n = extras_n_seasons();
  if (!ehSeries() || n <= 0) return -1;
  // THE CHARTS' SEASON IS THE "AVALIACOES" TAB'S (owner, 20/09/2026: "ao
  // mexer no rating logo acima do grafico ele tem que mudar junto"). The tab
  // follows the page when the page changes (reconciliation further below) and
  // can move on its own with left/right; the charts follow the tab, which is
  // what sits right above them.
  if (ratSync && ratTemp >= 0 && ratTemp < n) return ratTemp;
  target = seasonEm(season);
  for (t = 0; t < n; t++) if (extras_season_number(t) == target) return t;
  return -1;
}
// Per-episode rating for the CHARTS (the Ratings tab's grid and the Quality
// arc): IMDb's when Settings > Ratings > Chart ratings says IMDb (the default,
// Roro 2026-12-07) and IMDb has one; otherwise Trakt's. `sourceImdb` (optional)
// says which one came back.
static int ratingEpChart(int t, int i, int *sourceImdb) {
  const CatItem *ci = cat_item(idx);
  if (sourceImdb) *sourceImdb = 0;
  if (ci && settings_ratings_chart_imdb()) {
    int n = imdb_ep_rating(ci->imdb, extras_season_number(t), extras_ep_number(t, i));
    if (n > 0) { if (sourceImdb) *sourceImdb = 1; return n; }
  }
  return extras_ep_rating(t, i);
}

// Opens (or switches) the audience for the season of audTemp(). The ratings are
// already in memory; series_audio_open on the same season is cheap.
static void openAudience(void) {
  int t = audTemp();
  const CatItem *ci = cat_item(idx);
  if (ci && ci->imdb[0] && t >= 0) {
    int numbers[EX_EP_MAX], ratings[EX_EP_MAX];
    int i, n = extras_n_eps(t);
    if (n > EX_EP_MAX) n = EX_EP_MAX;
    for (i = 0; i < n; i++) {
      numbers[i] = extras_ep_number(t, i);
      ratings[i]   = extras_ep_rating(t, i);
    }
    series_audio_open(cat_id_source(ci), extras_season_number(t), numbers, ratings, n);
    // IMDb's ratings come in after the panel opened: refreshed every call.
    { int someImdb = 0, fi;
      for (i = 0; i < n; i++) { ratings[i] = ratingEpChart(t, i, &fi); someImdb |= fi; }
      // Asked for IMDb and got none: say so (2 = unavailable, 3 = loading).
      if (!someImdb && settings_ratings_chart_imdb())
        someImdb = imdb_ep_loading(ci->imdb, extras_season_number(t)) ? 3 : 2;
      series_audio_ratings(extras_season_number(t), ratings, n, someImdb); }
    audIsOpen = 1;
    audTempIsOpen = extras_season_number(t);
  }
}
// The comments row is defined together with its drawing, down below, but the
// column count and the item width — which sit up here — need to ask how many
// pills and how many cards it has.
#define WITH_PILL_GAP  16.0f
static const char *WITH_ROT[2];
static const char *labelPillWith(int k);
static int   nPillsWith(void);
static int   nCardsWith(void);
static float widthPillWith(const char *rot);
static int  sectionN(int r);
static float heightSection(int r);

// DOCUMENT LAYOUT, recalculated every frame.
//
// Two different laws, on purpose:
//
// SERIES — ABSOLUTE coordinates measured on the device (NV_DETP_G_*). They do
// not become flow. The comment at detail.h:70 records what happened when
// someone tried to deduce them by summing heights: the scroll hit the ceiling
// too early and the cast row stopped half a screen out of place.
//
// MOVIE — STACKED. The movie sections (Cast, Trailers, Details) have a height
// that depends on content, and there is no device measurement to copy. Here
// the top of each is the sum of what came before, which is how the web really
// behaves: the block that does not exist takes no height.
//
// `topSec` is the top of the GROUP (the header line). The content starts at
// `contentSec`, and it is IT that is the scroll target — the web aims at the
// top of the RAIL, not of the group (focusInList, metaDetailsScreen.js:7936).
static float topSec[N_SECTIONS], contentSec[N_SECTIONS], targetSec[N_SECTIONS];
static float docEnd = NV_DETP_END;

// Section header: only the movie has one. On the series the "Temporadas" label
// is drawn by the old path, and "Elenco" would repeat the "Criador e elenco"
// tab right above (see detail.c:1611).
static const char *headerOf(int r) {
  // TRAILERS IS THE EXCEPTION on the series (#123): the row came in stacked
  // below the audience bands and there is no tab above it saying what it is.
  if (ehSeries()) return r == SEC_TRAILERS ? "Trailers" : NULL;
  // Movie tabs: a one-section tab is already named by its tab ("Cast" under
  // "Cast & Crew" said it twice). Details keeps its headers: it gathers several.
  if (pgTabsMovie() && (r == SEC_CAST || r == SEC_TRAILERS || r == SEC_RELATED))
    return NULL;
  switch (r) {
    case SEC_CAST:   return "Cast";
    case SEC_TRAILERS:     return "Trailers";
    case SEC_RELATED: return "Recommendations";
    // No section header: the section itself already opens with "trakt Comentários"
    // and the subtitle "Avaliações do Trakt". With both, TWO titles came out
    // stacked saying the same thing.
    case SEC_COMMENTS:  return NULL;
    // On the series the title comes out INSIDE the section (desenhaEstudios),
    // because its sections do not carry a header — same reason as the "trakt
    // Comentarios".
    case SEC_STUDIOS:     return "Studios";
    case SEC_DETAILS:     return "Movie details";
    // The two below carry their own title INSIDE the panel (the modules draw
    // "Arco de qualidade"/"Frases" with the provenance line right below, which
    // is the part that cannot be separated from the title). An external header
    // would be the same name twice, as already happened with the comments.
    case SEC_AUD_ARC:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_PHRASES:       return NULL;
    default:           return NULL;
  }
}

// THE SEASON TAB IS A FILTER AGAIN. Issue #35.
//
// The list was SINGLE (all seasons joined, sorted) and the tab only took the
// focus to that season's first episode. The reason for that was the delay:
// switching tabs requested the season from the network. That reason NO LONGER
// EXISTS — desc_episodes ignores the season number and brings the whole
// series in a single request ("A lista agora e UNICA e cobre todas as
// temporadas, entao ter qualquer episodio deste titulo ja basta"). With
// everything in memory, filtering the row is VIEW work: no network, no
// rebuild, no delay to bring it back.
//
// What the reporter describes is the side effect that was left: in a
// three-season series the row showed twelve cards in a row and moving right
// from T1E4 fell onto T2E1 without the tab saying anything. The tab became
// decoration.
//
// COLUMN IS RELATIVE, cat_episode() is ABSOLUTE. Everyone who reads the row
// goes through epAbsolute(); whoever counts, through epVisible().
static int epAbsolute(int c) {
  int target = seasonEm(season), n = cat_n_episodes(idx), i, j = 0;
  if (c < 0) return -1;
  // Without a season list there is no possible filter: the row is the raw list.
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nSeasons < 1) return c < n ? c : -1; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idx, i);
    if (e && e->season == target && j++ == c) return i;
  }
  return -1;
}

static int epVisible(void) {
  int target = seasonEm(season), n = cat_n_episodes(idx), i, q = 0;
  if (n < 1) return 0;
  { const CatItem *ci = cat_item(idx);
    if (!ci || ci->nSeasons < 1) return n; }
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idx, i);
    if (e && e->season == target) q++;
  }
  return q;
}

// Switching tabs now RESTARTS the row, because it started showing something
// else. The anchor stops being a position in the middle of the joined list and
// is always the beginning.
static void snapEpisodes(void) {
  float y = contentSec[SEC_EPISODES] - scrollY - 14.0f;
  app_snap_area(0, y, NV_SCREEN_W, NV_SCREEN_H - y);
}
// THE CHOSEN TAB CHANGES IN ONE GO (2.0.3, filmed by Roro on the C4): what was under
// the bar fades into what comes, and the page is stacked again in the same frame.
// Stacked only in the next one, a frame showed every section of Details piled up at
// the top, and Recommendations over the tabs.
static void recomputeLayout(void);
static void syncColumns(void);
static void snapBelow(float y) { app_snap_area(0, y, NV_SCREEN_W, NV_SCREEN_H - y); }
static void snapRatings(void) {   // another season in the grid and in its chart
  snapBelow((focus.row == SEC_AUD_ARC || onePg() ? contentSec[focus.row] : NV_DETP_EL_Y + 30.0f) - scrollY);
}
static void setTab(int c) {
  if (c == tabInfo) return;
  snapBelow((onePg() || !ehSeries() ? contentSec[SEC_TABS_INFO] : NV_DETP_TAB_Y)
            - scrollY + NV_DETP_TAB_H + 12.0f);
  tabInfo = c;
  syncColumns();
  recomputeLayout();
}
static void goToSeason(int c, int moveFocus) {
  // The tabs remember it too: Back and then Down used to land on the old tab, and
  // that alone changed the season back.
  focus.columnRemembered[SEC_SEASONS] = c;
  epAnchor = 0;
  focus.columnRemembered[SEC_EPISODES] = 0;
  if (moveFocus && epVisible() > 0) { focus.row = SEC_EPISODES; focus.column = 0; }
}

// Movie with no cast yet, with the meta in flight. It is the only case in
// which an empty section takes up height (see recomputeLayout) and gets a
// skeleton.
static int castLoading(void) {
  const CatItem *ci = cat_item(idx);
  return !ehSeries() && !outsideDaTabMovie(SEC_CAST) &&
         ci && ci->nCast == 0 && desc_episodes_loading(idx);
}

// Same idea for the movie's RECOMMENDATIONS: the section exists and is empty
// because Trakt has not responded yet, not because there is nothing to show.
// Without this the page reserved zero height and the whole block was born out
// of nothing when the response arrived, pushing what was below under the
// remote control.
static void drawSkeletonRelated(float y, float a);

static int relatedLoading(void) {
  return !ehSeries() && !outsideDaTabMovie(SEC_RELATED) &&
         extras_n_related() == 0 && extras_loading();
}

// THE GROUPS OF THE 2.0 PAGE. The seasons and their episodes are one group, the
// tab bar and what the chosen tab shows are another, and every other section is a
// group of its own. contentSec stays "where the section is drawn in the document";
// groupTop is where its group starts and rowWin where on screen that start has to
// be while the row has the focus: ONE_PG_TOP, or higher for a group too tall to
// fit under it. The bars (seasons, tabs) never lift the page, so walking along
// the tabs does not make it jump with each one's height.
static float groupTop[N_SECTIONS], rowWin[N_SECTIONS];
static float winTop = 652.0f, velWin;
static float restBar = ONE_PG_REST_EPS;   // where the first names stand at rest, one of the two
static float buttonsK = 1.0f;    // the buttons are on the screen: they leave for a row in focus
static float tabsK;              // and the text comes down to the names, into their place
static int   dropNow;            // the page opens in its place at rest, without gliding there
// How much of the way down the title's text is: 1 = at rest, 0 = a row has the focus.
static float heroDrop(void) {
  float low = onePg() ? anim_clamp(-scrollY / ONE_PG_DROP, 0.0f, 1.2f) : 0.0f;
  return low * (ONE_PG_REST_BTN - ONE_PG_BTN) + tabsK * ONE_PG_NEAR * (1.0f - fminf(low, 1.0f));
}

static float barAwake(int r) {
  return level >= 1 && focus.row >= 0 && focus.row < N_SECTIONS && groupTop[focus.row] == groupTop[r] ? 1.0f : 0.0f;
}
static int tabWithoutSlot(void);   // Details: its sections stack below the bar
static int sectionHere(int r) {   // takes a place, even if it is still loading
  if (sectionN(r) > 0) return 1;
  if (r == SEC_CAST && castLoading()) return 1;
  if (r == SEC_RELATED && relatedLoading()) return 1;
  if (!ehSeries()) return 0;
  if (r == SEC_SEASONS || r == SEC_EPISODES)
    return cat_n_episodes(idx) == 0 && desc_episodes_loading(idx);
  // The tab's own slot: it also says "nothing here" when the tab is empty.
  return r == SEC_CAST && sectionN(SEC_TABS_INFO) > 0 && !tabWithoutSlot();
}
// No seasons above them: a film, or a series nobody lists the episodes of.
static int tabsFirst(void) {
  return groupTop[SEC_TABS_INFO] <= ONE_PG_TOP + 0.5f && !sectionHere(SEC_SEASONS);
}

static void layoutOne(void) {
  float top = ONE_PG_TOP, h = 0.0f;
  int r, k, prev = -1, first = 0;
  for (r = 0; r < N_SECTIONS; r++) {
    int joins = prev >= 0 && ((prev == SEC_SEASONS && r == SEC_EPISODES) || prev == SEC_TABS_INFO);
    contentSec[r] = topSec[r] = groupTop[r] = top;
    rowWin[r] = ONE_PG_TOP;
    if (!sectionHere(r)) continue;
    if (!joins && prev >= 0) {
      // The tab names stand whole at the foot of the screen under the episodes, as
      // the next row's name does on Home; a full gap left only their tops showing.
      if (prev == SEC_EPISODES && r == SEC_TABS_INFO) top = fminf(top + h + 10.0f, 1030.0f);
      else top += h + 40.0f > ONE_PG_PITCH ? h + 40.0f : ONE_PG_PITCH;
      h = 0.0f; first = r;
    } else if (prev < 0) first = r;
    if (joins) h += prev == SEC_SEASONS ? 14.0f : 26.0f;
    if (headerOf(r)) h += NV_DETF_CAB_H + NV_DETF_CAB_GAP;
    topSec[r] = groupTop[r] = top;
    contentSec[r] = top + h;
    h += (r == SEC_CAST && ehSeries()) ? baseDaTabActive() - NV_DETP_EL_Y : heightSection(r);
    for (k = first; k <= r; k++) {
      float w = ONE_PG_BOTTOM - h;
      if (k == SEC_SEASONS || k == SEC_TABS_INFO) continue;
      rowWin[k] = w > ONE_PG_TOP ? ONE_PG_TOP : w < 150.0f ? 150.0f : w;
    }
    prev = r;
  }
  docEnd = top + h + NV_SCREEN_H;
}

static void recomputeLayout(void) {
  int r;
  if (onePg()) { layoutOne(); return; }
  if (ehSeries()) {
    // The first four come from ABSOLUTE MEASUREMENT on the reference; they are not
    // a stacking. The ones below (comments) are. They sit after the cast, whose
    // height is known.
    static const float G[N_SECTIONS] = {
      NV_DETP_G_TEMP, NV_DETP_G_EP, NV_DETP_G_TABS, NV_DETP_G_CAST, 0, 0
    };
    float y;
    for (r = 0; r < N_SECTIONS; r++) {
      topSec[r] = contentSec[r] = G[r];
      targetSec[r] = (r == SEC_TABS_INFO) ? NV_DETP_TARGET_TABS
                                        : NV_DETP_TARGET_ROW;
    }
    docEnd = NV_DETP_END;
    // TRAKT SECTION ON THE SERIES: stacked below the cast, as in the reference.
    // It was the "falta a secao do trakt na de series" — it existed only on
    // movies.
    //
    // The base of the CAST comes from the SERIES measurements, not from
    // NV_DETF_EL_ALT (193), which is the height of the MOVIE's cast row — that
    // is what I used before and why the Trakt section landed ON TOP of the
    // avatars.
    //
    // The stacking is: top of the row (EL_Y) + avatar + the gap to the name +
    // the gap from the name to the role + the role line. Plus ONE line of
    // slack because a long name wraps onto two ("Geneva Robertson-Dworet" in
    // the owner's own capture) and pushes the role down.
    y = baseDaTabActive() + NV_DETP_EL_GAP_TRAKT;
    // THE THREE AUDIENCE BANDS come before the comments, stacked by the same
    // rule: they are born where the active tab ends and push what comes after.
    // Height from the last draw (see audAlt), because each chart only says how
    // much it occupied after being drawn.
    for (r = SEC_AUD_ARC; r <= SEC_AUD_DIGITAL; r++) {
      topSec[r] = contentSec[r] = y;
      if (sectionN(r) <= 0) continue;
      y += heightSection(r) + NV_DETF_SEC_GAP;
      { float end_pos = y + NV_DETF_PAD_END - NV_DETF_SEC_GAP;
        if (end_pos > docEnd) docEnd = end_pos; }
    }
    // TRAILERS ON THE SERIES (#123), in the position the enum already gave them
    // (after the audience, before the comments — the D-pad order). With a
    // header, as on the movie: the top of the group is the title line, the
    // content below.
    topSec[SEC_TRAILERS] = contentSec[SEC_TRAILERS] = y;
    if (sectionN(SEC_TRAILERS) > 0) {
      contentSec[SEC_TRAILERS] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
      y = contentSec[SEC_TRAILERS] + heightSection(SEC_TRAILERS) + NV_DETF_SEC_GAP;
      { float end_pos = y + NV_DETF_PAD_END - NV_DETF_SEC_GAP;
        if (end_pos > docEnd) docEnd = end_pos; }
    }
    topSec[SEC_COMMENTS] = contentSec[SEC_COMMENTS] = y;
    if (sectionN(SEC_COMMENTS) > 0) {
      y += heightSection(SEC_COMMENTS) + NV_DETF_SEC_GAP;
      float end_pos = y + NV_DETF_PAD_END - NV_DETF_SEC_GAP;
      if (end_pos > docEnd) docEnd = end_pos;
    }
    // Studios/networks stack AFTER the comments, as on the web
    // (renderCompanySections builds the section at the end of the page body).
    topSec[SEC_STUDIOS] = contentSec[SEC_STUDIOS] = y;
    // STUDIOS STOPPED BEING THE LAST and so started to ADVANCE `y`. Before it
    // only measured its own end for docEnd; with the quotes section below, not
    // advancing here put the two at the same top — the same defect the Trakt
    // section already had against the cast avatars.
    if (sectionN(SEC_STUDIOS) > 0) {
      y += heightSection(SEC_STUDIOS) + NV_DETF_SEC_GAP;
      float end_pos = y + NV_DETF_PAD_END - NV_DETF_SEC_GAP;
      if (end_pos > docEnd) docEnd = end_pos;
    }
    topSec[SEC_PHRASES] = contentSec[SEC_PHRASES] = y;
    if (sectionN(SEC_PHRASES) > 0) {
      float end_pos = y + heightSection(SEC_PHRASES) + NV_DETF_PAD_END;
      if (end_pos > docEnd) docEnd = end_pos;
    }
    return;
  }
  { float y = NV_DETF_HERO_END;
    for (r = 0; r < N_SECTIONS; r++) {
      float h;
      topSec[r] = contentSec[r] = y;
      targetSec[r] = NV_DETP_TARGET_ROW;
      // An absent section takes no height — except the CAST while the movie's meta
      // loads: the row reserves the place and gets the skeleton, so the page
      // does not jump when the actors arrive.
      if (sectionN(r) <= 0 && !(r == SEC_CAST && castLoading()) &&
          !(r == SEC_RELATED && relatedLoading())) continue;
      if (headerOf(r)) {
        contentSec[r] = y + NV_DETF_CAB_H + NV_DETF_CAB_GAP;
        y = contentSec[r];
      }
      h = heightSection(r);
      y += h + NV_DETF_SEC_GAP;
    }
    // REAL end of the document, not the series' 2473: a movie is much shorter and
    // copying that number would let the page scroll far past the end.
    docEnd = y - NV_DETF_SEC_GAP + NV_DETF_PAD_END;
    if (docEnd < NV_SCREEN_H) docEnd = NV_SCREEN_H; }
}

// The tabs are DYNAMIC, as on the web: renderSeriesInsightSection
// (metaDetailsScreen.js:3751) only adds "Mais como este", "Trailer" and
// "Colecao" when the corresponding list has items, and hides the whole bar
// when only one tab is left. The port pinned all four and the last three all
// fell into "Sem informacao para esta aba." — which is exactly what the web
// avoids by not showing the tab.
//
// Here there are two: cast (always) and ratings (when there is a rating).
// Similar and trailer have no source in this port; when they do, they enter
// this table.
typedef enum { TAB_CAST, TAB_RATINGS, TAB_TRAILERS, TAB_RELATED,
               TAB_COLLECTION, TAB_COMMENTS, TAB_DETAILS, TAB_NPINNED } TabInfoId;
// THE LABELS ARE THE DEVICE'S, and not the web's. Read from the bar of the
// series "Furious" on the TCL: "Direção e Elenco | Avaliações | Recomendações
// | Trailer". "Criador e elenco" and "Mais como este" came from NuvioWeb and
// do not exist there.
//
// "Coleção" and "Comentários" stay: they are data this port HAS and that the
// reference bar did not show on that title (it hides tabs without content, and
// the measured series had neither a collection nor comments). Removing both
// would hide what the app already knows how to show.
static const char *TAB_LABEL[TAB_NPINNED] = {
  "Cast & Crew", "Ratings", "Trailers", "Recommendations", "Collection",
  "Comments", "Details"
};

// 1.6 TITLE PAGE AS TABS (Settings > Title page, "Página do título em abas").
// On a series the page used to be one long scroll: episodes, the Cast /
// Ratings / More like this tabs, then audience charts, trailers, comments,
// studios and quotes stacked below. With this on, those stacked sections live
// behind a last "Details" tab, so the page below the episodes only ever shows
// the ONE tab you chose. Nothing is rebuilt: the sections keep their own
// drawing, focus and requests; they just exist (sectionN > 0) only while Details
// is the chosen tab, and they stack from right under the tab bar.
static int pgTabs(void) { return settings_page_tabs() && ehSeries(); }
// 1.6.24 MOVIE PAGE AS TABS (same setting; Roro's pick 2026-12-11). The movie
// page stacked Cast, Trailers, Recommendations, Comments, Studios, Quotes and
// the technical sheet one under another. With the setting on, a tab bar comes
// right under the hero (Cast | Trailers | Recommendations | Comments |
// Details) and only the chosen tab's sections exist (sectionN > 0); the movie's
// own stacking in recomputeLayout then places them right under the bar, with
// their usual headers and drawing. The SEC_CAST slot never swaps content on
// a movie: each tab owns real sections.
static int pgTabsMovie(void) { return settings_page_tabs() && !ehSeries(); }
static int tabIdOf(int c);
static int nLinesDetail(void);
static int tabWithoutSlot(void) { return tabIdOf(tabInfo) == TAB_DETAILS; }
static int tabMovie(int r) {   // the movie tab a section belongs to, -1 none
  switch (r) {
    case SEC_CAST:       return TAB_CAST;
    case SEC_TRAILERS:     return TAB_TRAILERS;
    case SEC_RELATED: return TAB_RELATED;
    case SEC_COMMENTS:  return TAB_COMMENTS;
    case SEC_STUDIOS: case SEC_PHRASES: case SEC_DETAILS: return TAB_DETAILS;
    default:               return -1;
  }
}
static int outsideDaTabMovie(int r) {
  int a = tabMovie(r);
  return pgTabsMovie() && a >= 0 && tabIdOf(tabInfo) != a;
}
static int ehSectionDetails(int r) {
  return r == SEC_AUD_ARC || r == SEC_AUD_RADAR || r == SEC_AUD_DIGITAL ||
         r == SEC_TRAILERS || r == SEC_COMMENTS || r == SEC_STUDIOS ||
         r == SEC_PHRASES;
}

// IMDb rating of the open title, 0 when there is none.
static int ratingOf(int i) {
  return imdb_ep_rating_item(cat_item(i));
}
// How many items the Ratings tab has to focus: the seasons, on a series; the
// rating cards, on a movie. It only serves navigation — the drawing already
// knows what to show in each case.
static int nRatable(void) {
  int i, n = 0;
  if (ehSeries() && extras_n_seasons() > 0) return extras_n_seasons();
  for (i = 0; i < EX_NSOURCES; i++) {
    int v = extras_rating(i);
    // The catalog fallback also disappears when the source is turned off —
    // "hide IMDb" means hide the card, not just the mdbList rating.
    if (i == EX_IMDB && settings_mdblist_source(EX_IMDB)) {
      // IMDb's own daily file first (1.6.14), mdbList's copy only without it.
      const CatItem *cx = cat_item(idx);
      int d = cx ? imdb_ep_rating_title(cx->imdb) : 0;
      if (d > 0) v = d; else if (!v) v = ratingOf(idx);
    }
    if (v) n++;
  }
  return n;
}

static int tabAvailable(int id) {
  // MOVIE TABS: a tab is there while its data is there OR still on the way,
  // so the bar does not reshuffle under the remote as answers arrive.
  if (pgTabsMovie()) {
    const CatItem *ci = cat_item(idx);
    switch (id) {
      case TAB_CAST:       return 1;
      case TAB_TRAILERS:     return extras_n_trailers() > 0 || extras_loading();
      case TAB_RELATED: return extras_n_related() > 0 || extras_loading();
      case TAB_COMMENTS:  return extras_n_comments() > 0 || extras_loading();
      case TAB_DETAILS:     return (ci && ci->imdb[0]) || nLinesDetail() > 0 ||
                                    extras_n_studios() > 0;
      default:               return 0;
    }
  }
  switch (id) {
    case TAB_CAST:       return 1;
    // ONE of the ratings is enough for the tab to be worth it; the card that is
    // missing shows "-", which is what the web does.
    case TAB_RATINGS:   return ratingOf(idx) > 0 || extras_rating_trakt() > 0;
    case TAB_RELATED: return extras_n_related() > 0;
    case TAB_COLLECTION:      return extras_n_collection() > 1;
    // No comments tab: in the reference they are a stacked SECTION, and the tabs
    // measured on the TCL are only Direção e Elenco / Avaliações / Recomendações.
    // Leaving both would show the same content in two places.
    case TAB_COMMENTS:  return 0;
    case TAB_DETAILS:     return pgTabs();
    case TAB_TRAILERS:     return 0;   // series: trailers live under Details
    default:               return 0;
  }
}
// Translates the visible position `c` to the tab id.
static int tabIdOf(int c) {
  for (int id = 0, v = 0; id < TAB_NPINNED; id++)
    if (tabAvailable(id) && v++ == c) return id;
  return TAB_CAST;
}
static int nTabsInfo(void) {
  int n = 0;
  for (int id = 0; id < TAB_NPINNED; id++) if (tabAvailable(id)) n++;
  return n;
}


static int  sectionN(int r);
static int  sectionColumns(int r);
static int  seasonEm(int c);
static float widthSeason(int c);
static float widthTabInfo(int i);
static float barWide(int r, int c);
static int   epSpotWanted(void);

// NULL when unknown — not a fallback list. The fixed lists that used to be here
// existed so the app could run with just a loose folder of images, but the
// price was a REAL title with no loaded name showing up called "Ruptura" or
// "Silo", indistinguishable from real data. Whoever draws omits what comes back
// NULL.
static const char *titleOf(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->title_text[0]) ? c->title_text : NULL;
}
static const char *genreOf(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->genre_name[0]) ? c->genre_name : NULL;
}
// Empty when unknown. The fallback list that used to be here stamped
// "2025 · 1 h 54 min" on a title whose metadata had not yet arrived — INVENTED
// year and duration, in the hero's meta line, next to real data. splitMeta
// already handles an empty string and returns the two empty fields; whoever
// draws omits each of them.
static const char *sheetOf(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->meta[0]) ? c->meta : "";
}
static const char *synopsisOf(int i) {
  const CatItem *c = cat_item(i);
  return (c && c->synopsis[0]) ? c->synopsis : NULL;
}
// THE ART THE DETAIL OPENED WITH IS THE ART UNTIL IT CLOSES.
//
// Owner's request (19/09): "a arte ta boa quando abre o filme, nao tem
// necessidade nenhuma de trocar; alem de ficar feio tudo atualizando o tempo
// todo". What was swapping: discovery enriches the OPEN title on a thread (TMDB
// id, localized title, logo in the configured language, w1280 backdrop) and
// writes it into the CatItem — and the detail, reading cat_item() every frame,
// redrew with the new logo a few seconds after opening, and with a new
// background when the catalog brought only the poster. From the couch that is
// the art "reloading".
//
// Freeze: on open, the url of the background and the logo is saved; while open,
// those are used. The enrichment keeps happening and stays in the catalog —
// the next opening, and the home, already see the localized logo. With no logo
// at all on open, whatever arrives gets in (empty is not "good art").
static char artPinned[512], logoFixed[512], logoCatalogFixed[512];
static int  artPinnedPoster;

static const char *logoOf(int i) {
  const CatItem *c = cat_item(i);
  if (i == idx && logoFixed[0]) return logoFixed;
  if (i == idx) {
    const char *u = hero_art_logo_session(c);
    if (u) {
      snprintf(logoFixed, sizeof logoFixed, "%s", u);
      if (c && c->logo[0])
        snprintf(logoCatalogFixed, sizeof logoCatalogFixed, "%s", c->logo);
    }
    return u;
  }
  // THE CATALOG KEEPS THE LOGO AT `original`, which on TMDB is 4127 px wide for
  // a drawing of at most 1000 (NV_DETW_LOGO_MAXW). Same as the background: the
  // one who knows the size of the drawing is the one who draws, so the policy
  // stays in hero_art.c and the catalog url does not change.
  if (c && c->logo[0]) return hero_art_url_logo(c->logo);
  return NULL;
}
static const char *artOfLive(int i);
static const char *artOf(int i) {
  // "TROCAR ARTE" OPEN (#142): the page shows the already-loaded preview of the
  // focused thumbnail — it is what makes Cor viva and the veil follow the
  // choice before OK, with no path of its own.
  if (i == idx) { const char *pv = art_swap_preview_bg(); if (pv) return pv; }
  // Frozen, BUT NOT STUCK ON A 404: the chosen source's url may be virtual
  // (TMDB/Trakt by id, art_fallback.h) and only after the download is it known
  // whether it exists. If it failed, release it and choose again (falls to the
  // next one).
  if (i == idx && artPinned[0] && !tex_failed(artPinned)) return artPinned;
  { const char *u = artOfLive(i);
    if (i == idx && u) snprintf(artPinned, sizeof artPinned, "%s", u);
    return u; }
}
static const char *artOfLive(int i) {
  const CatItem *c = cat_item(i);
  // A detail must never inherit the art of another catalog position. When the
  // title's own backdrop is missing, the renderer shows the neutral state and
  // preserves the layout, awaiting a possible enrichment of the same item.
  // FULL SCREEN ASKS FOR THE LARGE ART. The backdrop stored in the catalog was
  // sized for the CARD (the TMDB path comes in as w1280); drawing that at 1920
  // enlarges it 1.5x. hero_art_url steps up to the large version of the same
  // art and, when there is no background at all and the title has an IMDb id,
  // builds the metahub url — which is a real background instead of the
  // stretched poster.
  // THE SOURCE IS THE HIGHLIGHT'S RULE (hero_art_url_highlight): with "Destaque
  // com outra arte" off it is the card's photo; on, the same one the home's
  // highlight showed — opening the title does not change the photo in either.
  if (c && (c->backdrop[0] || c->imdb[0])) {
    const char *big = hero_art_url_highlight(c, settings_hero_source(),
                                               settings_hero_art_different());
    if (big) return big;
  }
  // The title's own poster is the safe fallback. The drawing treats it as
  // contained art, not as a 16:9 cover, to preserve faces, lettering and
  // proportion.
  if (c && c->poster[0]) return c->poster;
  return NULL;
}

static int artDetailEhPoster(int i) {
  const CatItem *c = cat_item(i);
  // Frozen together with the art: the response describes the stored url, not
  // what the enrichment may have put in the catalog afterwards.
  if (i == idx && art_swap_preview_bg()) return 0;   // preview: always background
  if (i == idx && artPinned[0]) return artPinnedPoster;
  { int r = c && !c->backdrop[0] && c->poster[0];
    if (i == idx) artPinnedPoster = r;
    return r; }
}

// The picture behind the open page, for the player to go on with it (2.0). NULL
// when the page is of another title or has no landscape art.
const char *detail_art(const char *imdb) {
  if (!is_open || !imdb || !imdb[0] || strcmp(imdb, idxImdb) || !artPinned[0] || artPinnedPoster) return NULL;
  return artPinned;
}

static void drawArtDetail(GfxRect target, GLuint tex, const char *art_img,
                               int poster, float alpha, float pg) {
  if (!tex) {
    gfx_color(target, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, alpha);
    return;
  }
  gfx_tex_aspect_current = tex_aspect(art_img);
  if (!poster && onePg()) {
    // Home's own shade over the same art: opening a title changes nothing in the
    // picture. The "Background darkening" setting still scales it.
    float soft = 1.0f - settings_detail_veil();
    float vid = trailerFade > 0.005f && trailer_is_open() && !pageFull() ? trailerFade : 0.0f;
    if (vid > 0.0f) gfx_hole(target);
    if (vid < 0.995f) {
      gfx_drift(settings_art_drift());
      gfx_rect(target, tex, GFX_HERO_FULL, soft, 0, 1.0f, 0.0f, 0, 0, 0, alpha * (1.0f - vid));
      gfx_drift(0);
    }
    if (vid > 0.0f)
      gfx_rect(target, 0, GFX_HERO_FULL, soft, 1.0f, 1.0f, 0.0f, 0, 0, 0,
               alpha * vid * (1.0f - 0.85f * anim_smooth(trailerCopy)));
  } else if (!poster) {
    // uFoco = vignette strength: falls with the scroll (pg) and with the
    // "Escurecimento do fundo" setting (0 = clean art).
    float veil = (1.0f - pg) * settings_detail_veil();
    // TRAILER PLAYING BEHIND THE CANVAS: opens the hole, the art fades out over
    // it (trailerFade) and the vignette stays as a veil with alpha, so the text
    // keeps resting on the same darkness. Fallback poster does not enter here:
    // the hole is the whole area, and the contained poster does not cover it.
    if (trailerFade > 0.005f && trailer_is_open() && !pageFull()) {
      gfx_hole(target);
      if (trailerFade < 0.995f)
      {
        gfx_drift(settings_art_drift());
        gfx_rect(target, tex, GFX_DETAIL, veil, 0, 0, 0.0f, 0, 0, 0, alpha * (1.0f - trailerFade));
        gfx_drift(0);
      }
      // In cinema mode the text block left: the veil leaves with it (stays at 15%,
      // so the small corner logo does not float over a bright scene).
      gfx_rect(target, 0, GFX_DETAIL, veil * (1.0f - 0.85f * anim_smooth(trailerCopy)), 1.0f, 0, 0.0f, 0, 0, 0, alpha * trailerFade);
    } else
    {
      gfx_drift(settings_art_drift());
      gfx_rect(target, tex, GFX_DETAIL, veil, 0, 0, 0.0f, 0, 0, 0, alpha);
      gfx_drift(0);
    }
  } else {
    float ap = gfx_tex_aspect_current > 0.05f ? gfx_tex_aspect_current : (2.0f / 3.0f);
    float h = target.h * 0.90f, w = h * ap, maxW = target.w * 0.42f;
    if (w > maxW) { w = maxW; h = w / ap; }
    GfxRect r = { target.x + target.w - w - 72.0f,
                  target.y + (target.h - h) * 0.5f, w, h };
    gfx_rect(r, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_current = 0.0f;
}
static int ehSeries(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  if (ci->kind[0]) return strcmp(ci->kind, "series") == 0;
  return cat_n_episodes(idx) > 0;
}

static float smooth(float x) {
  x = anim_clamp(x, 0.0f, 1.0f);
  return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
}
static float phase2(void) { return smooth((t - 0.45f) / 0.55f); }

// The embedded Inter only has Regular, Medium and Bold, and the page asks for
// 500, 600 and 800 at sizes (32, 26, 21) that only exist in Regular in text.c's
// table — which is another agent's file in this session. Thickening by
// redrawing the same line with sub-pixel offsets is what is left, and it is
// what rasterizers call "faux bold": it costs a single texture, because the
// line comes from the cache.
static void txt_weight(TxtLine l, float x, float y, float a, float thickness) {
  txt_draw_alpha(l, x, y, a);
  if (thickness > 0.05f) txt_draw_alpha(l, x + thickness * 0.5f, y, a);
  if (thickness > 0.9f)  txt_draw_alpha(l, x + thickness, y, a);
}

// THE TRAIL: titles opened FROM a title page (More like this, a collection, an
// actor's credit, a studio's list). Back used to leave the whole chain at once
// and land on the Home or the Library, however deep the person was; now it
// returns to the page before, on the card it was left from.
#define TRAIL_MAX 8
typedef struct {
  CatItem copy;
  int level, button, row, column, season, epAnchor, tabInfo, relFocus, commentEp;
  int remembered[N_SECTIONS];
  float scrollSec[N_SECTIONS], scrollY, winTop;
  int person, personFocus, personLine;   // the filmography sheet was up
  long personTmdb;
  char personName[120], personPhoto[260];
  int seeAll;                            // left through a studio's "See all"
} Trail;
static Trail trail[TRAIL_MAX];
static int nTrail;
static int popping;       // the next detail_open is a return, not a new step
static int replacing;     // the next one is the same title, better identified
static long personTmdb;
static char personNameSeed[120], personPhotoSeed[260];
static int epBorn;       // frames left in which the episode row goes straight to its place
static RevealArt revHero; // full-screen art that was not in memory yet

static int nButtons(void);
static void openPerson(long tmdb, const char *name_str, const char *photo) {
  if (name_str != personNameSeed) snprintf(personNameSeed, sizeof personNameSeed, "%s", name_str);
  if (photo != personPhotoSeed) snprintf(personPhotoSeed, sizeof personPhotoSeed, "%s", photo);
  personTmdb = tmdb;
  person_request(tmdb, personNameSeed, personPhotoSeed);
  personIsOpen = 1; personFocus = 0; personLine = 0;
}

static void trailPush(int seeAll) {
  Trail *p;
  const CatItem *ci = cat_item(idx);
  int same = ci && !strcmp(ci->imdb, idxImdb);
  if (!idxImdb[0] || (!same && !idxHasCopy)) return;
  if (nTrail == TRAIL_MAX) {
    memmove(trail, trail + 1, sizeof trail[0] * (TRAIL_MAX - 1));
    nTrail--;
  }
  p = &trail[nTrail++];
  p->copy = same ? *ci : idxCopy;
  p->level = level; p->button = button;
  p->row = focus.row; p->column = focus.column;
  p->season = season; p->epAnchor = epAnchor;
  p->tabInfo = tabInfo; p->relFocus = relFocus; p->commentEp = commentEp;
  memcpy(p->remembered, focus.columnRemembered, sizeof p->remembered);
  memcpy(p->scrollSec, scrollSec, sizeof p->scrollSec);
  p->scrollY = scrollY; p->winTop = winTop;
  p->person = personIsOpen; p->personFocus = personFocus; p->personLine = personLine;
  p->personTmdb = personTmdb;
  snprintf(p->personName, sizeof p->personName, "%s", personNameSeed);
  snprintf(p->personPhoto, sizeof p->personPhoto, "%s", personPhotoSeed);
  p->seeAll = seeAll;
}

static int trailPop(void) {
  static Trail p;
  HomeItem it;
  const CatItem *ci;
  int i;
  if (nTrail < 1) return 0;
  p = trail[--nTrail];
  i = cat_index_by_imdb(p.copy.imdb);
  if (i < 0) i = cat_append(&p.copy);
  ci = cat_item(i);
  if (!ci) return 0;
  memset(&it, 0, sizeof it);
  it.idx_ = i;
  it.rect = (GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  it.art_img = ci->backdrop[0] ? ci->backdrop : ci->poster;
  it.title_text = ci->title_text; it.genre_name = ci->genre_name; it.meta = ci->meta;
  popping = 1;
  detail_open(&it);
  popping = 0;
  season = p.season; epAnchor = p.epAnchor;
  tabInfo = p.tabInfo; relFocus = p.relFocus; commentEp = p.commentEp;
  for (i = 0; i < 8; i++) tabSelA[i] = i == tabInfo ? 1.0f : 0.0f;
  button = p.button < nButtons() ? p.button : 0;
  // tabInfo decides how many columns the tab row has: count again with it.
  for (i = 0; i < N_SECTIONS; i++) focus.nColumns[i] = sectionColumns(i);
  memcpy(focus.columnRemembered, p.remembered, sizeof p.remembered);
  // A section still waiting for the network has nothing to stand on: then the
  // page opens at its top, and never jumps later under the person's thumb.
  if (p.level > 0 && p.row >= 0 && p.row < N_SECTIONS && sectionColumns(p.row) > 0) {
    int c = p.column < sectionColumns(p.row) ? p.column : sectionColumns(p.row) - 1;
    const CatEp *ep;
    level = p.level; focus.row = p.row; focus.column = c; pg = 1.0f;
    memcpy(scrollSec, p.scrollSec, sizeof p.scrollSec);
    scrollY = p.scrollY; winTop = p.winTop; dropNow = 0;
    buttonsK = 0.0f; tabsK = !epSpotWanted();
    barK[SEC_SEASONS] = barAwake(SEC_SEASONS); barK[SEC_TABS_INFO] = barAwake(SEC_TABS_INFO);
    if (c < N_ITEMS) animFocus[p.row][c] = 1.0f;
    ep = p.row == SEC_EPISODES ? cat_episode(idx, epAbsolute(c)) : NULL;
    if (ep) { withEpT = ep->season; withEpE = ep->episode2; }
  }
  if (p.person) {
    openPerson(p.personTmdb, p.personName, p.personPhoto);
    personFocus = p.personFocus; personLine = p.personLine;
  }
  printf("[detail] back to %s\n", idxImdb); fflush(stdout);
  return 1;
}

// Back at the top of the page.
static void leavePage(void) {
  if (nTrail > 0 && !(trail[nTrail - 1].seeAll && see_all_is_open()) && trailPop()) return;
  // Back to a page with the same picture: see detail_open.
  if (onePg() && app_snap_screen()) t = 0.0f;
  leaving = 1;
}

// A studio's "See all" is closing: back to the title it was opened from.
int detail_return_from_see_all(void) {
  if (is_open || nTrail < 1 || !trail[nTrail - 1].seeAll) return 0;
  app_snap_screen();
  return trailPop();
}
// The open title is about to be opened again under its real id.
void detail_replace_next(void) { replacing = is_open && !leaving; }
void detail_forget_trail(void) { nTrail = 0; }
const char *detail_imdb(void) { return is_open && !leaving ? idxImdb : ""; }

void detail_open(const HomeItem *it) {
  int chain = is_open && !leaving, faded = 0;
  { const CatItem *c0 = cat_item(it->idx_);
    int same = c0 && !strcmp(c0->imdb, idxImdb);
    // ONE PICTURE ACROSS SCREENS: Home's logo and picture are already where this
    // page puts them. Fading the photograph of the screen out keeps them still
    // and changes only the text and the row. Growing out of the card, as the
    // other layout does, emptied the screen first and brought it all back.
    if (is_open || onePg()) faded = app_snap_screen();
    if (!popping) {
      if (!chain) { if (!see_all_is_open()) nTrail = 0; }
      else if (!same && !replacing) trailPush(0);
    }
    replacing = 0; }
  drawT = drawE = 0;
  milestone("detail_abrir");
  // THE PREVIOUS TITLE MAY HAVE LEFT A THREAD IN FLIGHT. Switching title from
  // inside (an actor credit, a "Mais como este") reopens this screen without
  // going through the closing, and without this the old series' requests kept
  // going out to a page nobody is looking at anymore. The two modules stop at
  // the next episode boundary and discard the rest; series_audio_open/
  // series_quotes_open clear the mark by themselves.
  series_audio_close();
  series_quotes_close();
  art_swap_close();
  audIsOpen = 0; audTempIsOpen = -1; audTempView = -1; phrasesIsOpen = 0;
  item = *it;
  okOpened = okkey_opening(); okDownEm = 0;
  is_open = 1; leaving = 0; level = 0; button = 0; askedDates[0] = 0;
  // From one title page to another there is no Home to grow out of: starting at
  // zero showed whatever screen is underneath for a few frames in between.
  t = chain || popping || faded ? 1.0f : 0.0f;
  memset(&revHero, 0, sizeof revHero);
  epBorn = 4;
  pg = 0.0f; scrollY = 0.0f; velY = 0.0f; winTop = ONE_PG_TOP; velWin = 0.0f; epSpotA = 0.0f; tabInfo = 0;
  restK = logoK = 1.0f; spotK = 0.0f; glideSettle = 4; personIsOpen = 0;
  dropNow = chain || popping;      // from Home the logo starts where Home had it
  buttonsK = 1.0f; tabsK = 0.0f;
  memset(barK, 0, sizeof barK);
  for (int k = 0; k < 16; k++) lineFocusA[k] = 1.0f;
  relFocus = 0; pedOpen = -1; ratTemp = 0; ratSync = 0;
  trailer_close(); trailerSince = 0; trailerTried = 0; trailerFade = 0.0f; fullK = 0.0f; fullBack = 0;
  trailerStage = 0; trailerDeadline = 0;
  trailerNoSourceLogged = 0;
  buttonTrailerRequest = 0; buttonPlayingSince = 0; appleDeadIdx = -1; noTrailerUntil = 0; noTrailerBecause[0] = 0; ytReleasedEm = 0;
  trailerCopy = 0.0f; trailerCopyHidden = 0;
  idx = it->idx_;
  // Collections and grids open the detail directly, without going through
  // openTitle in app.c. The alias must exist before the extras and episode
  // requests.
  { const CatItem *ci = cat_item(idx);
    if (ci) {
      CatItem edit = *ci;
      if (series_alias_apply(&edit)) cat_update_item(idx, &edit);
    } }
  revisedView = cat_revision();
  // Saves identity and copy BEFORE any republishing. See revalidateIdx.
  artPinned[0] = logoFixed[0] = logoCatalogFixed[0] = 0;
  artPinnedPoster = 0;   // arte nova por abertura
  { const CatItem *ci0 = cat_item(idx);
    idxImdb[0] = 0; idxHasCopy = 0;
    if (ci0) {
      snprintf(idxImdb, sizeof idxImdb, "%s", ci0->imdb);
      idxCopy = *ci0; idxHasCopy = 1;
    } }
  { const CatItem *ci0 = cat_item(idx);
    hero_art_logo_session_start(ci0); }
  // Trakt rating, comments and related. Requested at OPENING and not in the
  // drawing: the tabs only appear after the data arrives, and requesting in the
  // drawing would make the tab bar pop up with the title already on screen.
  //
  // NO `if (imdb[0])`: a title with no id also goes through extras_request, which
  // is what zeroes what the previous title published (issue #60, see extras.c).
  { const CatItem *ci = cat_item(idx);
    extrasSeries = ehSeries();
    extras_request(cat_id_source(ci), extrasSeries,
                 ci && !ci->imdbSource[0] ? ci->tmdb : 0);
    // Requesting now is what leaves the trailer ready when the page settles.
    // Apple on both targets; IMDb on LG and, on Samsung, only through the
    // recommendations service (the API requires a Referer, which the browser
    // does not let you set, and its CORS only accepts imdb.com — #136).
    if (trailer_supported() && ci && ci->imdb[0]) {
      trailer_apple_request(ci->imdb, ci->title_text, ci->meta, ehSeries());
      if (!trailer_source_tizen() || trailer_source_imdb_tizen()) trailer_imdb_request_kind(ci->imdb, ehSeries());
    }
  }
  // The marked tab must be the one of the "Continuar assistindo" season, not
  // that of the series' first episode. Issue #43: opening through the row with
  // S2E2 in progress the tab always lit up "Temporada 1" (the first episode
  // loaded) — and the owner, going down to the episode row, saw the column
  // ZEROED by goToSeason (comment there: "trocar de aba REINICIA a
  // fileira"), which pushed the focus back to the season on display — which,
  // since the tab had been the wrong one, was 1, and he read that as
  // "voltou para T1E1". The root is the same in both: nothing here asked about
  // progress.
  //
  // Same priority as the "Retomar" button (see episodeTarget, served in
  // episodioPadrao): the local progress in CatItem, which already arrives with
  // the title — without depending on /shows/<id>/progress/watched, which has
  // not responded yet at this instant.
  season = 0;
  epAnchor = 0;
  withEpT = withEpE = 0;
  { const CatItem *ci0 = cat_item(idx);
    int t = 0, e = 0, found = 0;
    if (ci0 && ci0->progress > 0 && ci0->progress < 90 &&
        ci0->season > 0 && ci0->episode2 > 0) {
      t = series_alias_monster_card_season(ci0) ? 1 : ci0->season;
      e = ci0->episode2; found = 1;
    } else {
      const CatEp *e0 = cat_episode(idx, 0);
      if (e0) { t = e0->season; e = e0->episode2; found = 1; }
    }
    if (found && ci0) {
      int k, n = cat_n_episodes(idx), i, col = 0, foundCol = -1;
      for (k = 0; k < ci0->nSeasons; k++)
        if (ci0->seasons[k] == t) { season = k; break; }
      for (i = 0; i < n; i++) {
        const CatEp *ep = cat_episode(idx, i);
        if (!ep || ep->season != t) continue;
        if (ep->episode2 == e) { foundCol = col; break; }
        col++;
      }
      if (foundCol >= 0) epAnchor = foundCol;
    }
    if (ci0 && ci0->seasonSource > 0 &&
        !series_alias_monster_card_season(ci0) &&
        !(ci0->progress > 0 && ci0->progress < 90)) {
      season = ci0->seasonSource - 1;
      for (int k = 0; k < ci0->nSeasons; k++)
        if (ci0->seasons[k] == ci0->seasonSource) { season = k; break; }
      epAnchor = 0;
    } }
  int cols[N_SECTIONS]; for (int i = 0; i < N_SECTIONS; i++) cols[i] = sectionColumns(i);
  focus_start(&focus, N_SECTIONS, cols);
  // WITHOUT THIS, going down from the hero (foco.coluna = 0, row further down)
  // and switching tabs (goToSeason) rewrite the two values above with zero
  // before the user touches anything — columnRemembered is the MEMORY that
  // focus_move consults when entering a row (focus.c:26), and it is born zeroed
  // by focus_start's memset. Seeding it here is the only way for the page to
  // remember where the progress was.
  focus.columnRemembered[SEC_SEASONS] = season;
  focus.columnRemembered[SEC_EPISODES]  = epAnchor;
  anchorManual = anchorT = anchorE = 0; anchorRev = prog_revision();
  memset(animFocus, 0, sizeof animFocus);
  memset(scrollSec, 0, sizeof scrollSec); memset(velSec, 0, sizeof velSec);
  memset(revEp, 0, sizeof revEp); memset(revRel, 0, sizeof revRel);
}

int detail_is_open(void) { return is_open; }

// 0..1 of how much the detail has already taken over the screen. The home reads
// this to LOWER the rows while it comes in: it is the movement the owner
// describes as "so os posters descem". It stays here and not in a shared
// variable because the spring that produces it is the same as the drawing's —
// two different clocks would mismatch.
float detail_progress(void) { return is_open ? smooth(t) : 0.0f; }

// Season and episode IN FOCUS, for whoever is going to request a source.
//
// Without this addons_fetch received only the series' imdb and pinned ":1:1" —
// and that is why the sources were always those of episode 1, whichever was
// chosen. Returns 0 when the focus is not on the episode row; in that case the
// caller falls back to the first episode of the season on display, which is
// what the screen shows above.
// WHERE THE OWNER STOPPED, or where he should start.
//
// Three sources, in this order:
//   1. the episode IN FOCUS, when it is on the episode row — there the choice
//      is explicit and beats any history;
//   2. the episode IN PROGRESS (Trakt progress in the CatItem itself), which is
//      the "Retomar";
//   3. the FIRST UNWATCHED, sweeping the seasons in order with the
//      /shows/<id>/progress/watched that extras.c already reads — the
//      "Proximo".
//
// The comment that existed here said the native catalog "nao guarda quais
// episodios ja foram vistos". It really does not, but extras_ep_watched() has
// known since the per-episode rating panel was built — the claim went stale
// and the button kept pointing at T1E1 on a series already started, which is
// what the owner reported.
//
// THE NEWEST LOCAL RECORD OF THIS SERIES (progress.c), cached by the
// progress revision because episodeTarget runs every frame for the label.
static int progLocalDaSeries(const CatItem *ci, ProgLog *out) {
  static char id[64]; static unsigned rev; static int profile, has;
  static ProgLog r;
  char now[64];
  if (!ci || !ci->imdb[0]) return 0;
  prog_content_id(now, sizeof now, ci->imdb, NULL, NULL);
  if (!now[0]) return 0;
  unsigned v = prog_revision();
  if (strcmp(now, id) || v != rev || profile != profiles_active() || !id[0]) {
    snprintf(id, sizeof id, "%s", now); rev = v; profile = profiles_active(); has = 0;
    ProgLog *rs = calloc(PROG_MAX, sizeof *rs);
    if (rs) {
      int n = prog_read(rs, PROG_MAX);   // newest first
      for (int i = 0; i < n; i++)
        if (!strcmp(rs[i].contentId, id)) { r = rs[i]; has = 1; break; }
      free(rs);
    }
  }
  if (has && out) *out = r;
  return has;
}

// The episode after S<t>E<e> in the episode list (specials left out), or 0.
// In order, not "first unwatched": on a rewatch every episode is already
// watched, and finishing S5E22 still means S5E23 is next.
static int episodeFollowing(int t, int e, int *ot, int *oe) {
  int bt = 0, be = 0;
  for (int i = 0; i < cat_n_episodes(idx); i++) {
    const CatEp *ep = cat_episode(idx, i);
    if (!ep || ep->season < 1 || ep->episode2 < 1) continue;
    if (ep->season < t || (ep->season == t && ep->episode2 <= e)) continue;
    if (!bt || ep->season < bt || (ep->season == bt && ep->episode2 < be)) {
      bt = ep->season; be = ep->episode2;
    }
  }
  if (!bt) return 0;
  *ot = bt; *oe = be;
  return 1;
}

// `origem` (optional) returns 1 = focus, 2 = resume, 3 = next, 0 = first.
static int drawingButtons;
static int episodeTarget(int *temp, int *epis, int *origin) {
  const CatItem *ci = cat_item(idx);
  const CatEp *ep = NULL;
  if (origin) *origin = 0;

  // Only while the focus is IN the row. Back goes to the buttons (level 0) and
  // leaves focus.row where it was: the button said a bare "Resume" and played
  // the episode the focus had passed over, not the one half watched.
  // Nor for the button itself in the 2.0 page: it leaves the screen when the focus
  // enters the row, and changing its words then moved the rest on the way out.
  if (level > 0 && focus.row == SEC_EPISODES && !drawingButtons)
    ep = cat_episode(idx, epAbsolute(focus.column));
  if (ep) {
    if (temp) *temp = ep->season;
    if (epis) *epis = ep->episode2;
    if (origin) *origin = 1;
    return 1;
  }
  // WHAT WAS JUST WATCHED ON THIS TV. The page's item may be a Continue
  // watching card, which the local progress never rewrites, and Trakt's
  // progress was read when the page opened: after finishing S5E22 both still
  // said S5E22 (Roro, 1.5.69). A local record at least as new as the item
  // wins: finished = the next episode, in progress = resume it.
  { ProgLog r;
    if (progLocalDaSeries(ci, &r) && r.season > 0 && r.episode2 > 0 &&
        r.lastWatchedMs >= ci->resumedMs) {
      int t, e;
      if (prog_done(&r) && episodeFollowing(r.season, r.episode2, &t, &e)) {
        if (temp) *temp = t;
        if (epis) *epis = e;
        if (origin) *origin = 3;
        return 1;
      }
      if (prog_progress(&r)) {
        if (temp) *temp = r.season;
        if (epis) *epis = r.episode2;
        if (origin) *origin = 2;
        return 1;
      }
    } }
  // In progress: the "Continuar assistindo" item carries season and episode.
  if (ci && ci->progress > 0 && ci->progress < 90 && ci->season > 0 && ci->episode2 > 0 &&
      !extras_ep_watched(ci->season, ci->episode2)) {
    if (temp) *temp = ci->season;
    if (epis) *epis = ci->episode2;
    if (origin) *origin = 2;
    return 1;
  }
  // An arc card opens that arc's season, even if the main series' progress
  // has not yet arrived from Trakt.
  if (ci && ci->seasonSource > 0) {
    int seasonOfCard = series_alias_monster_card_season(ci) ? 1 : ci->seasonSource;
    const CatEp *first = NULL;
    for (int i = 0; i < cat_n_episodes(idx); i++) {
      const CatEp *candidate = cat_episode(idx, i);
      if (!candidate || candidate->season != seasonOfCard) continue;
      if (!first) first = candidate;
      if (!extras_ep_watched(candidate->season, candidate->episode2)) {
        if (temp) *temp = candidate->season;
        if (epis) *epis = candidate->episode2;
        return 1;
      }
    }
    if (first) {
      if (temp) *temp = first->season;
      if (epis) *epis = first->episode2;
      return 1;
    }
    if (temp) *temp = seasonOfCard;
    if (epis) *epis = 1;
    return 1;
  }
  // A Continue watching "up next" card names the next episode itself, already
  // in the addon's numbering (Trakt's own next_episode below may be in
  // Trakt's numbering for anime).
  if (ci && ci->resumeFollowing && ci->season > 0 && ci->episode2 > 0) {
    if (temp) *temp = ci->season;
    if (epis) *epis = ci->episode2;
    if (origin) *origin = 3;
    return 1;
  }
  // First unwatched. Only holds when Trakt has already responded; with no data
  // at all extras_n_seasons() is 0 and it falls on the first episode, as
  // before.
  { int t, e;
    if (extras_next_episode(&t, &e)) {
      if (temp) *temp = t;
      if (epis) *epis = e;
      if (origin) *origin = 3;
      return 1;
    }
  }
  { int t, i, nt = extras_progress_ready() ? extras_n_seasons() : 0;
    for (t = 0; t < nt; t++) {
      int tn = extras_season_number(t), ne = extras_n_eps(t);
      for (i = 0; i < ne; i++) {
        int en = extras_ep_number(t, i);
        if (en > 0 && !extras_ep_watched(tn, en)) {
          if (temp) *temp = tn;
          if (epis) *epis = en;
          if (origin) *origin = 3;
          return 1;
        }
      }
    } }
  // THE FIRST OF THE SEASON ON DISPLAY, which is what the note above promises —
  // with the joined list this was the first episode of the SERIES, whichever
  // tab was open.
  ep = cat_episode(idx, epAbsolute(0));
  if (!ep) return 0;
  if (temp) *temp = ep->season;
  if (epis) *epis = ep->episode2;
  return 1;
}

// Episode the COMMENTS follow: the last one the focus stepped on; before the
// focus goes through the row, the same target as the play button.
static int episodeOfComments(int *temp, int *epis) {
  if (focus.row != SEC_EPISODES && withEpT > 0 && withEpE > 0) {
    *temp = withEpT; *epis = withEpE; return 1;
  }
  return episodeTarget(temp, epis, NULL);
}

// THE SEASON TABS AND THE EPISODE ROW OPEN ON THE EPISODE THE BUTTON NAMES.
// The opening only knew the item's own in-progress episode; an "up next" card,
// a finished episode or Trakt's next episode (which arrives later) left the
// row on S1E1 (Roro, 1.5.69). Re-anchors whenever the target changes, until
// the person walks into the tabs or the row themselves; finishing an episode
// here (new local progress) lets it follow again.
static void anchorNoTarget(void) {
  const CatItem *ci = cat_item(idx);
  int t = 0, e = 0, of = 0;
  if (!ci || !ehSeries() || ci->nSeasons < 1) return;
  if (level >= 1 && (focus.row == SEC_SEASONS || focus.row == SEC_EPISODES)) { anchorManual = 1; return; }
  { unsigned v = prog_revision();
    if (v != anchorRev) { anchorRev = v; anchorManual = 0; anchorT = anchorE = 0; withEpT = withEpE = 0; } }
  if (anchorManual || withEpT > 0) return;
  if (!episodeTarget(&t, &e, &of) || of < 2 || t < 1 || e < 1) return;
  if (t == anchorT && e == anchorE) return;
  int k, tab = -1, col = 0, found = -1;
  for (k = 0; k < ci->nSeasons; k++) if (ci->seasons[k] == t) { tab = k; break; }
  if (tab < 0) return;
  for (int i = 0; i < cat_n_episodes(idx); i++) {
    const CatEp *ep = cat_episode(idx, i);
    if (!ep || ep->season != t) continue;
    if (ep->episode2 == e) { found = col; break; }
    col++;
  }
  if (found < 0) return;   // that season's episodes are not here yet
  anchorT = t; anchorE = e;
  if (season != tab) snapEpisodes();
  season = tab; epAnchor = found;
  focus.columnRemembered[SEC_SEASONS] = tab;
  focus.columnRemembered[SEC_EPISODES] = found;
}

int detail_ep_focus(int *temp, int *epis) {
  if (!is_open) return 0;
  // The shuffle pick holds for the play request it armed: several app.c
  // paths ask in the same flow (source id, subtitles, player). The next key on
  // this page drops it (detail_event).
  if (drawT > 0 && drawE > 0) {
    *temp = drawT; *epis = drawE;
    return 1;
  }
  return episodeTarget(temp, epis, NULL);
}

int detail_settled(void) {
  return is_open && !leaving && t > 0.985f && level == 0;
}

// Backdrop rectangle IN THIS frame and the opacity it comes out with. One
// calculation, used by detail_covers_screen and by detail_draw — if the two
// diverge, the home disappears a frame before the art covers and the screen
// flickers.
static void backdropRect(GfxRect *r, float *opac) {
  float s = smooth(t);
  GfxRect of;
  home_hero_rect(&of.x, &of.y, &of.w, &of.h);
  r->x = of.x + (0.0f - of.x) * s;
  r->y = of.y + (0.0f - of.y) * s;
  r->w = of.w + (NV_SCREEN_W - of.w) * s;
  r->h = of.h + (NV_SCREEN_H - of.h) * s;
  // Rises FAST (s*3, not s): the art underneath is the same, so the ramp only
  // swaps the hero's vignette for the detail's.
  *opac = anim_clamp(s * 3.0f, 0.0f, 1.0f);
}

int detail_covers_screen(void) {
  // The backdrop is FULL-BLEED: as soon as it finishes growing, not a pixel of
  // the previous screen is left. Drawing the home underneath cost a whole frame
  // of fill for nothing — measured at 42 ms in the worst frame.
  //
  // THE CONDITION WAS `smooth(t) > 0.995`, which is only true at t > 0.83: the
  // home kept being drawn for 83% of the opening, and that window is where the
  // jank measured on the device was (clr=38.3ms with an idle CPU — GPU drowned
  // in fill, home + flat background + backdrop, three full-screen layers or
  // more).
  //
  // Now the question is the right one: has the backdrop rectangle already
  // reached the four edges AND is it already opaque? With the hero full screen
  // it is born practically the size of the screen, so the answer comes at
  // t ~ 0.13 — the home leaves six times earlier. When the origin does NOT
  // cover (hero as a strip, or the detail opened from search), the calculation
  // answers `no` and the home keeps being drawn: that is why this is a coverage
  // measure and not a new threshold on `t`.
  if (!is_open) return 0;
  { GfxRect r; float opac;
    backdropRect(&r, &opac);
    if (opac < 0.999f) return 0;
    return r.x <= 0.5f && r.y <= 0.5f &&
           r.x + r.w >= NV_SCREEN_W - 0.5f && r.y + r.h >= NV_SCREEN_H - 0.5f;
  }
}

// --- "Detalhes do Filme" table ----------------------------------------------
//
// One row per field WITH A VALUE. An empty field does not become a row with a
// dash: it disappears. This is the same rule drawRatings already uses for
// a source with no rating, and it is what stops the table from becoming a
// half-filled form when TMDB does not have the data.
typedef struct { const char *key2; char value[168]; } LineDet;

// "111" -> "1h 51m"; "47" -> "47min". O TMDB manda minutos crus.
static void durationText(int min, char *dst, size_t size) {
  if (min <= 0) { dst[0] = 0; return; }
  if (min < 60) { snprintf(dst, size, "%dmin", min); return; }
  if (min % 60) snprintf(dst, size, "%dh %dmin", min / 60, min % 60);
  else          snprintf(dst, size, "%dh", min / 60);
}

static int buildDetails(LineDet *o, int max) {
  int n = 0;
  const CatItem *ci = cat_item(idx);
  const char *v;

  #define DET_PUTS(K, S) do {                                   \
    if ((n) < (max) && (S) && (S)[0]) {                        \
      o[n].key2 = (K);                                        \
      snprintf(o[n].value, sizeof o[n].value, "%s", (S));      \
      n++;                                                     \
    } } while (0)

  DET_PUTS("Status", extras_sheet_status());
  { char dt[48]; desc_data_long(extras_sheet_release(), dt, sizeof dt);
    DET_PUTS("Release", dt); }
  { char d[32]; durationText(extras_sheet_duration(), d, sizeof d);
    DET_PUTS("Runtime", d); }
  // Rating: the one from the TMDB sheet is the good one. The catalog's serves as
  // a fallback, and since the hard-coded "14" left discovery.c it only has a
  // value when it came from the catalog file, which is real data.
  v = extras_sheet_rating();
  if (!v || !v[0]) v = (ci && ci->age_rating[0]) ? ci->age_rating : NULL;
  DET_PUTS("Rating", v);
  // Country: the full TMDB list when there is one; otherwise the single one that
  // Cinemeta gives.
  v = extras_sheet_countries();
  if (!v || !v[0]) v = (ci && ci->country[0]) ? ci->country : NULL;
  DET_PUTS("Country", v);
  DET_PUTS("Direção", (ci && ci->direction[0]) ? ci->direction : NULL);

  #undef DET_PUTS
  return n;
}

static int nLinesDetail(void) {
  LineDet l[NV_DETF_DET_MAXL];
  return buildDetails(l, NV_DETF_DET_MAXL);
}

// Height of a section's CONTENT (without the header). Serves the movie's
// stacking and the culling. Before, each of these numbers lived hard-coded in
// the middle of the drawing, and a new section silently inherited the cast's
// height.
static float heightSection(int r) {
  switch (r) {
    case SEC_SEASONS: return seasonH();
    case SEC_EPISODES:  return epH();
    case SEC_TABS_INFO:  return onePg() ? BAR_H : NV_DETP_TAB_H;
    case SEC_CAST:     return NV_DETF_EL_ALT;
    case SEC_TRAILERS:     return NV_DETF_TR_ALT;
    case SEC_RELATED: return 318.0f + 46.0f;   // cartaz + titulo/ano
    // + the header: without it the next section ("Detalhes do Filme") was
    // stacked using only the cards' height and came out ON TOP of them.
    case SEC_COMMENTS:  return heightCabComments() + WITH_CARD_H;
    // On the series the "Redes e estudios" title comes out INSIDE the section
    // (headerOf returns NULL for it), so the title line enters the height.
    case SEC_STUDIOS:     return EST_CARD_H + (ehSeries() ? EST_TITLE_H : 0.0f);
    case SEC_DETAILS:     return nLinesDetail() * NV_DETF_DET_LINE;
    // The two on-demand ones: the HEADER while nobody has entered (title +
    // provenance + cost, three lines) and the height MEASURED on the last draw
    // after that.
    case SEC_AUD_ARC:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL: {
      int b = r - SEC_AUD_ARC;
      if (!audIsOpen) return CALL_H;
      return audAlt[b] > AUD_FLOOR[b] ? audAlt[b] : AUD_FLOOR[b];
    }
    case SEC_PHRASES:    return phrasesIsOpen ? phrasesAlt : CALL_H;
  }
  return 0.0f;
}

static int sectionN(int r) {
  const CatItem *ci = cat_item(idx);
  if (pgTabs() && ehSectionDetails(r) && tabIdOf(tabInfo) != TAB_DETAILS) return 0;
  if (outsideDaTabMovie(r)) return 0;
  switch (r) {
    case SEC_SEASONS:
      // A movie has no season: the row DISAPPEARS instead of showing tabs that
      // lead nowhere. It is what the web does — `.series-season-row` only
      // exists in the series layout.
      if (!ehSeries()) return 0;
      if (ci && ci->nSeasons > 0)
        return ci->nSeasons < N_ITEMS ? ci->nSeasons : N_ITEMS;
      return 0;
    case SEC_EPISODES: {
      int q = epVisible();
      if (q <= 0) return 0;
      return q < N_ITEMS ? q : N_ITEMS;
    }
    // A single tab = hidden bar, like the web's `tabItems.length > 1`.
    // MOVIES HAVE NO TABS: the movie page stacks the sections with their own
    // header, so the tab bar does not enter. Without this guard the movie ended
    // up with both things at once — the bar AND the headers.
    case SEC_TABS_INFO: {
      int n;
      if (!ehSeries() && !pgTabsMovie()) return 0;
      n = nTabsInfo();
      return n > 1 ? n : 0;
    }
    // THE BOTTOM ROW IS THE CHOSEN TAB, not "the cast". This slot draws the
    // cast, the "Mais como este" posters, the rating cards, the collection or
    // the comments — drawSection swaps the content in place. If the count kept
    // being only the cast's, choosing another tab left the row with the wrong
    // number of columns, and a guard in the event BLOCKED going down to it
    // altogether: you could move the tabs and nothing else.
    //
    // With no cast the section does not exist — there is no reserve. The
    // `N_CAST` that used to sit here as a default filled the row with six
    // demo names even on a title the app does not know who stars in.
    case SEC_CAST: {
      int n;
      if (pgTabsMovie()) {   // the movie's Cast tab is only the cast
        n = (ci && ci->nCast > 0) ? ci->nCast : 0;
        return n < NV_DETF_EL_MAX ? n : NV_DETF_EL_MAX;
      }
      switch (tabIdOf(tabInfo)) {
        case TAB_RATINGS:   n = nRatable();           break;
        case TAB_RELATED: n = extras_n_related(); break;
        case TAB_COLLECTION:      n = extras_n_collection();      break;
        // The comment card is not chosen one by one; what RECEIVES focus is
        // the two pills of the "Série | Episódio" selector. A movie has no
        // episode: a single column is left, so the focus can land on the row and
        // the page scroll to the cards.
        case TAB_COMMENTS:  n = ehSeries() ? 2 : 1; break;
        // Details has no row of its own: its sections stack below the bar.
        case TAB_DETAILS:     n = 0; break;
        default:               n = (ci && ci->nCast > 0) ? ci->nCast : 0;
      }
      return n < NV_DETF_EL_MAX ? n : NV_DETF_EL_MAX;
    }
    // Recommendations and Details only exist on a MOVIE — on the series the same
    // content lives behind the TABS. Trailers exist on both (#123).
    //
    // These last two were exactly what was lost when the tabs were taken off
    // the movie: the data was always there (the log shows "coment=8 rel=12"),
    // but with no tab and no section there was no way to reach it.
    case SEC_TRAILERS:
      return extras_n_trailers();
    case SEC_RELATED: {
      int n;
      if (ehSeries()) return 0;
      n = extras_n_related();
      return n < N_ITEMS ? n : N_ITEMS;
    }
    // A comment is not chosen one by one: ONE column, just so the focus lands and
    // the page scrolls to the cards.
    // COMMENTS EXIST ON BOTH. In the reference the Trakt section is STACKED
    // below the cast row on the series too — it is not a tab. Here it only
    // existed on movies, and on the series it lived behind a tab the reference
    // does not have; the owner saw this as "falta a secao do trakt na de
    // series".
    //
    // Columns: the two pills of the "Série | Episódio" selector on the series;
    // on a movie there is no episode, so a single column is left for the focus
    // to land on.
    case SEC_COMMENTS: {
      int nc = nCardsWith();
      if (nc <= 0 && extras_n_comments() <= 0) return 0;
      return nPillsWith() + nc;
    }
    // Production companies (movie) and networks+companies (series) coming from
    // TMDB. Each logo is a focusable column that opens the entity's browse — the
    // same path as the synthetic TMDB folders of the collections.
    case SEC_STUDIOS: {
      int n = extras_n_studios();
      return n < N_ITEMS ? n : N_ITEMS;
    }
    // The table is ONE focusable column, not one per row: the D-pad goes down to
    // it, it scrolls onto the screen and that is it. Zero columns would make
    // focus_move SKIP it (focus.c:25) and the section would become unreachable
    // — hence also unscrollable.
    case SEC_DETAILS:
      if (ehSeries()) return 0;
      return nLinesDetail() > 0 ? 1 : 0;
    // ONE COLUMN PER EPISODE of the chosen season: it is the selector of the
    // fingerprint panel, which highlights one episode at a time
    // (series_audio_select). The count comes from extras.h and not from the
    // audience module — it has to exist BEFORE the first request, otherwise the
    // section would have zero columns, focus_move would skip over it (focus.c)
    // and the request could never be fired: the section would be unreachable
    // forever because it depends on itself.
    //
    // Without this list the section DOES NOT EXIST, and it is the same
    // condition as "no Trakt": the per-episode ratings and the episode numbers
    // all come from `seasons?extended=episodes,full`. There is no section
    // offered here that cannot work on this installation.
    // THE FIRST BAND IS THE DOOR. It exists as soon as there is an episode list
    // — it is through it that the focus enters and the request goes out. The
    // other two only gain a column AFTER that: while nobody has entered, they
    // have nothing to draw, and a row that receives focus without drawing
    // anything is exactly what this file already avoids in three other places.
    //
    // The ARC and the RADAR are ONE column: the focus lands, the page scrolls to
    // the chart and that is it. The one with a column PER EPISODE is the
    // fingerprint, where the choice changes the footer of raw numbers
    // (series_audio_select).
    case SEC_AUD_ARC:
      return audTemp() >= 0 ? 1 : 0;
    case SEC_AUD_RADAR:
      return (audIsOpen && audTemp() >= 0) ? 1 : 0;
    case SEC_AUD_DIGITAL: {
      int t = audTemp(), n;
      if (!audIsOpen || t < 0) return 0;
      n = extras_n_eps(t);
      return n < N_ITEMS ? n : N_ITEMS;
    }
    // ONE COLUMN ONLY, always, for two reasons that pull the same way:
    //
    //   the quotes are a VERTICAL list (like the "Coleção" tab), so what moves
    //   between them is up/down handled in detail_event, not the column; and
    //
    //   the count CANNOT depend on series_quotes_n(). It is 0 before anyone
    //   enters (nothing was requested) and goes back to 0 on titles with no
    //   Wikiquote page — which are the MAJORITY of series (measured: 2 of 12;
    //   in movies, 11 of 14 have one). If the count dropped to zero after
    //   loading, the section would vanish UNDER the focus that had just entered
    //   it, which is the worst possible outcome for the D-pad.
    //
    // So the section stays, and what answers for emptiness is the drawing: the
    // two panels say, each with its own module's phrase, that the source does
    // not have that title. Emptiness stated is information; a section that
    // disappears is a defect. Even so it does not exist without an IMDb id:
    // without it there is nothing to ask either Wikidata or Wikiquote, and the
    // empty phrase would be about a query that never happened.
    case SEC_PHRASES:
      return (ci && ci->imdb[0]) ? 1 : 0;
  }
  return 0;
}

// The primary button is A SINGLE ONE, and it CHANGES LABEL according to the
// state: "Reproduzir" when it was never opened, "Retomar TxEy" when there is
// progress.
//
// The second button ("Assistir do comeco") came back through issue #46: it
// appears only when there is progress the player would resume — primary
// "Retomar", secondary "do comeco". Without progress it does not exist and the
// row stays as before.
// HOW MANY CIRCULAR ONES, and the answer depends on the type. MEASURED in the
// two captures from the device: the MOVIE ("Ma") has three — more, "already
// watched" eye and trailer — and the SERIES ("Lioness") has TWO, without the
// eye. It makes sense and is not an oversight of the reference: "watched" on a
// series is per episode, and the episode list right below already marks that
// one by one; an eye on the hero would have to mean "the whole series", which
// is not something Trakt keeps per title.
//
// This file drew THREE in both cases.
static int hasStart(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci) return 0;
  // The SAME criterion as the player (player.c: resumePct): saved progress
  // below 90. On a series, only when the target episode is the "Retomar" — with
  // an episode in focus on the row (origem 1) the primary plays THAT episode
  // and there is no resume to undo.
  if (!ehSeries()) return ci->progress > 0 && ci->progress < 90;
  { int t0 = 0, e0 = 0, of = 0;
    return episodeTarget(&t0, &e0, &of) && of == 2; }
}
// THE FIFTH CIRCULAR: "Recomendar a um amigo".
//
// IT ONLY EXISTS IF THE PACKAGE HAS THE SERVICE. Without NUVIO_REC_URL
// compiled in, recommend_active() is 0 and the button does not appear — the
// same rule as the poster's menu item and the Social tab, and for the same
// reason: the owner publishes builds without the URL, and a circular that only
// gives an error is worse than no circular.
//
// And only on movies and series, like the menu item: a channel and an event
// have no stable IMDb for the friend to open on the other side.
static int hasRecommend(void) {
  const CatItem *ci = cat_item(idx);
  if (!recommend_active() || !ci || !ci->imdb[0]) return 0;
  return !strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series");
}
// THE "LEMBRAR-ME" BUTTON, and the two conditions for it to exist.
//
// ONLY ON A SERIES WITH A FUTURE DATE. A series that is ended, cancelled or
// has no announced date gets no button: a "Lembrar-me" with no day to remind
// is exactly the empty promise this work exists not to make.
//
// IT IS A CIRCULAR, and the label is gone. The owner's request after seeing
// the capture of the pill: "aqui ser so o relogio e quando tiver ativo ele
// ficar um verdinho bonito". The old objection to a circular was that there
// was no glyph of its own — that stopped holding when the alarm clock entered
// the art package, and it is the only glyph on the row that MOVES, so from
// 3 m it is the easiest to find, not the hardest.
//
// The STATE is still said in words, and not only in color: with the button in
// focus, the line right above it (the same one that says "Proximo episodio
// T3E9 · em 3 dias") starts saying the name and state of the button. See the
// note in drawReminder: this app has no screen-reader channel, and every
// circular in it is mute — this is the only surface where a name fit without
// pushing the grid measured on the device.
//
// A MOVIE HAS IT UNTIL ITS DIGITAL RELEASE, with or without a known day (Roro,
// 2026-12-25). It is on when the movie is saved, and switching it saves or unsaves:
// see schedule_digital_to_come.
static int isFilm(const CatItem *ci) { return ci && !ehSeries() && !strcmp(ci->kind, "movie"); }
static int hasRemember(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0]) return 0;
  if (isFilm(ci)) return schedule_digital_to_come(ci->imdb, NULL);
  return ehSeries() && schedule_can_remember(ci->imdb);
}
static int reminderOn(const CatItem *ci) {
  if (!ci || !ci->imdb[0]) return 0;
  return isFilm(ci) ? ci->inList : schedule_reminder(ci->imdb);
}
static const char *labelRemember(void) {
  return i18n(reminderOn(cat_item(idx)) ? "Reminder on" : "Remind me");
}
static void askDates(void) {
  const CatItem *ci = cat_item(idx);
  if (!isFilm(ci) || !ci->imdb[0] || !strcmp(askedDates, ci->imdb)) return;
  snprintf(askedDates, sizeof askedDates, "%s", ci->imdb);
  schedule_look_up_movie(ci->imdb, ci->title_text, ci->tmdb, atoi(ci->meta));
}
static void dataCompact(const char *iso, char *dst, size_t n);
// What a movie's reminder waits for: "digital release 14 Feb", without the day while
// nobody knows it. The year only when it could be another one.
static void filmReminds(const CatItem *ci, char *dst, size_t n) {
  char day[12], when[32] = "";
  dst[0] = 0;
  if (!schedule_digital_to_come(ci->imdb, day)) return;
  if (!day[0]) { snprintf(dst, n, "%s", i18n("digital release")); return; }
  dataCompact(day, when, sizeof when);
  if (schedule_days(day) < 300 && strlen(when) > 5) when[strlen(when) - 5] = 0;
  snprintf(dst, n, i18n("digital release %s"), when);
}
// Instant the owner turned the reminder on, so the alarm clock plays through
// in the frame following OK. 0 = there was no toggle in this session.
static Uint32 reminderEm;
// "TROCAR ARTE" (#142): the LAST circular on the row, after recommend. Only
// movies and series with an id — it is the id that stores the choice
// (art_choice.h), and a channel and an event have no backdrop from any source
// to choose.
static int hasArt(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || (!ci->imdb[0] && ci->tmdb <= 0)) return 0;
  return !strcmp(ci->kind, "movie") || !strcmp(ci->kind, "series");
}
// TRAILER BUTTON (1.6, "Botão de trailer"): the LAST circular. Plays the
// title's trailer full screen, muted, with UP for sound (trailer.c). Only where
// the app plays trailers itself and the title has an IMDb id, which is what the
// Apple and IMDb lookups use. Shown before the lookup answers, so the row does
// not grow under the focus; a title without a trailer says so on OK.
static int hasTrailer(void) {
  const CatItem *ci = cat_item(idx);
  if (!ci || strncmp(ci->imdb, "tt", 2)) return 0;
  return trailer_supported();
}
// SHUFFLE (Roro's pick, 2026-12-07; NuvioTV 1.1 has a random episode picker):
// the very last circular, series only. OK plays a random aired episode from the
// start, for the sitcoms that get rewatched in no order. Specials (season 0)
// and episodes that haven't aired yet (the agenda's next one and after) are left out.
static int drawUltT, drawUltE;  // last pick, so two presses differ
static int epDrawable(const CatEp *ep, int nextT, int nextE) {
  if (!ep || ep->season <= 0 || ep->episode2 <= 0) return 0;
  if (nextT > 0 && (ep->season > nextT ||
                    (ep->season == nextT && ep->episode2 >= nextE))) return 0;
  return 1;
}
static void nextNotShown(int *t, int *e) {
  const CatItem *ci = cat_item(idx);
  const AgItem *r = ci ? schedule_log(ci->imdb) : NULL;
  *t = *e = 0;
  if (r && r->dataNext[0] && r->season > 0 && schedule_days(r->dataNext) > 0) {
    *t = r->season; *e = r->episode2;
  }
}
static int nDrawables(void) {
  int i, n = 0, pt, pe;
  nextNotShown(&pt, &pe);
  for (i = 0; i < cat_n_episodes(idx); i++)
    if (epDrawable(cat_episode(idx, i), pt, pe)) n++;
  return n;
}
static int hasDraw(void) {
  return ehSeries() && nDrawables() >= 2;
}
static int draw(void) {
  int i, n, k, pt, pe, try;
  n = nDrawables();
  if (n < 2) return 0;
  nextNotShown(&pt, &pe);
  for (try = 0; try < 4; try++) {
    k = (int)((unsigned)rand() % (unsigned)n);
    for (i = 0; i < cat_n_episodes(idx); i++) {
      const CatEp *ep = cat_episode(idx, i);
      if (!epDrawable(ep, pt, pe)) continue;
      if (k-- == 0) {
        drawT = ep->season; drawE = ep->episode2;
        break;
      }
    }
    if (drawT != drawUltT || drawE != drawUltE) break;
  }
  drawUltT = drawT; drawUltE = drawE;
  return drawT > 0;
}
// SOUND (Roro, 07/12): the very last circular, ONLY while the muted background
// trailer is playing on the page. OK toggles its sound (speaker / crossed
// speaker). Being last, it appearing or going never moves another button.
static int hasSound(void) {
  return trailer_is_open() && !trailer_full() && trailer_sound_available() && trailer_playing();
}
static int nButtonsNoSound(void) {
  return (ehSeries() ? 3 : 4) + (hasStart() ? 1 : 0) + (hasRemember() ? 1 : 0)
         + (hasRecommend() ? 1 : 0) + (hasArt() ? 1 : 0) + (hasTrailer() ? 1 : 0)
         + (hasDraw() ? 1 : 0);
}
static int nButtons(void) {
  return nButtonsNoSound() + (hasSound() ? 1 : 0);
}

// Which ACTION is at position `n` of the row. The actions have fixed numbers
// (0 primary, 1 list, 2 watched, 3 sources, 4 start) because detail_event
// decides by them; what changes with the type is which positions exist.
// Without this translation, on the series the second circular (which is the
// sources one) would fire "mark watched". When hasStart, position 1 is the
// secondary text button and the circulars slide one to the right.
enum { ACTION_PRIMARY = 0, ACTION_LIST = 1, ACTION_WATCHED = 2, ACTION_SOURCES = 3,
       ACTION_START = 4, ACTION_RECOMMEND = 5, ACTION_REMEMBER = 6, ACTION_ART = 7,
       ACTION_TRAILER = 8, ACTION_DRAW = 9, ACTION_SOUND = 10 };
static int actionEm(int n) {
  // FIRST, before any discount: with "Play from beginning" on the row, the n-- below
  // took the main button to -1, and Resume opened the Sources sheet instead of
  // playing.
  if (n <= 0) return ACTION_PRIMARY;
  if (hasSound() && n == nButtonsNoSound()) return ACTION_SOUND;
  if (hasStart()) {
    if (n == 1) return ACTION_START;
    n--;
  }
  // "Lembrar-me" is the SECOND text button, and the discount comes before the
  // count of circulars — for the same reason as hasStart's: without it a
  // circular's position would slip and OK would fire the neighbor's action.
  if (hasRemember()) {
    if (n == 1) return ACTION_REMEMBER;
    n--;
  }
  // RECOMMEND IS THE LAST ON THE ROW and the check comes BEFORE the series
  // jump: with 3 circulars on a series, the last position is n == 3, and the
  // rule below would return 4 — which is ACTION_START, the text button. OK there
  // would open "assistir do comeco" from a send circular.
  // "Trocar arte" comes AFTER recommend, and the count is the same: the last
  // position on the row, before the series jump.
  if (hasDraw() && n == (ehSeries() ? 3 : 4) + (hasRecommend() ? 1 : 0) + (hasArt() ? 1 : 0)
                          + (hasTrailer() ? 1 : 0))
    return ACTION_DRAW;
  if (hasTrailer() && n == (ehSeries() ? 3 : 4) + (hasRecommend() ? 1 : 0) + (hasArt() ? 1 : 0))
    return ACTION_TRAILER;
  if (hasArt() && n == (ehSeries() ? 3 : 4) + (hasRecommend() ? 1 : 0))
    return ACTION_ART;
  if (hasRecommend() && n == (ehSeries() ? 3 : 4)) return ACTION_RECOMMEND;
  if (n >= 2 && ehSeries()) return n + 1;   // serie pula o olho
  return n;
}

// THE FOCUS STAYS ON ITS BUTTON when one that arrives late (a movie's reminder, once
// its release days are known) takes a place before it.
static void holdButton(void) {
  static int ofIdx = -1, at, action;
  if (ofIdx == idx && at == button && actionEm(button) != action)
    for (int i = 0, n = nButtons(); i < n; i++) {
      if (actionEm(i) != action) continue;
      if (i < DET_NBTN_ANIM && button < DET_NBTN_ANIM) {
        float f = focusBtnA[i]; focusBtnA[i] = focusBtnA[button]; focusBtnA[button] = f;
      }
      button = i;
      break;
    }
  ofIdx = idx; at = button; action = actionEm(button);
}

void detail_event(const SDL_Event *e) {
  if (leaving) return;
  if (e->type == SDL_KEYDOWN && okkey_is(okOpened) &&
      (e->key.keysym.sym == SDLK_RETURN || e->key.keysym.sym == SDLK_KP_ENTER)) return;
  if (e->type == SDL_KEYDOWN && drawT) drawT = drawE = 0;
  // FULL-SCREEN TRAILER eats the keyboard: Back closes, the rest is its player's
  // (trailer_player.h). The
  // background autoplay does not go through here — it has no keyboard, the page
  // carries on with its own, and anything that takes the page off the top
  // closes it (detail_update).
  if (trailer_full()) {
    if (e->type == SDL_KEYDOWN) {
      SDL_Keycode kt = e->key.keysym.sym;
      if (kt == SDLK_AC_BACK || kt == SDLK_ESCAPE || kt == SDLK_BACKSPACE || kt == SDLK_DELETE ||
          e->key.keysym.scancode == NV_SCANCODE_BACK) fullBack = 1;
      if (fullBack) return;
    }
    if (trailer_event(e)) return;
  }
  // "TROCAR ARTE" EATS EVERYTHING while open (#142): it is the most recent thing
  // on screen, and its Back closes only it.
  if (art_swap_is_open()) { art_swap_event(e); return; }
  // CINEMA MODE: the first key only brings the text block back (the trailer
  // keeps going); Back closes the trailer and stays on the page.
  // SOUND OF THE BACKGROUND TRAILER (Roro, 07/12): CH+ / CH- / GREEN work
  // anywhere on the page, cinema mode included, without bringing the text back.
  // CH+ is full screen with sound, as on Home (2.0.3); CH- switches the sound here.
  if (e->type == SDL_KEYDOWN && trailer_is_open() && !trailer_full() && trailer_sound_available()) {
    int sc = e->key.keysym.scancode;
    SDL_Keycode kt = e->key.keysym.sym;
    if (sc == NV_SCANCODE_CH_UP || kt == SDLK_PAGEUP) {
      if (!e->key.repeat && trailer_image()) {
        char u[1024];
        snprintf(u, sizeof u, "%s", trailer_source());
        trailerStage = 0; trailerDeadline = 0;
        trailerRequest(u);
      }
      return;
    }
    if (sc == NV_SCANCODE_CH_DOWN || kt == SDLK_PAGEDOWN) {
      if (!e->key.repeat) trailer_set_sound(!trailer_sound());
      return;
    }
  }
  if (trailer_is_open() && !trailer_full() && trailer_key_sound(e)) return;
  if (trailerCopyHidden && e->type == SDL_KEYDOWN && !e->key.repeat) {
    SDL_Keycode kc = e->key.keysym.sym;
    trailerCopyHidden = 0;
    if (kc == SDLK_AC_BACK || kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || kc == SDLK_DELETE ||
        e->key.keysym.scancode == NV_SCANCODE_BACK) trailer_close();
    return;
  }

  // THE WATCHED MENU EATS THE EVENTS. Same rule as the person sheet just
  // below: it is the most recent thing on screen and it is what the person is
  // looking at.
  if (episodes_menu_is_open()) {
    episodes_menu_event(e);
    // "Fontes deste episodio" is the door the long press took from the card:
    // before it, any OK there opened the sources.
    if (episodes_menu_asked_sources()) pedSources = 1;
    return;
  }

  // THE PERSON SHEET eats the events while it is open. It is another screen and
  // not a section of this one: letting the title screen keep responding
  // underneath would make the arrow move two things at once.
  //
  // The `return` at the end of this block is what makes that hold. It already
  // existed, but the brace that opened it ALSO enclosed the two blocks below —
  // the arrows in "Avaliações" and the navigation/OK of "Mais como este" and
  // "Coleção" were inside `if (personIsOpen)` requiring `!personIsOpen`, that
  // is, they never ran. That is why it was impossible to move or open anything
  // in the recommendations: the code was written and unreachable.
  if (personIsOpen) {
    if (e->type != SDL_KEYDOWN) return;
    { int n = person_n_credits();
      switch (e->key.keysym.sym) {
        case SDLK_LEFT:  if (personFocus > 0) personFocus--; return;
        case SDLK_RIGHT: if (personFocus + 1 < n) personFocus++; return;
        case SDLK_UP:
          if (personFocus >= PES_BY_LINE) personFocus -= PES_BY_LINE;
          if (personFocus / PES_BY_LINE < personLine) personLine--;
          return;
        case SDLK_DOWN:
          if (personFocus + PES_BY_LINE < n) personFocus += PES_BY_LINE;
          // A short last row: land on its last title instead of refusing.
          else if (personFocus / PES_BY_LINE < (n - 1) / PES_BY_LINE) personFocus = n - 1;
          // The grid SCROLLS when the focus goes past the second visible row. Two
          // rows fit on screen; the third onward comes in pushing.
          if (personFocus / PES_BY_LINE > personLine + 1) personLine++;
          return;
        case SDLK_AC_BACK: case SDLK_ESCAPE: case SDLK_BACKSPACE: personIsOpen = 0; return;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: {
          // Opens the title, when it is one the catalog already has a meta for.
          // The one who actually switches is the router (app.c) — only the
          // request leaves from here.
          //
          // A credit that is NOT in the catalog opens nothing, on purpose:
          // without meta there are no episodes, cast or source, and an empty
          // detail screen is worse than the button not responding. Fetching
          // meta on demand is separate work.
          const char *id = person_credit_imdb(personFocus);
          int target = id[0] ? cat_index_by_imdb(id) : -1;
          // The sheet stays up until the title opens: Back returns to it (trail).
          if (target >= 0) pedOpen = target;
          // Not in the catalog: fetches the meta and opens it when it arrives. The
          // one who finishes the job is the router, which already follows the
          // result. The credit almost never carries an imdb_id, so the normal
          // path is through the TMDB id.
          else if (id[0]) desc_request_title(id);
          else if (person_credit_tmdb(personFocus) > 0) {
            desc_request_title_tmdb(person_credit_tmdb(personFocus),
                                   person_credit_kind(personFocus));
          }
          return; }
        default: break;
      } }
    if (e->key.keysym.scancode == NV_SCANCODE_BACK) personIsOpen = 0;
    return;
  }
    // The "Mais como este" tab is a VERTICAL LIST inside the cast row. While it
  // is open, up/down move within it instead of switching rows — it is the same
  // as the web, where the list has its own focus.
  // In the per-episode rating panel, left/right switch SEASON.
  if (e->type == SDL_KEYDOWN && focus.row == SEC_CAST && !personIsOpen &&
      tabIdOf(tabInfo) == TAB_RATINGS && ehSeries() &&
      extras_n_seasons() > 0) {
    int nt = extras_n_seasons();
    // The charts below switch along with it, right away, if they were already open.
    if (e->key.keysym.sym == SDLK_RIGHT && ratTemp + 1 < nt) { snapRatings(); ratTemp++; if (audIsOpen) openAudience(); return; }
    if (e->key.keysym.sym == SDLK_LEFT  && ratTemp > 0)      { snapRatings(); ratTemp--; if (audIsOpen) openAudience(); return; }
  }

  // On the episode bars (1.5.108) left/right switch season as well: the bars
  // are where the person is reading, and the grid that owns the choice may be
  // scrolled off the top.
  if (e->type == SDL_KEYDOWN && focus.row == SEC_AUD_ARC && ehSeries() &&
      extras_n_seasons() > 0) {
    int nt = extras_n_seasons();
    if (!ratSync) { int t0 = audTemp(); if (t0 >= 0) ratTemp = t0; ratSync = 1; }
    if (e->key.keysym.sym == SDLK_RIGHT && ratTemp + 1 < nt) { snapRatings(); ratTemp++; openAudience(); return; }
    if (e->key.keysym.sym == SDLK_LEFT  && ratTemp > 0)      { snapRatings(); ratTemp--; openAudience(); return; }
  }

  // "Mais como este" and "Colecao" are the SAME vertical list, only the source
  // changes.
  if (e->type == SDL_KEYDOWN && focus.row == SEC_CAST && !personIsOpen &&
      (tabIdOf(tabInfo) == TAB_RELATED || tabIdOf(tabInfo) == TAB_COLLECTION)) {
    int col = (tabIdOf(tabInfo) == TAB_COLLECTION);
    int n = col ? extras_n_collection() : extras_n_related();
    if (n > 7) n = 7;
    switch (e->key.keysym.sym) {
      // "Mais como este" is a row of posters: it moves HORIZONTALLY. The
      // collection stays a vertical list.
      case SDLK_RIGHT: if (!col && relFocus + 1 < n) { relFocus++; return; } break;
      case SDLK_LEFT:  if (!col && relFocus > 0)     { relFocus--; return; } break;
      case SDLK_DOWN: if (col && relFocus + 1 < n) { relFocus++; return; } break;
      case SDLK_UP:   if (col && relFocus > 0)     { relFocus--; return; } break;
      case SDLK_RETURN:
      case SDLK_KP_ENTER: {
        if (col) {
          // The collection part carries only the TMDB id; the path is the same as an
          // actor's credit.
          long t = extras_collection_tmdb(relFocus);
          if (t > 0) desc_request_title_tmdb(t, "movie");
        } else {
          const char *id = extras_related_imdb(relFocus);
          // "tmdb:<id>" = TMDB recommendation (tmdb_use_more_like_this): it has no
          // imdb until the meta arrives, so it opens directly by the TMDB id.
          if (!strncmp(id, "tmdb:", 5))
            desc_request_title_tmdb(atol(id + 5), ehSeries() ? "tv" : "movie");
          else {
            int target = cat_index_by_imdb(id);
            if (target >= 0) pedOpen = target;
            else if (id[0]) desc_request_title(id);
          }
        }
        return; }
      default: break;
    }
    // UP on the first item and DOWN on the last fall into the normal behavior
    // and leave the list — otherwise the focus gets stuck in it.
  }



  // THE QUOTES ARE A VERTICAL LIST, like the "Coleção" tab: up and down move
  // INSIDE it. The section has a single column on purpose (see sectionN), so
  // there is nothing to do with left/right here.
  //
  // AT THE ENDS THE EVENT PASSES ON and the focus leaves the section — the same
  // rule as the collection, and what keeps the last section of the document
  // from becoming a trap that you can only leave with Back.
  if (e->type == SDL_KEYDOWN && level >= 1 && focus.row == SEC_PHRASES &&
      !personIsOpen && series_quotes_n() > 0) {
    int i = series_quotes_selected(), n = series_quotes_n();
    if (e->key.keysym.sym == SDLK_DOWN && i + 1 < n) {
      series_quotes_select(i + 1); return;
    }
    if (e->key.keysym.sym == SDLK_UP && i > 0) {
      series_quotes_select(i - 1); return;
    }
  }

  if (e->type == SDL_KEYDOWN && (e->key.keysym.sym == SDLK_RETURN ||
                                 e->key.keysym.sym == SDLK_KP_ENTER)) {
    if (!okDownEm) okDownEm = SDL_GetTicks();
    return;
  }
  if (e->type == SDL_KEYUP && (e->key.keysym.sym == SDLK_RETURN ||
                               e->key.keysym.sym == SDLK_KP_ENTER)) {
    Uint32 dur;
    // RELEASING without having PRESSED is not a click. Without this guard the
    // detail played by itself when opened: the OK pressed on the home delivers
    // the KEYDOWN to the home (which opens the detail) and the KEYUP ALREADY
    // ARRIVES HERE, with nivel 0 and button 0 — which is exactly "Reproduzir".
    // You can see it the way the owner described it: "clica num titulo e ele ja
    // clica duas vezes e inicia".
    //
    // Before, this did not show because the button lived on level 1 and the
    // orphan KEYUP fell into no case. Moving the buttons to level 0 (which is
    // where the web puts them) uncovered the defect that already existed.
    if (!okDownEm) return;
    dur = SDL_GetTicks() - okDownEm;
    okDownEm = 0;
    if (level == 0) {
      // FIXED order: primary, add to list, mark as watched, sources.
      //
      // The eye button fell into the `else` and opened the SOURCES sheet — it
      // never marked anything, despite the icon. Now it has its own request.
      int action = actionEm(button);
      if (action == ACTION_PRIMARY) {
        if (dur >= NV_HOLD_MS) pedSources = 1; else pedPlay = 1;
      } else if (action == ACTION_START) {
        // "Assistir do comeco" (issue #46): same path as the primary, but the
        // router zeroes THIS session's resume after arming the episode.
        pedOfStart = 1;
      } else if (action == ACTION_REMEMBER) {
        // Toggles right away and SAVES. There is no confirmation or sheet: the state
        // comes back in the button's own label, which is the only place the owner
        // will look for it.
        const CatItem *ci = cat_item(idx);
        if (ci && ci->imdb[0]) {
          if (isFilm(ci)) pedMark = 1; else schedule_toggle_reminder(ci->imdb);
          reminderEm = SDL_GetTicks();
        }
      } else if (action == ACTION_LIST) {
        pedMark = 1;
      } else if (action == ACTION_WATCHED) {
        pedWatched = 1;
      } else if (action == ACTION_TRAILER) {
        buttonTrailerRequest = SDL_GetTicks();
      } else if (action == ACTION_SOUND) {
        trailer_set_sound(!trailer_sound());
      } else if (action == ACTION_DRAW) {
        // From the start, like "Watch from the beginning": a random rewatch
        // shouldn't land in the middle of an old resume point.
        if (draw()) { trailer_close(); pedOfStart = 1; }
      } else if (action == ACTION_ART) {
        // The choice screen eats the keyboard until it closes (top of detail_event).
        trailer_close();
        art_swap_open(cat_item(idx));
      } else if (action == ACTION_RECOMMEND) {
        // THE SAME MODAL AS THE POSTER MENU, and not a second copy of it: see
        // rec_send.h. Open, it sits above this screen in app.c's router and
        // receives the D-pad until it closes.
        const CatItem *ci = cat_item(idx);
        if (ci) rec_send_open(ci);
      } else {
        pedSources = 1;
      }
    } else if (focus.row == SEC_RELATED) {
      // MOVIE: "Mais como este" is its own section. Same destination as the series
      // path — opens from the catalog when we already have meta, otherwise it
      // requests and the router finishes when it arrives. "tmdb:<id>" = TMDB
      // recommendation.
      const char *id = extras_related_imdb(focus.column);
      if (!strncmp(id, "tmdb:", 5))
        desc_request_title_tmdb(atol(id + 5), "movie");
      else {
        int target = id[0] ? cat_index_by_imdb(id) : -1;
        if (target >= 0) pedOpen = target;
        else if (id[0]) desc_request_title(id);
      }
    } else if (focus.row == SEC_SEASONS && dur >= NV_HOLD_MS) {
      // LONG PRESS ON THE TAB: the season menu (issue #108, "Pressing
      // 'Season' brings up option to mark all as watched"). The short tap
      // keeps switching tabs — it is the everyday gesture, and marking the whole
      // season must not slip out by mistake on a plain OK. The held tab becomes
      // the chosen one, so the checks that change are in the list that appears
      // behind it.
      if (season != focus.column) snapEpisodes();
      season = focus.column;
      goToSeason(season, 0);
      episodes_menu_season(idx, seasonEm(focus.column));
    } else if (focus.row == SEC_SEASONS) {
      // Switching tabs FETCHES the season. Before, only the highlight changed and
      // the list stayed the same, which made the tab look broken.
      if (season != focus.column) snapEpisodes();
      season = focus.column;
      goToSeason(season, 1);
    } else if (focus.row == SEC_CAST && tabIdOf(tabInfo) == TAB_CAST) {
      // OK on a face opens the person's FILMOGRAPHY. It is the web's
      // `openCastDetail` (metaDetailsScreen.js:6165); here OK on the cast did
      // nothing.
      const CatItem *ci = cat_item(idx);
      if (ci && focus.column < ci->nCast && ci->cast[focus.column].tmdb > 0) {
        openPerson(ci->cast[focus.column].tmdb,
                   ci->cast[focus.column].name_str,
                   ci->cast[focus.column].photo);
      }
    } else if (focus.row == SEC_TABS_INFO) {
      setTab(focus.column);
    } else if (focus.row == SEC_COMMENTS && focus.column < nPillsWith()) {
      // "Série | Episódio": the pill chooses the source of the cards (see the note
      // in detail_update on why it is not on passing the focus).
      if (commentEp != focus.column) snapBelow(contentSec[SEC_COMMENTS] - scrollY);
      commentEp = focus.column;
    } else if (focus.row == SEC_TRAILERS) {
      // OK on a trailer. Where there is a page (Samsung), the trailer plays HERE,
      // full screen and with sound, behind the canvas (trailer.h) — it was #82:
      // the TV's browser opened on top and the person did not know how to go
      // back. On LG the webOS browser remains: the native app has nowhere to
      // embed a YouTube player.
      //
      // Sound: only where the source has it (LG). On Samsung the full screen is
      // mute — Apple there is video only and the owner does not want to switch to
      // YouTube for sound.
      const char *u = trailer_supported() ? trailerSource(focus.column, NULL) : NULL;
      if (u) {
        trailerStage = 0; trailerDeadline = 0;   // full screen: only the keyboard closes
        trailerRequest(u);
      }
#ifdef __EMSCRIPTEN__
      // SAMSUNG: NEVER the browser (#136). The wgt's window.open swapped the
      // app's own page for youtube.com/watch — it played, but with no Back to
      // Nuvio. With no source in the setting's order (e.g. "IMDb" fixed and the
      // title without IMDb), the focused card is still a YouTube video: it plays
      // HERE, full screen, and Back closes it (trailer_event).
      else if (trailer_supported() && focus.column < extras_n_trailers() &&
               extras_trailer_yt(focus.column)[0]) {
        GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
        trailerStage = 0; trailerDeadline = 0;
        trailer_player_open(cat_item(idx));
        trailer_open(extras_trailer_yt(focus.column), screen, 0, 1);
      }
#else
      else extras_trailer_open(focus.column);
#endif
    } else if (focus.row == SEC_STUDIOS) {
      // OK on a logo opens that production company/network's browse in vertudo — it
      // is the same synthetic TMDB folder that the collections use (issue #44),
      // assembled on the spot. Without a numeric id there is no endpoint to call:
      // OK does nothing instead of guessing by name.
      //
      // see_all_collection keeps the folder's POINTER, not a copy — that is why the
      // struct is static and not local.
      static ColFolder folder;
      long tmdbId = extras_studio_tmdb(focus.column);
      if (tmdbId > 0) {
        memset(&folder, 0, sizeof folder);
        snprintf(folder.title, sizeof folder.title, "%s",
                 extras_studio_name(focus.column));
        snprintf(folder.sources[0].prov, sizeof folder.sources[0].prov, "tmdb");
        snprintf(folder.sources[0].tmdbKind, sizeof folder.sources[0].tmdbKind,
                 "%s", extras_studio_net(focus.column) ? "NETWORK" : "COMPANY");
        folder.sources[0].tmdbId = tmdbId;
        snprintf(folder.sources[0].media, sizeof folder.sources[0].media,
                 "%s", ehSeries() ? "TV" : "MOVIE");
        folder.nSources = 1;
        trailPush(1);
        see_all_collection(&folder);
        // vertudo lives BELOW the detail in the screen stack: events only reach it
        // when the detail is not open, and the drawing likewise. Without
        // `saindo` the list opened hidden behind the page — and only showed up
        // when the person gave up and went back to the home. `t` at zero closes
        // the page in this same frame; Back from the list reopens it (trail).
        leaving = 1; t = 0.0f;
      }
    } else if (focus.row == SEC_EPISODES) {
      // LONG PRESS OPENS THE WATCHED MENU; the short tap keeps opening the
      // sources, which is what this card has always done.
      //
      // "marcar este / ate aqui / a temporada inteira" has existed since 1.0.25
      // and was UNREACHABLE from here: the menu only lived inside the episodes
      // sheet, and the sheet only opens from inside the player. Whoever was on
      // the detail page — which is where anyone would look for it — held the
      // card and saw the sources.
      const CatEp *ep = cat_episode(idx, epAbsolute(focus.column));
      if (dur >= NV_HOLD_MS && ep)
        episodes_menu_watched(idx, ep->season, ep->episode2, ep->name_str);
      else
        // ISSUE #57, SECOND ROUND. The short tap on the episode card ALWAYS opened
        // the sources sheet — and this is the card on which a person presses OK
        // to resume a series. "Retomar" ended in "pick a link again", which is
        // the reporter's description word for word.
        //
        // THE FIRST FIX ONLY HELD FOR HALF THE PEOPLE, and the reporter came
        // back saying the defect continued. It played directly only when there
        // was a REMEMBERED source (source_pref_has), and source_pref_store() is
        // called in a single place: when the person picks the source BY HAND, in
        // the sheet (app.c, in stream_sheet_chose). What the automatic picks
        // does not become a preference, on purpose. That is, whoever never
        // opened the sheet never had a preference, fell into the `else` and saw
        // the sheet again — the fix's condition excluded exactly the people who
        // complained the most.
        //
        // Now it always plays, which is what "Retomar" means. If the app knows
        // how to pick a source on its own on the FIRST playback, it knows how to
        // pick on resume; there is nothing to ask here. The remembered one, when
        // it exists, still goes to the front of the check queue in app.c.
        //
        // THE SHEET DID NOT BECOME UNREACHABLE, which was the reason it was in
        // this tap: the hold on this same card opens the episode menu, which has
        // "Fontes deste episodio" (episodes.c), and the hold on the primary
        // button opens the title's sheet (see the NV_HOLD_MS branch above).
        // Whoever wants to change source has two paths; whoever wants to keep
        // watching has the short tap, which is the common case.
        pedPlay = 1;
    }
    return;
  }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  // Any other key while OK is down cancels the hold: the release that follows
  // is not a click on whatever the arrow moved to.
  if (okDownEm && k != SDLK_RETURN && k != SDLK_KP_ENTER) okDownEm = 0;

  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    if (level > 0) level = 0; else leavePage();
    return;
  }
  if (level == 0) {
    // UP does nothing here: only Back leaves the title page (Roro, 1.7.4).
    if (k == SDLK_DOWN) {
      // Going down from the hero lands on the first FOCUSABLE row. A movie has
      // no seasons or episodes, and stopping on an empty row left the D-pad
      // unresponsive. It has to be sectionColumns and not sectionN: the trailers
      // are DRAWN but do not accept focus, and a movie with no cast would land
      // on them.
      //
      // THE COLUMN COMES FROM MEMORY, not from zero. Issue #43: pinning 0 here
      // threw away the season and episode that detail_open seeded into
      // columnRemembered — the seasons row always opened on the first tab, and it
      // is what would switch the episode list to the wrong season on the next
      // frame (see the synchronizer in detail_update).
      for (int r = 0; r < N_SECTIONS; r++)
        if (sectionColumns(r) > 0) {
          int target = focus.columnRemembered[r];
          if (target >= sectionColumns(r)) target = sectionColumns(r) - 1;
          if (target < 0) target = 0;
          focus.row = r; focus.column = target; level = 1;
          break;
        }
    }
    else if (k == SDLK_RIGHT) { if (button < nButtons() - 1) button++; }
    else if (k == SDLK_LEFT && button > 0) button--;
    return;
  }
  // The guard that was here blocked going DOWN from the tabs whenever the
  // chosen tab was not "Criador e elenco" — and with that locked access to
  // "Mais como este", "Coleção" and "Comentários", whose navigation code was
  // already written just above and never reached.
  //
  // It is no longer needed: sectionN returns the count OF THE ACTIVE TAB, so the
  // row either has real columns (and the focus lands on what is drawn) or has
  // zero, and focus_move skips it on its own.
  if (k == SDLK_RIGHT)      focus_move(&focus, 1, 0);
  else if (k == SDLK_LEFT)  (void)focus_move(&focus, -1, 0);
  else if (k == SDLK_DOWN)  focus_move(&focus, 0, 1);
  else if (k == SDLK_UP)    { if (!focus_move(&focus, 0, -1)) level = 0; }
}

// Item width and horizontal step of each row. Season and information tab have
// VARIABLE width (they come from the text), and so their step is not a
// constant like the episode's.
static float widthItem(int r, int c) {
  switch (r) {
    case SEC_SEASONS:  return onePg() ? barWide(r, c) : widthSeason(c);
    case SEC_EPISODES:   return epW();
    case SEC_TABS_INFO:   return onePg() ? barWide(r, c) : widthTabInfo(c);
    case SEC_TRAILERS:     return NV_DETF_TR_W;
    case SEC_RELATED: return REL_CARD_W;
    case SEC_COMMENTS:
      return (c < nPillsWith()) ? widthPillWith(labelPillWith(c)) : WITH_CARD_W;
    // The table is a single block, the width of the divider. Falling into
    // `default` would give it the width of a cast avatar, and horizontal culling
    // would cut the table off the screen.
    case SEC_STUDIOS:    return EST_CARD_W;
    case SEC_DETAILS:    return NV_DETF_DET_W;
    // A single block the width of the content: the charts and the two quote
    // panels take up the whole strip. Falling into `default` would give them
    // the width of an avatar and the horizontal clipping would cut everything
    // off the screen.
    case SEC_AUD_ARC:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_PHRASES:      return NV_SCREEN_W - NV_DETP_X * 2;
    default:              return NV_DETP_EL_W;
  }
}
// x of item `c` INSIDE the row (before horizontal scrolling).
static float xItem(int r, int c) {
  float x = NV_DETP_X;
  for (int k = 0; k < c; k++) {
    if (r == SEC_EPISODES) { x += epStep(); continue; }
    if (r == SEC_CAST)    { x += NV_DETP_EL_STEP; continue; }
    if (r == SEC_TRAILERS)  { x += NV_DETF_TR_STEP;  continue; }
    if (r == SEC_RELATED) { x += REL_CARD_W + REL_CARD_GAP; continue; }
    if (r == SEC_STUDIOS)     { x += EST_CARD_W + EST_GAP; continue; }
    if (r == SEC_COMMENTS) {
      // The pills add width + gap; the CARDS restart at NV_DETP_X because they
      // sit on a lower LINE. xItem stops being monotonic in this row, and that
      // is fine: horizontal scrolling only consults the FOCUSED column, never
      // the whole sequence.
      int np = nPillsWith();
      if (c <= np) x += widthPillWith(labelPillWith(k)) + WITH_PILL_GAP;
      else if (k >= np) x = NV_DETP_X + (float)(c - np) * (WITH_CARD_W + WITH_CARD_GAP);
      continue;
    }
    if (r == SEC_DETAILS)  { continue; }   // single column: always at NV_DETP_X
    // Audience has one column per EPISODE, but they are not items side by
    // side: they are positions inside a chart that takes up the whole strip.
    // All start at NV_DETP_X, and what marks the chosen one is
    // series_audio_select. Quotes likewise, with the single column.
    if (EH_AUD(r) || r == SEC_PHRASES) continue;
    if (isBar(r)) { x += barWide(r, k) + BAR_GAP; continue; }
    if (r == SEC_SEASONS) x += widthSeason(k) + NV_DETP_TEMP_GAP;
    else x += widthTabInfo(k) + NV_DETP_TAB_SEP * 2 + 9.0f;  // 9 = largura do "|"
  }
  return x;
}

// Recounts each section's columns every frame.
//
// detail_open's focus_start freezes nColumns with what EXISTS AT THE MOMENT
// of opening — and the episodes, seasons and cast arrive FROM THE NETWORK,
// seconds later. With the count stuck at zero focus_move refuses any lateral
// step (`novo < nColumns[fileira]` never passes), which is the reported
// defect: "a lista de episodios nao mexe para os lados".
//
// It returns early when nothing changed, so it costs N integer comparisons.
// Same pattern as the home's syncRows(), for the same reason: whoever
// fills the catalog is another thread.
// How many of the section's columns accept FOCUS. It is not always the same as
// sectionN, which says how many are DRAWN.
//
// Trailers are the case: the cards appear, but do not receive focus. This port
// has no YouTube player, and the rule already written twice in this code — the
// trailer button removed from the hero, the YouTube glyph swapped on the third
// circular — is that a control that promises what it does not deliver is worse
// than its absence. Skipping the row hides nothing: going down from Cast to
// Details the scroll passes over the trailers and they stay visible on the way.
static int sectionColumns(int r) {
  // TRAILERS ARE FOCUSABLE. They were left out of focus for a while, on the
  // argument that this port does not play YouTube and a control that promises
  // what it does not deliver is worse than its absence — the same rule that took
  // the trailer button off the hero.
  //
  // The owner asked for the opposite, and is right in this case: skipping the
  // whole row prevents even WALKING through the trailers to read the names, and
  // "nao consigo navegar nos trailers" is a bigger defect than an OK with no
  // effect. The card still has no action on OK while there is no player.
  return sectionN(r);
}

static void syncColumns(void) {
  int r, changed = 0;
  for (r = 0; r < N_SECTIONS; r++) {
    int n = sectionColumns(r);
    if (focus.nColumns[r] != n) { focus.nColumns[r] = n; changed = 1; }
  }
  if (!changed) return;
  // THE EMPTY LIST IS TRANSIENT, AND CLAMPING ON IT LOST THE EPISODE (#102).
  // cat_set_all zeroes nEps on purpose at every republication of discovery,
  // so the row sits at zero for a few frames; clamping the column to 0 there
  // threw the focus onto the season's first episode and epAnchor copied the
  // zero right after — and the carousel "voltava sozinho para o E1" while the
  // person was reading the menu on top. While there are no episodes, the column
  // stays where it was; when they come back, it is RELOCATED by the episode
  // number stored in withEpT/withEpE, which is stable and survives the swap of the
  // catalog block.
  if (focus.nColumns[SEC_EPISODES] < 1) return;
  if (withEpT > 0 && withEpE > 0) {
    int c, n = focus.nColumns[SEC_EPISODES];
    for (c = 0; c < n; c++) {
      const CatEp *e = cat_episode(idx, epAbsolute(c));
      if (e && e->season == withEpT && e->episode2 == withEpE) {
        if (focus.row == SEC_EPISODES) focus.column = c;
        epAnchor = c;
        break;
      }
    }
  }
  if (focus.column >= focus.nColumns[focus.row])
    focus.column = focus.nColumns[focus.row] > 0
                ? focus.nColumns[focus.row] - 1 : 0;
}

// THE INDEX IS NOT STABLE, AND THIS SCREEN LIVES FOR MINUTES.
//
// `idx` is a position in the catalog array, and cat_set_all SWAPS THE
// WHOLE BLOCK (three points in discovery.c). Every republication with this
// screen open made the index point to whoever came to occupy that position —
// and the result was the title page switching by itself to another movie.
//
// MEASURED IN THE REPORT, and its three parts fit this cause: "pisca" is the
// block swap; "abre um titulo diferente" is the new occupant; "primeiro abre
// algo de Continuar assistindo" because those items occupy the FIRST positions
// of the catalog, so a title opened from there has index 0..7, which is
// precisely the range the republication rewrites first. And "depois de alguns
// minutos parado" is the periodic sync, which runs every five.
//
// The player did not suffer from this because the sync does not run with it
// open — they thought of it and not of this screen. Issue #16.
//
// The stable identity is the imdb. When the title disappears from the catalog
// (the new catalog may not bring the row it came from), the copy saved at
// opening comes back via cat_append: better to reinsert it than to leave
// the screen showing another work.
static void revalidateIdx(void) {
  const CatItem *ci;
  int new_one;
  if (!idxImdb[0]) return;
  ci = cat_item(idx);
  if (ci && !strcmp(ci->imdb, idxImdb)) return;      // common case: nothing changed
  new_one = cat_index_by_imdb(idxImdb);
  if (new_one < 0 && idxHasCopy) new_one = cat_append(&idxCopy);
  if (new_one < 0) return;                              // nowhere to go: stays
  printf("[detail] catalog rebuilt: %s moved from %d to %d\n",
         idxImdb, idx, new_one);
  fflush(stdout);
  idx = new_one;
}

// 1 when OK held on the focus now would open the watched menu (the two
// branches of the KEYUP below that test NV_HOLD_MS on level 1).
static int holdTarget(void) {
  if (level == 0 || personIsOpen || episodes_menu_is_open()) return 0;
  if (focus.row == SEC_SEASONS) return focus.nColumns[SEC_SEASONS] > 0;
  if (focus.row == SEC_EPISODES)
    return cat_episode(idx, epAbsolute(focus.column)) != NULL;
  return 0;
}

// The hold cue: the card dims a little and a ring fills in its middle, with
// the "more" dots appearing as it completes.
static void drawHold(GfxRect r, float a) {
  float w = holdWeight * a, d = 72.0f;
  // Episode card: in the clear art band above the "EPISODE n" label, so the
  // ring never sits on the title or synopsis.
  GfxRect ring = { r.x + (r.w - d) * 0.5f,
                   r.y + (NV_DETP_EP_BADGE_Y - d) * 0.5f, d, d };
  if (w < 0.01f) return;
  if (r.h < d + 8.0f) {   // season tab: the ring sits to its right, smaller
    d = r.h - 8.0f; if (d < 24.0f) d = 24.0f;
    ring = (GfxRect){ r.x + r.w + 12.0f, r.y + (r.h - d) * 0.5f, d, d };
  } else {
    gfx_color(r, NV_DETP_EP_RADIUS / r.h, 0, 0, 0, 0.38f * w);
  }
  gfx_color(ring, 0.5f, 0.04f, 0.045f, 0.05f, 0.72f * w);
  gfx_ring(ring, 0.5f, 4.0f, 1, 1, 1, 0.22f * w);
  { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_ring_progress(ring, 4.0f, holdVis, ar, ag, ab, w); }
  { float pd = d * 0.11f, gap = d * 0.07f, tot = pd * 3 + gap * 2;
    float x0 = ring.x + (d - tot) * 0.5f, y0 = ring.y + (d - pd) * 0.5f;
    for (int i = 0; i < 3; i++) {
      float on = holdVis * 3.0f - (float)i; on = on < 0 ? 0 : on > 1 ? 1 : on;
      gfx_color((GfxRect){ x0 + i * (pd + gap), y0, pd, pd }, 0.5f, 1, 1, 1, (0.30f + 0.70f * on) * w);
    } }
}

static int epSpotColumn(void) {
  return focus.row == SEC_EPISODES ? focus.column : epAnchor;
}
static int epSpotWanted(void) {
  return settings_ep_spotlight() && level >= 1 && ehSeries() && epClean() &&
         (focus.row == SEC_SEASONS || focus.row == SEC_EPISODES) &&
         cat_episode(idx, epAbsolute(epSpotColumn())) != NULL;
}

void detail_update(float dt, Uint32 now) {
  // `agora` went unused when the season-switch rest period left (see the note
  // further below). It stays in the signature because it is the same as every
  // screen's and app.c calls them all the same way.
  if (!is_open) return;
  // THE HOLD FIRES AT THE THRESHOLD on the cards whose long press opens the
  // watched menu. The KEYUP path stays the single place that decides what a
  // press does: at the threshold it runs now, with the long duration, and the
  // real KEYUP later finds okDownEm at zero and does nothing.
  { int target = holdTarget();
    float p = 0.0f;
    if (target && okDownEm && now - okDownEm >= NV_HOLD_MS) {
      SDL_Event up;
      memset(&up, 0, sizeof up);
      up.type = SDL_KEYUP;
      up.key.keysym.sym = SDLK_RETURN;
      okDownEm = now - NV_HOLD_MS;
      detail_event(&up);
      episodes_menu_consume_ok();
      holdVis = holdWeight = 0.0f;
    } else if (target && okDownEm && now - okDownEm > DET_HOLD_DELAY_MS) {
      p = (float)(now - okDownEm - DET_HOLD_DELAY_MS) /
          (float)(NV_HOLD_MS - DET_HOLD_DELAY_MS);
    }
    if (p > 0.0f) { holdVis = p > 1.0f ? 1.0f : p; holdWeight = anim_spring(holdWeight, 1.0f, dt, NV_SPRING_FOCUS); }
    else { holdWeight = anim_spring(holdWeight, 0.0f, dt, NV_SPRING_FOCUS); if (holdWeight < 0.01f) holdVis = 0.0f; }
  }
  // LEAVING: interrupts the two threads even before the spring finishes.
  // Calling it every frame costs nothing (it is a flag under a mutex) and avoids
  // needing an edge: `saindo` is also set by paths that do not go through Back,
  // like OK on a studio, which opens vertudo and leaves this screen behind.
  if (leaving) { series_audio_close(); series_quotes_close(); art_swap_close(); }
  revalidateIdx();
  { const CatItem *ci = cat_item(idx);
    if (ci) {
      CatItem edit = *ci;
      if (series_alias_apply(&edit)) cat_update_item(idx, &edit);
    } }
  askDates();
  holdButton();
  art_swap_update(dt);
  // OK ON THE CHOICE SCREEN: the art frozen at opening (artPinned/logoFixed) is
  // exactly the one the person just changed. Release it and ask again — with the
  // choice saved, artehero already returns the new one.
  if (art_swap_consume_change()) {
    artPinned[0] = logoFixed[0] = logoCatalogFixed[0] = 0;
    artPinnedPoster = 0;
    hero_art_logo_session_start(cat_item(idx));
  }
  // AUTOMATIC TRAILER, muted, in place of the art (owner, 20/09/2026: "trailer
  // autoplay direto na interface"). Starts NV_TRAILER_WAIT_MS after the page
  // settles, once per opening, and only while the page is at the top with the
  // hero on display: scrolling, opening a sheet, a menu or leaving closes the
  // video and the art comes back. In full screen (button) the rule is
  // different: only the keyboard closes it.
  if (trailer_supported()) {
    int top = !leaving && level == 0 && !personIsOpen && !episodes_menu_is_open() &&
               !art_swap_is_open() &&
               !pedPlay && !pedSources && !player_is_open() &&
               !screensaver_active() &&
               pg < 0.05f && scrollY < 1.0f;
    if (!detail_settled() || !top) { if (!trailer_full()) trailerSince = 0; }
    else if (!trailerSince) trailerSince = now;
    if (trailer_is_open() && !trailer_full() && !top) trailer_close();
    if (leaving && trailer_is_open()) trailer_close();
    // FULL SCREEN: the page fades off the video once it moves, and back over it.
    if (!trailer_full()) fullBack = 0;
    fullK = anim_ramp(fullK, trailer_full() && !fullBack && (trailer_image() || fullK >= 1.0f) ? 1.0f : 0.0f, dt, DET_FULL_MS);
    if (fullBack && fullK <= 0.0f) trailer_close();
    // THE TRAILER BUTTON: full screen, with sound (DOWN mutes). The background
    // trailer, when it is already playing the same source, just grows.
    if (ytReleasedEm && now - ytReleasedEm > 5000u) ytReleasedEm = 0;
    if (ytReleasedEm && video_youtube_error()[0]) {
      char because[120];
      snprintf(because, sizeof because, "app refused: %s", video_youtube_error());
      ytReleasedEm = 0;
      noTrailerUntil = now + 6000u;
      noTrailerReason(because);
    }
    if (buttonTrailerRequest && (leaving || level != 0)) buttonTrailerRequest = 0;
    // The button's trailer died before or while playing: next source.
    if (buttonPlayingSince && !trailer_is_open()) {
      if (trailer_failed() && !leaving && level == 0) {
        printf("[trailer] detail: button trailer failed (%s), trying the next source\n",
               buttonPlayingApple ? "apple" : "other");
        fflush(stdout);
        if (buttonPlayingApple) appleDeadIdx = idx;
        if (buttonPlayingApple) { buttonTrailerRequest = now ? now : 1; trailerNoSourceLogged = 0; }
      }
      buttonPlayingSince = 0;
    }
    if (buttonTrailerRequest) {
      int wq = 0;
      const char *u = trailerSource(0, &wq);
      if (u) {
        buttonTrailerRequest = 0;
        trailerTried = 1; trailerStage = 0; trailerDeadline = 0;
        trailerRequest(u);
        buttonPlayingSince = now ? now : 1;
        buttonPlayingApple = wq == TRF_APPLE;
      } else if (trailerNoSourceLogged || now - buttonTrailerRequest >= 5000u) {
#ifndef __EMSCRIPTEN__
        // Neither Apple nor IMDb: the TMDB YouTube trailer, in the TV's
        // YouTube app (video_open_youtube). Waits for the sheet's videos
        // while they're still loading, inside the same 5 s.
        const CatItem *cy = cat_item(idx);
        const char *ytRes = NULL;
        int ytAnswered = 0;
        // The page's own TMDB videos when the TMDB setting is on; else (or
        // when they list none) the app's own lookup (trailer_ytb.h).
        int hasDaSheet = extras_n_trailers() > 0 && extras_trailer_yt(0)[0];
        if (!hasDaSheet && cy && cy->imdb[0] && !extras_loading()) {
          trailer_ytb_request(cy->imdb, cy->imdbSource[0] ? 0 : cy->tmdb, ehSeries());
          ytAnswered = trailer_ytb_state(cy->imdb, &ytRes);
        }
        if (extras_loading() && now - buttonTrailerRequest < 5000u) {
          /* keep waiting */
        } else if (!hasDaSheet && cy && cy->imdb[0] && !ytAnswered &&
                   now - buttonTrailerRequest < 12000u) {
          /* keep waiting for the YouTube lookup */
        } else if ((hasDaSheet && video_open_youtube(extras_trailer_yt(0))) ||
                   (ytRes && ytRes[0] && video_open_youtube(ytRes))) {
          buttonTrailerRequest = 0;
          ytReleasedEm = now ? now : 1;
          trailer_close();
        } else
#endif
        { buttonTrailerRequest = 0;
          noTrailerUntil = now + 6000u;
#ifndef __EMSCRIPTEN__
          noTrailerReason(hasDaSheet || (ytRes && ytRes[0]) ? "can't reach the YouTube app"
                           : trailer_ytb_reason()[0] ? trailer_ytb_reason() : "no answer");
#else
          noTrailerReason("n/a");
#endif
        }
      }
    }
#ifndef __EMSCRIPTEN__
    int refused = 0;      // the player didn't even take it
#endif
    if (!trailer_is_open() && !trailerTried && trailerSince && top &&
        now - trailerSince >= NV_TRAILER_WAIT_MS &&
        settings_trailer_auto()) {
      int which = 0;
      const char *u;
      sourceChanges = 1; u = trailerSource(0, &which); sourceChanges = 0;
      if (u) {
        GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
        trailerTried = 1;
        trailer_open(u, screen, 0, 0);
        // The stage is the open SOURCE (TRF_*), so the deadline knows which one is
        // next in the setting's order (trailer_source_after).
        trailerStage = which;
        trailerDeadline = now + NV_TRAILER_PREPARES_MS;
#ifndef __EMSCRIPTEN__
        refused = !trailer_is_open();
#endif
      }
    }
#ifdef __EMSCRIPTEN__
    // THE DEADLINE. It played: the deadline dies (buffering after `playing` is not
    // a failure). It did not play in time, or the element errored
    // (trailer_update already closed and marked trailer_failed): logs and
    // moves on to the NEXT source in the setting's order that has a trailer — in
    // Automatic, Apple -> IMDb -> YouTube (embed error 153 arrives as -3 and
    // advances at once, #136); with a fixed source there is no next and the art
    // stays. Full screen does not enter here. trailerStage: 0 nothing, TRF_* the
    // open source, -1 exhausted.
    if (trailerStage > 0) {
      int won = trailer_is_open() && !trailer_full() && !trailer_playing() &&
                   trailerDeadline && (Sint32)(now - trailerDeadline) >= 0;
      int missed = !trailer_is_open() && trailer_failed();
      if (missed && trailerStage == TRF_APPLE) appleDeadIdx = idx;
      if (trailer_is_open() && trailer_playing()) trailerDeadline = 0;
      if ((won || missed) && top) {
        // THE NEXT IN THE ORDER THAT HAS A TRAILER: Apple -> IMDb -> YouTube on
        // Samsung (#136). A source in the order with no trailer for the title is
        // skipped, it does not end the queue.
        int next = trailer_source_after(trailer_source_setting(), trailer_source_tizen(), trailerStage);
        const char *sec = NULL;
        while (next && !(sec = trailerUrlDaSource(next)))
          next = trailer_source_after(trailer_source_setting(), trailer_source_tizen(), next);
        printf("[trailer] detail: %s %d ms (%s, state %d), %s%s\n",
               missed ? "error in" : "no playing in", NV_TRAILER_PREPARES_MS,
               trailer_source_name(trailerStage), trailer_state(),
               sec ? "tries " : "art stays", sec ? trailer_source_name(next) : "");
        fflush(stdout);
        if (trailer_is_open()) trailer_close();
        if (sec) {
          GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
          trailer_open(sec, screen, 0, 0);
          trailerStage = next;
          trailerDeadline = now + NV_TRAILER_PREPARES_MS;
        } else { trailerStage = -1; trailerDeadline = 0; }
      } else if (!trailer_is_open() && !missed) {
        trailerStage = 0; trailerDeadline = 0;   // fechou por fim ou por navegacao
      }
    }
#else
    // APPLE'S TRAILER DIED, OR NEVER STARTED: the title's next source gets its
    // turn, as on Home, in Find and with the Trailer button. Before, the art
    // stayed for the whole visit. The next one opens through the same door as the
    // first (above), a moment later: the TV must not load a video in the frame in
    // which it unloads another.
    if (trailerStage) {
      int isOpen = trailer_is_open(), error = !isOpen && (refused || trailer_failed());
      if (isOpen && trailer_playing()) trailerDeadline = 0;
      int late = isOpen && trailerDeadline && (Sint32)(now - trailerDeadline) >= 0;
      if (trailerStage == TRF_APPLE && (error || late)) {
        printf("[trailer] detail: apple %s, %s\n", error ? "gave an error" : "is not playing in time",
               trailer_source_after(trailer_source_setting(), trailer_source_tizen(), TRF_APPLE)
                 ? "tries the next source" : "fixed source, art stays");
        fflush(stdout);
        if (isOpen) trailer_close();
        appleDeadIdx = idx;
        trailerTried = 0;
        if (trailerSince) trailerSince = now - NV_TRAILER_WAIT_MS + DET_NEXT_SOURCE_MS;
      }
      if (!trailer_is_open()) { trailerStage = 0; trailerDeadline = 0; }
    }
#endif
    { float target = (trailer_is_open() && trailer_playing()) ? 1.0f : 0.0f;
      static int wasPlayingBefore;
      int plays = target > 0.5f && !trailer_full();
      // Rising edge: the trailer STARTED playing -> hides the block.
      if (plays && !wasPlayingBefore) trailerCopyHidden = 1;
      // On its way to the full screen the page leaves as it stands; nobody sees it change after.
      if (!plays && !(trailer_full() && !fullBack && fullK < 1.0f)) trailerCopyHidden = 0;
      wasPlayingBefore = plays;
      // Fade on the picture, not on "playing": during the sound swap the
      // plane is empty, so the backdrop comes back at once instead of black.
      if (trailer_swapping()) trailerFade = 0.0f;
      if (!trailer_full())
        trailerFade = anim_spring(trailerFade, (trailer_is_open() && trailer_image()) ? 1.0f : 0.0f,
                                dt, NV_SPRING_SCROLL);
      trailerCopy = anim_spring(trailerCopy, trailerCopyHidden ? 1.0f : 0.0f, dt, NV_SPRING_SCROLL);
      if (pageFull()) trailerFade = trailerCopy = 0.0f; }    // it returns with its picture and its words
  }
  // THE CATALOG SWAPPED: THE EPISODES WENT WITH IT, AND NOBODY RE-REQUESTED THEM.
  //
  // cat_set_all zeroes the episode ranges on purpose — the indices changed
  // and an old range would point to another title. But whoever had a series
  // OPEN lost the whole section, and nothing rebuilt it: the request only goes
  // out in app.c when the page opens.
  //
  // MEASURED on the C9: "Os Aspones" publishes the 7 episodes at 13.4 s
  // (`[desc] ... 7 episodios publicados`), the discovery cycle ends with
  // `[desc] catalogo montado com 292 titulos`, and from there on the section
  // vanishes — the D-pad jumps from "Temporadas" straight to the tabs, because
  // a section with zero columns is impassable (focus.c). For whoever is looking,
  // a series page simply has nowhere to see the episodes.
  //
  // Re-requesting is cheap: the meta is already in the disk cache
  // (metaCacheGet), so this does not go back to the network. And
  // desc_episodes leaves on its own if the range already exists.
  { const CatItem *ci = cat_item(idx);
    // The film that comes back from the corner over this page asks for its own.
    if (ci && (ehSeries() != extrasSeries || (!player_is_open() && extras_stale(cat_id_source(ci))))) {
      extrasSeries = ehSeries();
      extras_request(cat_id_source(ci), extrasSeries,
                   ci->imdbSource[0] ? 0 : ci->tmdb);
    } }
  { unsigned rev = cat_revision();
    if (rev != revisedView) {
      revisedView = rev;
      const CatItem *ci = cat_item(idx);
      // A film loses its cast the same way: the page stood there without it.
      if (ehSeries() ? cat_n_episodes(idx) < 1 : ci && ci->nCast == 0) {
        desc_episodes(idx, ci ? (series_alias_monster_card_season(ci) ? 1 :
                                  ci->seasonSource > 0 ? ci->seasonSource :
                                  ci->season) : 0);
      }
    } }
  syncColumns();
  anchorNoTarget();
  // Releases the episode request that was kept because it arrived with another
  // load in flight.
  desc_episodes_pending();

  // SEASON SWITCH BY FOCUS MOVEMENT, not by OK.
  //
  // The seasons row is a SELECTOR in the reference: moving with the directional
  // pad already switches the episode list. Here the switch only happened inside
  // OK, and the owner, passing over the pills, saw the list NOT change — which
  // he described as "demora para atualizar quando troca de temporada". It was
  // not slow: it was not happening.
  //
  // With a REST period, for the same reason as the hero (NV_HERO_REST_MS):
  // sweeping four seasons end to end would fire four queries of which only the
  // last matters. It waits for the focus to stop and only then switches.
  // WITHOUT REST, and the rest period left together with its reason. It existed
  // so as not to fire four queries when sweeping four tabs end to end; today
  // switching tabs queries nothing, it only changes which episodes the row
  // shows. Waiting half a second to switch a VIEW is the very "demora ao trocar
  // de temporada" that the rest period was trying to avoid.
  if (level >= 1 && focus.row == SEC_SEASONS) {
    if (focus.column != season) {
      snapEpisodes();   // the whole row changes: the old one fades out
      season = focus.column;
      goToSeason(season, 0);
    }
  } else if (focus.row == SEC_EPISODES) {
    // Walking through the episodes moves the anchor along: going back to the
    // tabs, the row does not jump back to the episode where the tab left it.
    epAnchor = focus.column;
    { const CatEp *ep = cat_episode(idx, epAbsolute(focus.column));
      if (ep) { withEpT = ep->season; withEpE = ep->episode2; } }
  }

  // COMMENTS SELECTOR: the source switches on OK, NOT on passing the focus.
  //
  // It used to switch on passing (#78, Owlphibia: "the TV Show option not being
  // able to scroll through"): the pills and the cards are ONE row, so reaching
  // the series' cards forced crossing the "Episódio" pill — which already
  // switched the source on the way. The series' cards were unreachable. Worse:
  // `commentEp = foco.coluna` also ran on the cards (column 2, 3...) and any
  // non-zero value reads as "episode".
  //
  // The episode request keeps going out every frame in which the source is the
  // episode's: it is cheap (the module leaves at once when it already has that
  // S/E) and it follows the episode in focus on the row up there with no
  // "changed" edge.
  if (level >= 1 && focus.row == SEC_COMMENTS && ehSeries()) {
    if (commentEp) {
      const CatItem *ci = cat_item(idx);
      int t = 0, ep = 0;
      if (ci && episodeOfComments(&t, &ep) && t > 0 && ep > 0)
        extras_request_comments_ep(ci->imdb, t, ep);
    }
  }

  // THE TWO ON-DEMAND REQUESTS. See the note at audIsOpen: they go out when the
  // FOCUS ENTERS the section, never at page opening.
  //
  // Repeating is cheap on purpose — both modules leave at once when they are
  // already on the same title (and on the same season, in the audience's
  // case) —, so calling every frame while the focus is here is the simplest way
  // of not needing a "just entered" edge that gets it wrong when the catalog
  // rebuilds.
  if (level >= 1 && EH_AUD(focus.row)) {
    // THE RATINGS ARE ALREADY IN HAND. They come from the same
    // `seasons?extended=episodes,full` that draws the pills of the "Avaliações"
    // tab; the arc costs no request.
    openAudience();
    // The episode highlighted in panel 3 is the focused COLUMN — and only on the
    // fingerprint band, which is the only one with a column per episode. On the
    // other two the column is always 0 and touching the selection because of it
    // would erase the chosen episode every time the focus passed over them.
    if (focus.row == SEC_AUD_DIGITAL) series_audio_select(focus.column);
  } else if (audIsOpen) openAudience();   // keeps the arc's ratings fresh (IMDb)
  // SWITCHING SEASON UP THERE TOUCHES TWO THINGS DOWN HERE.
  //
  // 1. CLOSES the audience back to the header. The module keeps one season at a
  //    time; without this the bands would keep drawing the charts of the
  //    PREVIOUS season under the new one's title — a chart with the right look
  //    and the numbers of something else, which is the defect series_audio.h says to
  //    avoid above all others.
  //
  // 2. TAKES ALONG the pill grid of the "Avaliações" tab (`ratTemp`). It has its
  //    OWN season selector, which was always born on the first one and never
  //    listened to the pills at the top of the page. This went unnoticed while
  //    it was the only thing in the tab; with the charts right below it they
  //    became two readings of the same season, side by side, disagreeing —
  //    visible in the capture as "T1" lit on the grid and "E1..E13 of T2" in the
  //    arc. The top pills are the PAGE's choice; whoever is inside the tab stays
  //    free to peek at another season with left/right.
  //
  // AND THE RECONCILIATION CANNOT DEPEND ONLY ON THE SWITCH. The
  // `nowT != audTempView` fires once, on the page's first frame — and at that
  // instant the Trakt list almost always HAS NOT ARRIVED YET
  // (extras_n_seasons() = 0), so audTemp() returns -1, ratTemp stays at 0
  // and, since the season number no longer changes, the reconciliation never
  // runs again. With a series whose Trakt list starts at "Especiais" (season 0)
  // — or that simply has no S1 —, index 0 points to another season, and the grid
  // goes back to disagreeing with the pills exactly as before the fix above. The
  // capture hid this because the extras stub answers on frame zero; the network
  // does not.
  //
  // `ratSync` marks that the reconciliation did happen with data in hand.
  // Whoever enters the tab and moves with left/right stays free: that writes
  // ratTemp without touching this mark, and it is only re-armed when the PAGE
  // switches season.
  if (ehSeries()) {
    int nowT = seasonEm(season);
    if (nowT != audTempView) {
      audTempView = nowT;
      if (audTempIsOpen != nowT) audIsOpen = 0;
      ratSync = 0;
    }
    if (!ratSync) {
      int t = audTemp();
      if (t >= 0) { ratTemp = t; ratSync = 1; }
    }
  }
  if (level >= 1 && focus.row == SEC_PHRASES) {
    const CatItem *ci = cat_item(idx);
    if (ci && ci->imdb[0]) { series_quotes_open(ci->imdb); phrasesIsOpen = 1; }
  }

  // AFTER syncColumns, not before: the stacking asks sectionN who has
  // content, and sectionN looks at data arriving from the network. Recalculating
  // with the previous frame's count would leave the layout one frame behind —
  // visible as a jerk when the cast or the trailers arrive.
  // What comes in above the row in focus pushes the page, not the row: it stays where
  // the eye is.
  { int r = focus.row, hold = onePg() && level >= 1 && r >= 0 && r < N_SECTIONS;
    float before = hold ? groupTop[r] : 0.0f;
    recomputeLayout();
    if (hold) scrollY += groupTop[r] - before; }
  t  = anim_spring(t,  leaving ? 0.0f : 1.0f, dt, NV_SPRING_SCREEN);
  // Its own stiffness: the web takes 0.8s to fade the backdrop (cubic-bezier
  // .4,0,.2,1), and NV_SPRING_SCREEN's spring settles in ~330ms.
  pg = anim_spring(pg, level >= 1 ? 1.0f : 0.0f, dt, NV_SPRING_PAGE);
  if (leaving && t < 0.02f) {
    // The TMDB thread may swap or clear the logo in the catalog while the detail
    // shows logoFixed; on returning, the hero read the new catalog (empty or
    // FALHOU) and fell back on the written name. Restores the path that worked
    // at opening.
    if (logoCatalogFixed[0] && idxImdb[0]) {
      int i = cat_index_by_imdb(idxImdb);
      if (i >= 0) {
        const CatItem *c = cat_item(i);
        int bad = !c || !c->logo[0];
        if (!bad) {
          const char *u = hero_art_url_logo(c->logo);
          bad = !u || tex_failed(u);
        }
        if (bad && c) {
          CatItem e = *c;
          snprintf(e.logo, sizeof e.logo, "%s", logoCatalogFixed);
          cat_update_item(i, &e);
        }
      }
    }
    is_open = 0; leaving = 0; t = 0.0f; trailer_close(); return;
  }

  for (int i = 0; i < DET_NBTN_ANIM; i++) {
    float target = (level == 0 && button == i) ? 1.0f : 0.0f;
    focusBtnA[i] = anim_spring(focusBtnA[i], target, dt,
                            target > focusBtnA[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  // 1.6: the tab under the focus IS the chosen tab (no OK needed), like the
  // TV apps this page is modelled on; the content below swaps with the
  // underline's spring.
  if (settings_style16() && level >= 1 && focus.row == SEC_TABS_INFO &&
      focus.column >= 0 && focus.column < sectionN(SEC_TABS_INFO))
    setTab(focus.column);
  for (int r = 0; r < N_SECTIONS && r < 16; r++) {
    float target = (level >= 1 && focus.row != r) ? 0.0f : 1.0f;
    lineFocusA[r] = anim_spring(lineFocusA[r], target, dt, NV_SPRING_FOCUS);
  }
  if (onePg()) {
    barK[SEC_SEASONS] = anim_spring(barK[SEC_SEASONS], barAwake(SEC_SEASONS), dt, NV_SPRING_BLUR);
    barK[SEC_TABS_INFO] = anim_spring(barK[SEC_TABS_INFO], barAwake(SEC_TABS_INFO), dt, NV_SPRING_BLUR);
    for (int c = 0; c < BAR_CHECKS; c++) {
      float on = c < sectionN(SEC_SEASONS) && episodes_season_watched(idx, seasonEm(c));
      checkK[c] = glideSettle > 0 ? on : anim_spring(checkK[c], on, dt, NV_SPRING_BLUR);
    }
  }
  { for (int k = 0; k < 8; k++)
      tabSelA[k] = anim_spring(tabSelA[k], k == tabInfo ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  }
  for (int r = 0; r < N_SECTIONS; r++)
    for (int c = 0; c < sectionN(r) && c < N_ITEMS; c++) {
      float target = (level >= 1 && focus_index(&focus, r, c)) ? 1.0f : 0.0f;
      animFocus[r][c] = anim_spring(animFocus[r][c], target, dt,
                                 target > animFocus[r][c] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
    }

  // --- HORIZONTAL scroll of the focused row ----------------------------------
  // Two rules, both from the web source (`getHorizontalTrackScrollLeft`): the
  // episode row SNAPS the focused card to the left margin; the others only
  // scroll as much as needed, with 24px of slack at the edges.
  { int r = focus.row;
    if (r >= 0 && r < N_SECTIONS && sectionN(r) > 0) {
      float x = xItem(r, focus.column) - NV_DETP_X;
      float w = widthItem(r, focus.column);
      float view = NV_SCREEN_W - NV_DETP_X * 2;
      float target = scrollSec[r];
      if (r == SEC_EPISODES) target = x;
      else {
        // Focused pill: the row goes back to the start. The pills do not scroll
        // together with the cards (they sit on their own fixed line), so leaving
        // an old card's scroll hanging would hide the first card as soon as the
        // focus went up to the selector.
        if (r == SEC_COMMENTS && focus.column < nPillsWith()) target = 0.0f;
        // The two panel sections NEVER scroll horizontally: the column is a
        // position INSIDE a drawing of fixed width, not an item that can leave
        // the screen. Without this line the general rule below pushed the whole
        // section 24 px to the left as soon as the focus left column 0.
        else if (EH_AUD(r) || r == SEC_PHRASES) target = 0.0f;
        else if (focus.column == 0) target = 0.0f;
        else if (x + w > target + view - 24.0f) target = x + w - view + 24.0f;
        else if (x < target + 24.0f)             target = x - 24.0f;
      }
      if (target < 0.0f) target = 0.0f;
      scrollSec[r] = anim_spring2(&velSec[r], scrollSec[r], target, dt, NV_SPRING2_SCROLL);
    }
    // The episode row scrolls BEHIND the season tab even without the focus: it
    // is what gives the selector the visual response it lost when it stopped
    // dragging the focus along.
    if (r != SEC_EPISODES && sectionN(SEC_EPISODES) > 0 &&
        epAnchor < focus.nColumns[SEC_EPISODES]) {
      float ax = xItem(SEC_EPISODES, epAnchor) - NV_DETP_X;
      if (ax < 0.0f) ax = 0.0f;
      // The row is BORN on its episode. Starting at the first one, it slid past
      // the others while the page was still appearing.
      if (epBorn > 0 || app_snap_held()) {
        if (epBorn > 0) epBorn--;
        scrollSec[SEC_EPISODES] = ax; velSec[SEC_EPISODES] = 0.0f;
      }
      scrollSec[SEC_EPISODES] = anim_spring2(&velSec[SEC_EPISODES],
                                            scrollSec[SEC_EPISODES], ax, dt,
                                            NV_SPRING2_SCROLL);
    } }

  // --- VERTICAL scroll ------------------------------------------------------
  // The top of the focused group goes to 33% of the usable height (40% on the
  // tabs). It is the web's rule, not a "scroll as needed": verified on the four
  // groups.
  float targetY = 0.0f;
  int epSpot = epSpotWanted();
  int restWants = !epSpot, logoWants = 1;
  epSpotA = anim_spring(epSpotA, epSpot ? 1.0f : 0.0f, dt, NV_SPRING_BLUR);
  if (onePg()) {
    int r = level >= 1 && focus.row >= 0 && focus.row < N_SECTIONS ? focus.row : -1;
    float rest = tabsFirst() ? ONE_PG_REST_BAR : ONE_PG_REST_EPS;
    restBar = dropNow || glideSettle > 0 ? rest : anim_spring(restBar, rest, dt, NV_SPRING_SCREEN);
    float w = r >= 0 ? rowWin[r] : ONE_PG_TOP;
    targetY = r >= 0 ? groupTop[r] - w : leaving ? 0.0f : -ONE_PG_DROP;
    { float words = r < 0, near_ = r >= 0 && !epSpot;
      if (dropNow || anim_policy_reduced) { buttonsK = words; tabsK = near_; }
      buttonsK = anim_spring(buttonsK, words, dt, NV_SPRING_BLUR);
      tabsK = anim_spring(tabsK, near_, dt, NV_SPRING_SCREEN); }
    if (dropNow) { scrollY = targetY; velY = 0.0f; dropNow = 0; }
    if (r == SEC_PHRASES && series_quotes_n() > 1 && phrasesAlt > ONE_PG_BOTTOM - w)
      targetY += (phrasesAlt - (ONE_PG_BOTTOM - w)) * (float)series_quotes_selected()
                     / (float)(series_quotes_n() - 1);
    winTop = anim_spring2(&velWin, winTop, w, dt, NV_SPRING2_SCROLL);
    restWants = !epSpot && w > ONE_PG_TOP - 37.0f;
    logoWants = w > NV_ONE_LOGO_BASE + 34.0f;
  }
  else if (epSpot) targetY = NV_DETP_EP_Y - EP_SPOT_CARDS_Y;
  else if (level >= 1 && focus.row >= 0 && focus.row < N_SECTIONS) {
    // Aims at the top of the CONTENT (the rail), not the group's: the section
    // header stays above and comes onto the screen along, for free. It is what
    // focusInList does on the web — `target.closest(".movie-cast-track, ...")`.
    float maxY = docEnd - NV_SCREEN_H;
    targetY = contentSec[focus.row] - NV_SCREEN_H * targetSec[focus.row];
    // THE QUOTES ARE A TALL LIST INSIDE A SINGLE ROW, and this page's scroll only
    // knows how to aim at the TOP of the focused row. With six quotes the panel
    // goes past the screen height and the last ones would stay below the fold,
    // chosen by the D-pad and invisible — the same defect that forced the
    // audience to become three rows, which here cannot be solved the same way
    // because the quotes are a list, not three blocks with their own names.
    //
    // So the row PANS: the target slides from the top to the end of the panel as
    // the choice goes down. Proportional, and not per quote, because each one's
    // height depends on how many lines the line of dialogue took and the only
    // number the module returns is the TOTAL.
    if (focus.row == SEC_PHRASES && series_quotes_n() > 1) {
      float leftover = phrasesAlt - NV_SCREEN_H * 0.62f;
      if (leftover > 0.0f)
        targetY += leftover * (float)series_quotes_selected()
                       / (float)(series_quotes_n() - 1);
    }
    if (targetY > maxY) targetY = maxY;
    if (targetY < 0.0f) targetY = 0.0f;
  }
  scrollY = anim_spring2(&velY, scrollY, targetY, dt, NV_SPRING2_SCROLL);
  { float ms = dt * 1000.0f > 33.0f ? 33.0f : dt * 1000.0f;
    if (glideSettle > 0 || app_snap_held_whole() || anim_policy_reduced) ms = SWITCH_MS;
    restK = towards(restK, restWants, ms);
    spotK = towards(spotK, epSpot, ms);
    logoK = towards(logoK, logoWants, ms); }
}

// ---------------------------------------------------------------------------
// HERO
// ---------------------------------------------------------------------------
// Nothing here is an overlay on a card: the screen is full-bleed, the column
// starts at x=72 and the stack is anchored at the BOTTOM (`.detail-hero-section`
// is a flex column with `justify-content: flex-end`). Stacking from top to
// bottom makes the whole block go up and down according to the synopsis size;
// on the web it is pinned to the bottom and only the top moves.

// FOCUS COLOR of the hero buttons: the highlight color from Settings, and the
// ink of the text/glyph on top of it — dark on a light highlight, white on a
// dark one (Rec.709 luminance, the same step as the comment pills). The owner
// (20/09/2026): "nenhum botao ta ficando com a cor do accent; o texto tem que
// ser branco ou preto dependendo da cor". The buttons were pinned to
// #f5f5f5/#111, and layout.h's rule (focus = fill in the highlight color) did
// not reach here.
// The primary's words while they change ("Play" -> "Next S1E5"): out, then in.
static float inkLabel = 1.0f;
static float inkButton;   // ink of the primary's label, decided together with the background
static float focusAccent(float *r, float *g, float *b) {
  return settings_accent_ink(r, g, b);
}

// DIFFUSE GLOW BEHIND THE FOCUSED BUTTON: the side menu pill's light
// (21/09/2026) — GFX_SHADOW in the highlight color with 0.9x the height of
// spread and alpha 0.35. Only the focused button has it, so it is one blotch
// per screen; for Play it is ~0.07 of a screen of fill, far from changing the
// page's budget.
static void lightFocus(GfxRect r, float a) {
  // The light from the button table (buttons.h), so it is the SAME as the poster
  // menu's and the cards' — Play has no light of its own.
  button_light(r, 1.0f, a);
}

static void drawButton(GfxRect r, const char *rot, int icon, int focused, float a) {
  // FOCUS IS SIZE, NOT A RING.
  //
  // There used to be two focus marks stacked here and both failed on the
  // primary button: first a gfx_color 8px bigger — which FILLS, it does not
  // outline — and right after it the GFX_RING. On a button that is already
  // white the filled pill merges with it and the result is a white button 8px
  // bigger, which does not read as "selected" but as "the button changed
  // shape". That was the reported defect.
  //
  // The device solves it with scale: the focused item grows with its center
  // fixed, the factors are in NV_DETW2_FOCO_*, and there is no ring in any
  // capture. On the circular one the scale comes with the color inversion,
  // which already existed.
  int circular = (rot == NULL);
  { float k = btnScaleF >= 0.0f ? btnScaleF : (focused ? 1.0f : 0.0f);
    float sx = 1.0f + ((circular ? NV_DETW2_FOCUS_SY : NV_DETW2_FOCUS_SX) - 1.0f) * k;
    float sy = 1.0f + (NV_DETW2_FOCUS_SY - 1.0f) * k;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= sx; r.h *= sy;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
  }
  if (circular) {
    float ic;
    // THE SKIN IS THE TABLE'S (buttons.h, 21/09/2026): rest 0.14/0.15/0.17 and
    // not #222, focus highlight + ink + light. The size (scale on focus) and the
    // glyph still come from here.
    if (focused) { float fr, fg, fb; ic = focusAccent(&fr, &fg, &fb);
                  lightFocus(r, a);
                  gfx_color(r, NV_RADIUS_PILL, fr, fg, fb, a); }
    // 1.6 glass at rest: frosted veil + thin rim over the art (buttons.c).
    else { ic = 1.0f; gfx_color(r, NV_RADIUS_PILL, 0.80f, 0.82f, 0.88f, 0.26f * a);
           gfx_ring(r, NV_RADIUS_PILL, 1.5f, 1, 1, 1, 0.24f * a); }
    // The three web glyphs: library (+), watched (eye) and trailer (YouTube
    // plate). They are SVG there and do not exist in the embedded family, so
    // they come from the shader — see GFX_EYE and GFX_SOURCES. Before they were
    // "+" and two "...", which did not say what the buttons did.
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    // REAL ICONS, from art/icones (SVG of the web app rasterized). Before, each
    // glyph was hand-drawn in the shader — a "+" of two rectangles, an eye of
    // two discs, three bars — and each was an approximation of the original.
    // Now it is the file, and the color comes from here through GFX_BRAND.
    //
    // Glyph/circle proportion MEASURED on the device: the "+" measures 32 inside
    // the 96 circle at rest and 36 inside the 110 one focused — 0.333 in both.
    // It was 0.45, from a loose capture, and the glyph almost touched the
    // border. It comes from `r` (already scaled) so the icon grows along with
    // the button.
    float g = r.w * NV_DETW2_CIRC_GLYPH;
    GfxRect ig = { cx - g * 0.5f, cy - g * 0.5f, g, g };
    if (icon == 1) {
      // The list button swaps the + for a check when the title is already saved;
      // the eye is reserved for the separate watched control right next to it.
      // The state comes from ci->inList, updated by the same flow as the button.
      const CatItem *ci = cat_item(idx);
      gfx_icon(ig, (ci && ci->inList) ? "check" : "mais", ic, ic, ic, a);
    } else if (icon == 2) {
      // WATCHED: open eye when already seen, crossed-out eye when not. Before, the
      // icon was always the same and said no state at all — it was just
      // decoration that the owner could not read ("avisar o que foi visto").
      gfx_icon(ig, cat_item_watched(cat_item(idx)) ? "visto" : "naovisto", ic, ic, ic, a);
    } else if (icon == ACTION_TRAILER) {
      gfx_icon(ig, "trailer", ic, ic, ic, a);
    } else if (icon == ACTION_SOUND) {
      // Lucide volume-2 / volume-x (deploy/app/art/icones/lucide-player).
      gfx_icon(ig, trailer_sound() ? "plr_volume-2" : "plr_volume-x", ic, ic, ic, a);
    } else if (icon == ACTION_DRAW) {
      // Lucide "shuffle" (deploy/app/art/icones/lucide/shuffle.svg).
      gfx_icon(ig, "aleatorio", ic, ic, ic, a);
    } else if (icon == ACTION_ART) {
      // FRAME WITH A MOUNTAIN: the universal "image" glyph. PNG from
      // deploy/app/art/icones like its neighbors; arte.svg describes the drawing.
      gfx_icon(ig, "arte", ic, ic, ic, a);
    } else if (icon == ACTION_RECOMMEND) {
      // PAPER PLANE — the same vocabulary as its neighbors: a PNG from
      // deploy/app/art/icones with the shape in the alpha, drawn with GFX_BRAND
      // and colored from here. It is not a font glyph and not a shape assembled
      // in the shader: the owner already rejected the hand-drawn ones ("usa SVG
      // reais", see gfx.h).
      gfx_icon(ig, "recomendar", ic, ic, ic, a);
    } else {
      gfx_icon(ig, "fontes", ic, ic, ic, a);
    }
    return;
  }
  // Primary: white with black text in BOTH states. Checked in the two device
  // captures — the center measures (255,255,255) focused and at rest, and what
  // changes between them is only the size (321x94 -> 357.6x107.8), already
  // applied to `r` up above.
  // CLEAN WHITE PILL. Here the WHOLE button was the progress bar: the part left
  // to watch received a 30% black veil, clipped at the progress point. The
  // intent was good and the clipping was right, but the result read as a
  // DISABLED BUTTON — a white pill with two thirds dimmed looks like an
  // inactive control, not "16% watched". That is what the owner saw: "esse
  // retomar ta muito feio, nem parece o mesmo app".
  //
  // The reference does not do this: the button is clean white and the progress
  // lives in the TEXT LINE right above, which this file already draws
  // ("Retomada disponivel  16%  Episodio T2E1"). The veil was redundant besides
  // being ugly — it said with ink what the line already says in words.
  // At rest white with black ink (the reference); in FOCUS the highlight color
  // with the ink that contrasts with it (focusAccent).
  // THE SKIN IS THE TABLE'S (buttons.h, 21/09/2026): the primary at rest is the
  // 0.14/0.15/0.17 surface with 235 text, and not the web reference's white
  // pill — white at rest and white in focus (default theme) were the same
  // button in two sizes, and Play fought with the focused button.
  { float ink = 235.0f / 255.0f, fr = 0.14f, fg = 0.15f, fb = 0.17f;
    if (focused) { ink = focusAccent(&fr, &fg, &fb); lightFocus(r, a); }
    gfx_color(r, NV_RADIUS_PILL, fr, fg, fb, a);
    inkButton = ink; }

  // 28x30 triangle and 21 gap to the label's ink, measured on the device
  // (x=150..177 and label at 200, inside the 96..417 pill).
  //
  // The icon+label group is CENTERED in the pill instead of anchored to the left
  // padding: focused, the pill grows and the label does not — SDL_ttf rasterizes
  // at a fixed size and there is no 28pt style in text.c's table, which is
  // another agent's file. Anchored left, the text would be visibly off-center in
  // the focused state; centered, the slack is equal on both sides.
  { float s = r.h / NV_DETW2_BTN_H;
    float iw = NV_DETW2_BTN_ICON_W * s, ih = NV_DETW2_BTN_ICON_H * s;
    int c = (int)(inkButton * 255.0f + 0.5f);
    TxtLine l = txt_line(TXT_DET_BUTTON, rot, c, c, c, 255);
    float group2 = iw + NV_DETW2_BTN_GAPI * s + l.w;
    float x = r.x + (r.w - group2) * 0.5f;
    GfxRect tri = { x, r.y + (r.h - ih) * 0.5f, iw, ih };
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, inkButton, inkButton, inkButton, a);
    txt_draw_alpha(l, x + iw + NV_DETW2_BTN_GAPI * s,
                       r.y + (r.h - l.h) * 0.5f, a * inkLabel); }
}

// 1.6: THE CIRCULARS SAY WHAT THEY DO. With the focus on one of them, its name
// and state take the place of the resume line right above the row (the only
// spot with room, see drawReminder), crossfaded on the same spring as the
// button so the line never flips. The reminder keeps its own longer caption.
static const char *labelCircular(int action) {
  const CatItem *ci = cat_item(idx);
  switch (action) {
    case ACTION_LIST:      return (ci && ci->inList) ? "Saved · OK to remove"
                                                     : "Save to Library";
    case ACTION_WATCHED:  return cat_item_watched(ci) ? "Watched · OK to unmark"
                                                    : "Mark as watched";
    case ACTION_SOURCES:     return "Choose a source";
    case ACTION_RECOMMEND: return "Recomendar";
    case ACTION_ART:       return "Change artwork";
    case ACTION_TRAILER:    return "Watch trailer";
    case ACTION_DRAW:    return "Random episode";
    case ACTION_SOUND:        return trailer_sound() ? "Mute trailer"
                                               : "Unmute trailer";
    default:              return NULL;
  }
}

static void drawButtonF(GfxRect r, const char *rot, int icon, float f, float a) {
  btnScaleF = f;
  if (f < 0.999f) drawButton(r, rot, icon, 0, a);
  if (f > 0.001f) drawButton(r, rot, icon, 1, a * f);
  btnScaleF = -1.0f;
}

// Secondary button ("Play from beginning"): button_pill from the button table
// (buttons.h), fed the eased focus. Its width still comes from
// `text + 2 x 34` (widthSecondary).

// Width of the primary button: padding 54 + icon 28 + gap 21 + text. The
// calculation is the device's and closes on the measure: with "Assistir T1:E1"
// (ink 162) it gives 319 against the 321 read in the capture. A bigger label
// grows the pill instead of overflowing under the text.
static float widthPrimary(const char *rot) {
  TxtLine l = txt_line(TXT_DET_BUTTON, rot, 0, 0, 0, 255);
  return NV_DETW2_BTN_PADX * 2 + NV_DETW2_BTN_ICON_W + NV_DETW2_BTN_GAPI + l.w;
}
static float widthSecondary(const char *rot) {
  TxtLine l = txt_line(TXT_DET_BUTTON, rot, 255, 255, 255, 255);
  return NV_DETW_BTN2_PADX * 2 + l.w;
}

// THE REMINDER BUTTON — just the clock, and green when armed.
//
// It was a pill with the alarm clock and the label "Lembrar-me" / "Lembrete
// ativo". The owner looked at the capture and asked for the opposite: "aqui ser
// so o relogio e quando tiver ativo ele ficar um verdinho bonito". So it became
// a CIRCLE of the same diameter as its neighbors (96, NV_DETW2_CIRC) — the
// action row has a single grammar, and a button of its own shape there reads as
// a piece from another app.
//
// THREE SURFACE STATES, and none of them depends on color alone:
//   off, at rest      #222 circle and light clock, still, no waves
//   ON,  at rest      EMERALD circle and dark clock, shaking, with the sound
//                     waves beside it
//   in focus          filled light circle and dark clock, the same rule as the
//                     other circulars (see drawButton: the device marks focus
//                     by SCALE plus color inversion, and not by a ring)
// Whoever does not tell green from gray reads the state by the WAVES and the
// shaking, which only exist with the reminder on. On a TV at three meters this
// redundancy is not a formality: green and gray have almost the same luminance
// for someone who sees little color, and then the only difference left is the
// shape.
//
// THE GREEN IS THE EMERALD #66bb6a FROM THE ACCENT PALETTE, not a new green —
// the same rule the Social badge already follows. See schedule_ui_color_reminder: on
// the focus's light surface it comes in darkened, because full strength would
// give 2.2:1 and vanish.
//
// THE BUTTON'S NAME. This app has no screen-reader channel (there is no TTS, no
// voice guidance), and ALL of its circulars — more, watched, sources,
// recommend — are mute: that is what turned up looking for "how the other icons
// name themselves". Instead of repeating that, the name went out on the STATE
// LINE right above the row, which with the button in focus starts saying the
// name and state. It is the only place with measured room: the hero grid comes
// from the device and a caption under the circle would touch the support line
// at 4px.
// THE GLYPH USES THE ROW'S MEASURE, 0.333, and no longer its own 0.42.
//
// The 0.42 existed because the old alarm clock, outline only, looked smaller
// than the solid "+" beside it. The math showed the compensation went the wrong
// way: with the old icon (4762 px of ink in the 128 file, against 2923 for the
// cloud and 3582 for the plane), 0.42 put 472 px2 of ink inside the 96 circle,
// against 182 for the cloud and 223 for the plane. The button was not small, it
// was shouting. With the new drawing (4054 px, see lembrete.svg) the same 0.333
// as its neighbors gives 253 px2 — inside their range, which goes from 118
// ("+") to 316 (eye). One number less, and what is left is what the row already
// used.
static void drawReminder(GfxRect r, int on, int focused, float a) {
  float cr, cg, cb, g;
  int bright = focused || on;
  { float k = btnScaleF >= 0.0f ? btnScaleF : (focused ? 1.0f : 0.0f);
    float e = 1.0f + (NV_DETW2_FOCUS_SY - 1.0f) * k;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    r.w *= e; r.h *= e;
    r.x = cx - r.w * 0.5f; r.y = cy - r.h * 0.5f;
  }
  if (focused) {
    // Highlight color, like the neighbors. `claro` now says whether the SURFACE
    // is light — it is from that that schedule_ui_color_reminder picks the darkened
    // green or the full one; with no reminder armed the glyph is the contrast
    // ink.
    float fr, fg, fb, t = focusAccent(&fr, &fg, &fb);
    lightFocus(r, a);
    gfx_color(r, NV_RADIUS_PILL, fr, fg, fb, a);
    bright = t < 0.5f;
    // Glyph in the ink that contrasts with the highlight, armed or not: the
    // state goes through the waves and the shaking, not through color.
    cr = cg = cb = t; goto glyph;
  } else if (on) {
    // ARMED WITHOUT FOCUS: FULL disc in the highlight color, no outline, glyph in
    // the contrast ink — the same as focus, only at the rest size. The thin
    // white ring that was here one day "ficou feio" (owner, 21/09/2026), and the
    // previous green disc did not talk to any color on the screen. The alarm
    // clock's waves and shaking keep saying the state.
    float fr, fg, fb, t = focusAccent(&fr, &fg, &fb);
    gfx_color(r, NV_RADIUS_PILL, fr, fg, fb, a);
    cr = cg = cb = t;
    goto glyph;
  } else gfx_color(r, NV_RADIUS_PILL, 0.133f, 0.133f, 0.133f, a);
  schedule_ui_color_reminder(on, bright, &cr, &cg, &cb);
glyph:
  g = r.w * NV_DETW2_CIRC_GLYPH;
  { GfxRect ic = { r.x + (r.w - g) * 0.5f, r.y + (r.h - g) * 0.5f, g, g };
    schedule_ui_alarm(ic, on, cr, cg, cb, a, SDL_GetTicks(), reminderEm); }
}

static void drawReminderF(GfxRect r, int on, float f, float a) {
  btnScaleF = f;
  if (f < 0.999f) drawReminder(r, on, 0, a);
  if (f > 0.001f) drawReminder(r, on, 1, a * f);
  btnScaleF = -1.0f;
}

// "2025-07-14" -> "14 Jul 2025" (European order, short month). Leaves `dst`
// alone when `iso` is not a full date.
static void dataCompact(const char *iso, char *dst, size_t n) {
  static const char *EN[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
  static const char *PT[] = { "jan","fev","mar","abr","mai","jun","jul","ago","set","out","nov","dez" };
  int y, m, d;
  if (!iso || strlen(iso) < 10 || sscanf(iso, "%4d-%2d-%2d", &y, &m, &d) != 3) return;
  if (m < 1 || m > 12 || d < 1 || d > 31) return;
  snprintf(dst, n, "%d %s %d", d, settings_lang_english() ? EN[m - 1] : PT[m - 1], y);
}

// Loose year from the `meta` field ("2025 · 1 h 54 min" -> "2025" and "1 h 54 min").
static void splitMeta(const char *meta, char *year, size_t in, char *rest, size_t nr) {
  year[0] = 0; rest[0] = 0;
  if (!meta || !meta[0]) return;
  const char *sep = strstr(meta, "\xc2\xb7");        // U+00B7
  if (!sep) { snprintf(year, in, "%s", meta); return; }
  size_t n = (size_t)(sep - meta);
  while (n && (meta[n-1] == ' ')) n--;
  if (n >= in) n = in - 1;
  memcpy(year, meta, n); year[n] = 0;
  const char *r = sep + 2;
  while (*r == ' ') r++;
  snprintf(rest, nr, "%s", r);
}

// IMDb badge: 60x30, radius 4, yellow #f6c700 with black "IMDb" inside; the
// rating comes 8px later, in rgb(179,179,179) — the SAME color as the rest of
// the line, and not white. Measured in the two device captures (badge at
// x=628..687 on the series and 714..773 on the movie, always y=938..967).
//
// It is NOT the 109x60 this file carried from the web: there the logo is 60
// TALL and here the whole badge is 30. With the web's value the badge was twice
// the size of the line it lives on.
//
// The mark is still DRAWN (rectangle + text) and not rasterized from the SVG:
// the app does not bundle SVG and the file does not get in without reinstalling
// the ipk. It is the only point of the badge that is not 1:1.
//
// The rating comes out with a decimal COMMA ("7,8"), as in the reference — C's
// "%.1f" writes a point and the whole line is in Portuguese.
static float drawBadgeImdb(float x, float yCenter, int rating, float a) {
  if (rating <= 0) return 0.0f;
  return badge_imdb(x, yCenter - BADGE_H * 0.5f, rating, 0, a);
}

// OUTLINE badge of the second meta line. It carries TWO things inside the same
// box — age rating and production status —, separated by a vertical bar:
// "TV-MA | RENOVADA" on the series, "R | LANÇADO" on the movie. The rating
// comes out in rgb(179,179,179) and the status in WHITE, which makes the eye
// read first what matters.
//
// Before they were two loose things on the line and the outline was faked with
// a solid rectangle 1px bigger underneath — which only works on a flat
// background. Here it is GFX_RING, which draws a real outline and lets the art
// show through the middle, as on the device.
//
// `dir` can be NULL: without a status the badge has only the rating and NO
// divider. There is no fallback value — the CatItem has no status field, and
// stamping "LANÇADO" on everything would be invented data, which already cost
// dearly here.
static float drawBadgeMeta(float x, float y, const char *left, const char *dir,
                             float a) {
  if (!dir || !dir[0]) {
    // An isolated rating is a badge, not an outline of another height. The
    // composite case (rating + status) keeps its own divider.
    return badge_draw(x, y + (NV_DETW2_BADGE_H - BADGE_H) * 0.5f, left,
                          BADGE_NEUTRAL, a);
  }
  TxtLine le = txt_line(TXT_COND_DET_META2, left, 179, 179, 179, 255);
  TxtLine ld = { 0, 0, 0 };
  float w = NV_DETW2_BADGE_PADX * 2 + le.w;
  if (dir && dir[0]) {
    ld = txt_line(TXT_COND_DET_META2, dir, 255, 255, 255, 255);
    w += NV_DETW2_DIV_PAD * 2 + NV_DETW2_DIV_W + ld.w;
  }
  GfxRect box = { x, y, w, NV_DETW2_BADGE_H };
  gfx_rect(box, 0, GFX_RING, 0, NV_DETW2_BADGE_BORDER / NV_DETW2_BADGE_H, 0,
           NV_DETW2_BADGE_R / NV_DETW2_BADGE_H, 0.42f, 0.42f, 0.42f, a);
  float cx = x + NV_DETW2_BADGE_PADX;
  float cy = y + NV_DETW2_BADGE_H * 0.5f;
  txt_draw_alpha(le, cx, cy - le.h * 0.5f, a);
  cx += le.w;
  if (dir && dir[0]) {
    GfxRect bar = { cx + NV_DETW2_DIV_PAD, cy - NV_DETW2_DIV_H * 0.5f,
                    NV_DETW2_DIV_W, NV_DETW2_DIV_H };
    gfx_color(bar, 0.0f, 0.42f, 0.42f, 0.42f, a);
    cx += NV_DETW2_DIV_PAD * 2 + NV_DETW2_DIV_W;
    txt_draw_alpha(ld, cx, cy - ld.h * 0.5f, a);
  }
  return w;
}

// Separator dot: a disc of 6, and not the web's 1x14 little bar. There are two
// uses with the SAME shape and different colors, and the color difference is
// what groups the line: between genres it is rgb(179,179,179) (the color of the
// text itself, because there it is a "•" of the sentence) and between GROUPS it
// is rgb(128,128,128), more muted.
static void drawPoint(float x, float yCenter, float lum, float a) {
  GfxRect pt = { x, yCenter - NV_DETW2_POINT_D * 0.5f,
                 NV_DETW2_POINT_D, NV_DETW2_POINT_D };
  gfx_color(pt, 0.5f, lum, lum, lum, a);
}

// IS THE WHOLE TITLE WATCHED? A movie: the same answer as its Home check. A
// show: its history, never `progress` (that is one episode's). When the last
// aired episode is marked or played here, the history learns it on the spot, so
// the eye button and the Home check agree without waiting for the next sync.
static int titleWatched(const CatItem *ci) {
  if (!ci) return 0;
  if (!ehSeries()) return cat_item_watched(ci);
  if (cat_item_history(ci)) return 1;
  if (!episodes_show_complete(idx)) return 0;
  cat_item_set_watched(ci, 1);
  return 1;
}

// The watched disc and the word beside it. Returns the width.
static float drawWatched(float x, float yc, float a) {
  float d = 30.0f;
  TxtLine l = txt_line(TXT_COND_DET_META2, i18n("Watched"), 255, 255, 255, 255);
  card_watched_disc(x, yc - d * 0.5f, d, a);
  txt_draw_alpha(l, x + d + 12.0f, yc - l.h * 0.5f, a);
  return d + 12.0f + l.w;
}

// THE LOGO ALONE, in the bottom-left corner, as the other app does while the
// trailer plays: half the size of the hero's logo, base 96 px from the bottom.
static void logoCinema(float a) {
  const char *fileLogo = logoOf(idx);
  GLuint texLogo = fileLogo ? tex_get_larg_any(fileLogo, onePg() ? 620.0f : NV_DETW_LOGO_MAXW) : 0;
  float baseY = NV_SCREEN_H - 96.0f;
  if (a <= 0.005f) return;
  if (texLogo) {
    float asp = tex_aspect(fileLogo);
    float h, w;
    if (asp <= 0.0f) asp = 2.5f;
    h = NV_DETW_LOGO_H * 0.62f; w = h * asp;
    if (w > NV_DETW_LOGO_MAXW * 0.5f) { w = NV_DETW_LOGO_MAXW * 0.5f; h = w / asp; }
    gfx_tex_aspect_current = 0.0f;
    { GfxMode m = tex_brand_dark(fileLogo) ? GFX_BRAND : GFX_TEXT;
      gfx_rect((GfxRect){ NV_DETW2_X, baseY - h, w, h }, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
  } else {
    const CatItem *ci = cat_item(idx);
    const char *name_str = ci ? ci->title_text : NULL;
    if (name_str && name_str[0]) {
      TxtLine t2 = txt_line_cut(TXT_COND_TITLE2, name_str, 255, 255, 255, 255, NV_DETW_LOGO_MAXW * 0.5f);
      txt_draw_alpha(t2, NV_DETW2_X, baseY - t2.h, a);
    }
  }
}

// "READY" BESIDE PLAY (Nuvio Arc's tick, Nuvio KE's Ready line): what pressing
// Play will start, without opening Sources. It says nothing while the addons
// are still answering, because the best source can still change: one fade-in
// with the final answer, at the end of a row that does not move for it.
static void drawReady(const CatItem *ci, float x, float yc, float a) {
  // `spec` and `cached` are the answer on the screen, `next` the newest one: a new
  // search, or another answer, fades the old line out first.
  static char  shown[64], spec[128], next[128];
  static int   cached, nextCached, valid;
  static Uint32 checked, last;
  static float seen;
  Uint32 now = SDL_GetTicks();
  float ms = (float)(now - last), ga;
  last = now;
  if (!ci || !settings_ready_line()) return;
  if (strcmp(shown, ci->imdb)) {
    snprintf(shown, sizeof shown, "%s", ci->imdb);
    valid = 0; checked = 0; seen = 0.0f;
  }
  if (ms > 33.0f) ms = 33.0f;
  if (!checked || now - checked >= 250u) {
    const Stream *s = addons_busy() ? NULL : stream_item(stream_would_play(cat_id_source(ci)));
    checked = now | 1u;
    // A new search for another episode keeps nothing on screen from the old one.
    valid = s != NULL;
    if (s) {
      const char *hdr = s->dolbyVision ? "Dolby Vision" : badges_source_hdr(s->badges);
      size_t k;
      nextCached = !s->outsideCache;
      if (s->height_px >= 2160) snprintf(next, sizeof next, "4K");
      else if (s->height_px > 0) snprintf(next, sizeof next, "%dp", s->height_px);
      else next[0] = 0;
#define READY_ADD(...) do { k = strlen(next); \
      if (k) { snprintf(next + k, sizeof next - k, "  \xc2\xb7  "); k = strlen(next); } \
      snprintf(next + k, sizeof next - k, __VA_ARGS__); } while (0)
      if (hdr && hdr[0] && strcasecmp(hdr, "SDR")) READY_ADD("%s", hdr);
      if (s->dolbyAtmos) READY_ADD("Atmos");
      if (s->sizeMB >= 1024) READY_ADD("%.1f GB", s->sizeMB / 1024.0);
      else if (s->sizeMB > 0) READY_ADD("%ld MB", s->sizeMB);
#undef READY_ADD
    }
  }
  if (seen <= 0.0f && valid) { snprintf(spec, sizeof spec, "%s", next); cached = nextCached; }
  { int stays = valid && cached == nextCached && !strcmp(spec, next);
    seen = anim_policy_reduced ? (float)stays : anim_clamp(seen + (stays ? ms / 320.0f : -ms / 160.0f), 0.0f, 1.0f); }
  if (seen <= 0.0f) return;
  x = glide(GL_READY, x, &ga);
  a *= anim_smooth(seen);
  { TxtLine t1 = txt_line(TXT_COND_CAPTION, cached ? "Ready to play" : "Not cached yet", 255, 255, 255, 255);
    TxtLine t2 = txt_line(TXT_COND_HERO_META, spec, 196, 199, 206, 255);
    float d = 30.0f, h = t1.h + (spec[0] ? t2.h + 2.0f : 0.0f), y = yc - h * 0.5f;
    if (x + d + 12.0f + t1.w > NV_SCREEN_W * 0.80f) return;
    // The veil thins out here and the art can be bright: a soft shadow under the
    // two lines keeps them readable without a visible box.
    { float w = d + 12.0f + (t1.w > t2.w ? t1.w : t2.w);
      gfx_rect((GfxRect){ x - 60.0f, yc - 82.0f, w + 120.0f, 164.0f }, 0, GFX_SHADOW,
               1.0f, 0, 0, 0.5f, 0, 0, 0, 0.62f * a); }
    if (cached) {
      gfx_color((GfxRect){ x, yc - d * 0.5f, d, d }, 0.5f, 0.18f, 0.72f, 0.42f, a);
      gfx_icon((GfxRect){ x + 6.0f, yc - 9.0f, 18.0f, 18.0f }, "check", 1, 1, 1, a);
    } else gfx_ring((GfxRect){ x, yc - d * 0.5f, d, d }, 0.5f, 3.0f, 0.80f, 0.81f, 0.84f, a);
    txt_draw_alpha(t1, x + d + 12.0f, y, a);
    if (spec[0]) txt_draw_alpha(t2, x + d + 12.0f, y + t1.h + 2.0f, a); }
}

// --- THE 2.0 PAGE'S BUTTONS ARE WORDS (title_word.h) ---------------------------
// Which words, what each one is set to, and where it stands. What OK does on each is
// decided by actionEm(), the same as for the older pages' buttons.

static void howLong(char *d, size_t size, int min) {
  if (min >= 60) snprintf(d, size, i18n("%dh %dmin"), min / 60, min % 60);
  else if (min > 0) snprintf(d, size, i18n("%d min"), min);
  else d[0] = 0;
}
// The one that plays, how much of it has been watched (0..1), and how long it is from
// the start. `dur` is the film's runtime.
static float wordPlay(const CatItem *ci, const char *dur, TitleWord *w, char *whole, size_t nWhole) {
  int t = 0, e = 0, of = 0, series = ehSeries(), min = series ? 0 : cat_minutes(dur), pct = 0, left = 0;
  char time_[48] = "", code[24] = "";
  const char *word = "Play";
  memset(w, 0, sizeof *w);
  if (series && episodeTarget(&t, &e, &of) && t > 0 && e > 0) {
    snprintf(code, sizeof code, i18n("S%d E%d"), t, e);
    for (int k = 0, n = cat_n_episodes(idx); k < n; k++) {
      const CatEp *ep = cat_episode(idx, k);
      if (ep && ep->season == t && ep->episode2 == e) { min = cat_minutes(ep->duration); break; }
    }
    if (of == 2) word = "Resume";
    else if (of == 3) word = "Play next";
    if (of == 2) {      // the same two places episodeTarget() took the episode from
      ProgLog r;
      if (progLocalDaSeries(ci, &r) && r.season == t && r.episode2 == e && r.durSec > 0) {
        pct = (int)(prog_fraction(&r) * 100.0 + 0.5); left = (int)((r.durSec - r.posSec) / 60.0 + 0.5);
      } else if (ci && ci->season == t && ci->episode2 == e) { pct = ci->progress; left = ci->remainingMin; }
    }
  } else if (!series && ci && ci->progress > 0 && ci->progress < 90) {
    word = "Resume"; pct = ci->progress; left = ci->remainingMin;
  }
  if (pct < 0 || pct >= 90) pct = left = 0;
  if (pct > 0 && min > 0 && left <= 0) left = (min * (100 - pct) + 50) / 100;
  if (pct > 0 && left > 0 && min <= 0) min = (left * 100 + (100 - pct) / 2) / (100 - pct);
  if (pct > 0 && min > 0 && left < 1) left = 1;
  howLong(whole, nWhole, min);
  if (left >= 60) snprintf(time_, sizeof time_, i18n("%dh %dmin left"), left / 60, left % 60);
  else if (left) snprintf(time_, sizeof time_, i18n("%d min left"), left);
  else snprintf(time_, sizeof time_, "%s", whole);
  // Already playing, in the corner: the same word only brings it back.
  if (ci && player_mini_is(ci->imdb, t, e)) { word = "Full screen"; snprintf(time_, sizeof time_, "%s", i18n("Playing")); }
  snprintf(w->word, sizeof w->word, "%s", i18n(word));
  snprintf(w->value, sizeof w->value, "%s%s%s", code, code[0] && time_[0] ? " \xc2\xb7 " : "", time_);
  return pct / 100.0f;
}
// What Play will start, without opening the sources: a tick when it starts at once.
static void wordSource(const CatItem *ci, TitleWord *w) {
  static char of[64];
  static TitleWord got;
  static Uint32 checked;
  Uint32 now = SDL_GetTicks();
  if (!checked || now - checked >= 250u || strcmp(of, ci ? ci->imdb : "")) {
    const char *id = ci ? cat_id_source(ci) : "";
    int busy = addons_busy();
    const Stream *s = busy || !ci ? NULL : stream_item(stream_would_play(id));
    checked = now ? now : 1u;
    snprintf(of, sizeof of, "%s", ci ? ci->imdb : "");
    memset(&got, 0, sizeof got);
    if (!settings_ready_line()) snprintf(got.value, sizeof got.value, "%s", i18n("Choose"));
    else if (s) {
      const char *hdr = s->dolbyVision ? "Dolby Vision" : badges_source_hdr(s->badges);
      char *d = got.value;
      size_t k = 0, size = sizeof got.value;
      got.sign = s->outsideCache ? WORD_WAIT : WORD_READY;
      if (s->outsideCache) k = (size_t)snprintf(d, size, "%s", i18n("Not cached yet"));
      if (s->height_px > 0 && k < size)
        k += (size_t)snprintf(d + k, size - k, s->height_px >= 2160 ? "%s4K" : "%s%dp", k ? ", " : "", s->height_px);
      if (hdr && hdr[0] && strcasecmp(hdr, "SDR") && k < size) {
        const char *more = strstr(hdr, " source");
        k += (size_t)snprintf(d + k, size - k, "%s%.*s", k ? " " : "", more ? (int)(more - hdr) : 23, hdr);
      }
      if (s->dolbyAtmos && k < size) k += (size_t)snprintf(d + k, size - k, "%sAtmos", k ? ", " : "");
      if (!k) snprintf(d, size, "%s", i18n("Ready to play"));
    } else snprintf(got.value, sizeof got.value, "%s", i18n(busy ? "Searching" : ci && stream_none_for(id) ? "No sources" : "Choose"));
  }
  *w = got;
}
static void wordOf(int action, const CatItem *ci, const char *whole, TitleWord *w) {
  const char *word = "", *value = "";
  memset(w, 0, sizeof *w);
  switch (action) {
    case ACTION_START:     word = "Start over";  value = whole[0] ? whole : "From the beginning"; break;
    case ACTION_REMEMBER:  word = "Reminder";    value = reminderOn(ci) ? "On" : "Off";
      if (isFilm(ci)) {
        char of[64];
        filmReminds(ci, of, sizeof of);
        if (of[0]) snprintf(w->value, sizeof w->value, "%s \xc2\xb7 %s", i18n(value), of);
      } break;
    case ACTION_LIST:      word = "Library";     value = ci && ci->inList ? "Saved" : "Not saved"; break;
    case ACTION_WATCHED:   word = "Watched";     value = cat_item_watched(ci) ? "Yes" : "Not yet"; break;
    case ACTION_SOURCES:   wordSource(ci, w);    word = "Source"; break;
    case ACTION_RECOMMEND: word = "Recommend";   value = "To a friend"; break;
    case ACTION_ART:       word = "Artwork";
      value = ci && (art_pick_bg(ci->imdb) || art_pick_logo(ci->imdb)) ? "Your pick" : "Automatic"; break;
    case ACTION_TRAILER:   word = "Trailer";     value = hasSound() ? "Full screen" : "Watch"; break;
    case ACTION_DRAW:      word = "Shuffle";     value = "Any episode"; break;
    case ACTION_SOUND:     word = "Sound";       value = trailer_sound() ? "On" : "Off"; break;
  }
  snprintf(w->word, sizeof w->word, "%s", i18n(word));
  if (!w->value[0]) snprintf(w->value, sizeof w->value, "%s", value == whole ? value : i18n(value));
}
#define WORDS_END (NV_SCREEN_W - 64.0f)   // the box of the last word may end here
static GfxRect wordSources;     // the list of sources opens out of it
GfxRect detail_sources_rect(void) { return wordSources; }
static void drawWords(const CatItem *ci, const char *dur, float y, float a) {
  static int of = -1;
  TitleWord w[DET_NBTN_ANIM];
  float wide[DET_NBTN_ANIM], x0 = NV_DETW2_X, end_ = x0, x, shift = 0.0f, shade, watched, accent[3], ga;
  char whole[48];
  int n = nButtons(), src = -1, still = of != idx || glideSettle > 0 || app_snap_held_whole();
  if (n > DET_NBTN_ANIM) n = DET_NBTN_ANIM;
  if (button >= n) button = n - 1;     // another title, with fewer of them
  of = idx;
  drawingButtons = 1;
  watched = wordPlay(ci, dur, &w[0], whole, sizeof whole);
  for (int i = 0; i < n; i++) {
    if (i) wordOf(actionEm(i), ci, whole, &w[i]);
    if (i && actionEm(i) == ACTION_SOURCES) src = i;
    wide[i] = title_word_w(&w[i], i == 0);
    end_ += wide[i] + (i ? TITLE_WORD_GAP : 0.0f);
  }
  // Too many for the screen: the source says less, and after that the row moves along.
  while (end_ > WORDS_END && src >= 0) {
    float before = wide[src];
    char *space = strchr(w[src].value, ' ');
    if (!source_card_shorten(w[src].value)) {
      if (w[src].sign != WORD_READY || !space) break;
      *space = 0;
    }
    wide[src] = title_word_w(&w[src], 0);
    end_ += wide[src] - before;
  }
  x = x0;
  for (int i = 0; i <= button; i++) x += wide[i] + (i ? TITLE_WORD_GAP : 0.0f);
  if (x > WORDS_END) shift = x - WORDS_END;
  shift = glide(GL_SHIFT, shift, &ga);
  settings_accent(&accent[0], &accent[1], &accent[2]);
  film_light_lend(accent);
  // The art can be bright here, past the page's own shade on the left.
  shade = glide(GL_SHADE, end_, &ga) - x0;
  gfx_rect((GfxRect){ x0 - shift, y - 150.0f, shade + 260.0f, TITLE_WORD_H + 300.0f }, 0,
           GFX_SHADOW, 1.0f, 0, 0, 0.5f, 0, 0, 0, 0.66f * a);
  x = x0;
  for (int i = 0; i < n; i++) {
    int action = actionEm(i);
    GfxRect r = { x, y, wide[i], TITLE_WORD_H };
    ga = 1.0f;
    if (i) r.x = glide(action == ACTION_START ? GL_START : action == ACTION_REMEMBER ? GL_REMEMBER : GL_BUTTONS + action, x, &ga);
    r.x -= shift;
    { float seenA; r.w = glide(GL_WIDE + action, wide[i], &seenA); }
    if (action == ACTION_SOURCES) wordSources = r;
    title_word_draw(action, &w[i], r, focusBtnA[i], i ? -1.0f : watched, a * ga, still);
    if (a > 0.3f) pointer_target(r.x, r.y, r.w, r.h, pointerDetail, NULL, -1, i);
    x += wide[i] + TITLE_WORD_GAP;
  }
  film_light_back();
  drawingButtons = 0;
}

// 2.0: how much of the text BESIDES the logo is on screen (the episode spotlight
// takes its place, and a tall group climbs over it) and how much of the logo.
static float copyRest = 1.0f, copyLogo = 1.0f;
static void heroWeb(float a, float offset) {
  const float aWhole = a;
  if (a <= 0.005f) return;
  // Coming back after an absence the block fades in whole, with each piece in its
  // place: only what arrives while it is on the screen glides.
  { static unsigned last;
    if (pageFrame - last > 1u && glideSettle < 1) glideSettle = 1;
    last = pageFrame; }
  if (onePg()) a *= copyRest;
  const CatItem *ci = cat_item(idx);

  char year[32], dur[64];
  splitMeta(sheetOf(idx), year, sizeof year, dur, sizeof dur);
  // FULL RELEASE DATE (Layout > Title page): the setting only reached the
  // episode cards, so the hero kept the bare year (Roro, 06/12). Compact and
  // day-first: "14 Jul 2025". TMDB's date arrives a moment after the page
  // opens; until then, and when it is missing, the year stays.
  if (settings_data_complete()) {
    // TMDB's date when the Details sheet has it, otherwise Cinemeta's.
    char rel[16] = "";
    const char *iso = extras_sheet_release();
    if ((!iso || strlen(iso) < 10) && ci) { desc_release(ci->imdb, rel, sizeof rel); iso = rel; }
    dataCompact(iso, year, sizeof year);
  }

  // Em serie o web escreve "Roteirista:"/"Criador:"; em filme, "Diretor:".
  char sup[192] = "";
  if (ci && ci->direction[0] && !onePg())
    snprintf(sup, sizeof sup, "%s: %s", i18n(ehSeries() ? "Writer" : "Director"),
             ci->direction);

  const char *sin = synopsisOf(idx);

  // --- COLUMN ORDER, like the owner's reference -------------------------------
  //
  // From top to bottom: logo, meta line (year, seasons, rating), genres, who
  // directed, synopsis, resume line and finally the BUTTONS.
  //
  // Before, the buttons came right below the logo and genres/rating fell in the
  // footer, which split the title's information into two blocks with the action
  // in the middle. In the reference everything that DESCRIBES the title comes
  // together and the action closes the block — that is what the owner asked for
  // when comparing the two screens.
  //
  // It stays anchored at the BASE: the synopsis changes height with the text,
  // and anchoring at the top would make the button dance from title to title.
  // THE ACTION COMES RIGHT BELOW THE LOGO, and all the text that DESCRIBES the
  // title comes together, below it.
  //
  // It was the other way round: the actions closed the block, with ~500 px of
  // text above them — the only interactive target on the screen was the one
  // farthest from the top. MEASURED on the reference (TCL, 1920x1080): logo
  // 311..473, ACTIONS 509..608, support 640..685, synopsis 700..900, meta
  // 938..970, rating/country 1003..1045.
  //
  // This does NOT reintroduce the defect that motivated the old order. That one
  // was the information SPLIT IN TWO — part above the action, part in the
  // footer. Here the action goes up and the text goes down WHOLE, in a single
  // block. This file's own constants already described this order
  // (NV_DETW_GAP_ACTIONS is literally "acoes -> Diretor:"); it was the code that
  // had drifted from the token sheet.
  //
  // It still stacks FROM BOTTOM TO TOP and anchored at the base: the synopsis
  // changes height with the text, and anchoring at the top would make the whole
  // block dance from title to title. This was CONFIRMED on the device: between
  // the series (5 synopsis lines) and the movie (4) the two meta lines land at
  // exactly the same y (938 and 999) and so does the LAST synopsis line — what
  // grows upward is the rest of the stack.
  //
  // THE NEW GRID, measured on the TCL: actions 512..606, support 649..675,
  // synopsis in steps of 40 ending with the ink at 890, meta 1
  // (genres/date/IMDb) 938..968 and meta 2 (outline badge + country)
  // 999..1048.
  //
  // THE LOOSE GENRES LINE CEASED TO EXIST: on the device the genres open the
  // first meta line, and year and rating come after them, separated by a dot.
  // Here they were two lines — one with genres only, another with year and
  // duration — and the IMDb badge sat alone against the right edge of the
  // screen, half a meter from the block of text it belongs to.
  // Progress at 90% or more is a finished title, not a resume (the player
  // uses the same 90% line). "Watched" is written on the last meta line.
  float hasResume = (ci && ci->progress > 0 && ci->progress < 90) ? 1.0f : 0.0f;
  float hSin = 0.0f;
  if (sin && !onePg()) hSin = txt_block(TXT_COND_DET_SIN, sin, 255, 255, 255, -1.0f, 0.0f,
                            NV_DETW2_TEXT_W, NV_DETW2_LD_SIN, 0.0f,
                            NV_DETW2_SIN_LINES);
  float yMeta2 = NV_DETW2_BASE - NV_DETW2_BADGE_H;
  float yMeta1 = yMeta2 - NV_DETW2_META_GAP - NV_DETW2_M1_H;
  float ySin   = yMeta1 - NV_DETW2_GAP_SIN - hSin;
  float ySup   = sup[0] ? ySin - NV_DETW2_GAP_SUP : ySin;
  float yActions = ySup - NV_DETW2_GAP_ACTIONS - NV_DETW2_BTN_H;
  // STATE LINES BLOCK, stacked from bottom to top right above the buttons.
  // There are two, and the order has a reason: the resume explains the BUTTON
  // and stays glued to it; the schedule ("Próximo episódio T2E5 · em 3 dias")
  // explains the TITLE and sits above it.
  //
  // The schedule only takes height when there is a phrase. A series with no
  // record yet, or a record with no date and no known status, pushes nothing —
  // the line disappears, and the hero stays exactly as it was.
  char agLine[200] = "";
  { const CatItem *ciAg = cat_item(idx);
    // Movies too: a followed movie's record says its next release (schedule.c).
    if (ciAg && ciAg->imdb[0])
      schedule_phrase(ciAg->imdb, agLine, sizeof agLine); }
  float yState = yActions - NV_DETW_GAP_RESUME;
  float yResume = yState, ySchedule = yState;
  if (hasResume > 0.0f) { yState -= NV_DETW_RESUME_H; yResume = yState; }
  // On the 2.0 page the schedule phrase closes the facts line instead.
  char agFact[200] = "";
  if (onePg()) { memcpy(agFact, agLine, sizeof agFact); agLine[0] = 0; }
  if (agLine[0])      { yState -= NV_DETW_RESUME_H; ySchedule = yState; }

  // Rises a few pixels while coming in: it continues the art's movement instead
  // of appearing already in place. `desloc` is the document's scroll.
  float up = (1.0f - a) * 26.0f + offset;
  // THE 2.0 PAGE: fixed lines counted from the logo down, the places Home uses,
  // so opening a title keeps the picture and the logo where they were.
  if (onePg()) {
    hasResume = 0.0f;                 // the button already says what is left
    yMeta1 = NV_ONE_TEXT_Y - 8.0f; yMeta2 = yMeta1 + 29.0f; ySin = yMeta1 + 82.0f;
    { const char *st = extras_sheet_status();
      if (!titleWatched(ci) && !(ci && (ci->age_rating[0] || ci->country[0])) && !agFact[0] &&
          !(ehSeries() && st && st[0])) ySin = yMeta1 + 46.0f; }   // no second line of facts
    { float ga; ySin = glide(GL_SYNOPSIS, ySin, &ga); }   // makes room for that line
    yActions = ONE_PG_BTN; yResume = ySchedule = yState = yActions;
    up = offset;
  }
  yMeta2 += up; yMeta1 += up; ySin += up; ySup += up;
  yResume += up; ySchedule += up; yActions += up; yState += up;

  // --- logo -----------------------------------------------------------------
  const char *fileLogo = logoOf(idx);
  // The logo is drawn 261 wide but the source art usually comes much bigger;
  // the 960 ceiling would already be enough, but when the same art also serves
  // the hero the item is promoted — that is why it goes through the same path.
  // tex_get_larg with the width the logo OCCUPIES, and not tex_get (generic
  // ceiling): with the single URL of hero_art_url_logo_larg the open card
  // already decoded this same file at ~370 px, and the cache only hands over a
  // smaller texture while it reprocesses if it has at least half of what was
  // asked. Asking for the ceiling, the logo vanished for a moment when opening
  // the title; asking for the real width, it appears at once and swaps to the
  // sharp one right after.
  GLuint texLogo = fileLogo ? tex_get_larg_any(fileLogo, onePg() ? 620.0f : NV_DETW_LOGO_MAXW) : 0;
  // THE WRITTEN NAME IS ONLY A FALLBACK. While the logo is still on its way the
  // box stays empty, and the logo comes in on a short fade — instead of the
  // name appearing and being swapped for the logo an instant later, on every
  // opening ("nao ta suave como o fundo do hero", owner, 21/09/2026). The name
  // only comes out when there is NO logo to wait for: the title has none, or the
  // cache already tried and failed.
  static char  logoWatched[600];
  static Uint32 logoSince;
  float aLogo = onePg() ? aWhole * copyLogo : a;
  if (texLogo) {
    if (!fileLogo || strcmp(logoWatched, fileLogo)) {
      snprintf(logoWatched, sizeof logoWatched, "%s", fileLogo ? fileLogo : "");
      logoSince = SDL_GetTicks();
    }
    { float f = (float)(SDL_GetTicks() - logoSince) / 260.0f;
      if (f < 1.0f) aLogo *= f < 0.0f ? 0.0f : f; }
  } else logoWatched[0] = 0;
  int showsName = !texLogo && (!fileLogo || tex_failed(fileLogo));
  static RevealArt revName;
  float aName = app_snap_held_whole() ? reveal_settled(&revName) : reveal_art(&revName, showsName, SDL_GetTicks());
  // The logo that comes after all (a second try of the network) takes over from the
  // written name in one movement: the name leaves while the logo comes in.
  { static int nameIdx = -1;
    static Uint32 nameSeen;
    static float nameWas;
    Uint32 t = SDL_GetTicks();
    if (showsName) { nameIdx = idx; nameSeen = t; nameWas = aName; }
    else {
      float gone = (float)(t - nameSeen) / 200.0f;
      aName = nameIdx == idx && gone < 1.0f && !app_snap_held_whole() && !settings_animations_reduced()
              ? nameWas * (1.0f - anim_smooth(gone)) : 0.0f;
    } }
  if (texLogo) {
    float asp = tex_aspect(fileLogo);
    if (asp <= 0.0f) asp = 2.5f;
    float maxW = onePg() ? 620.0f : NV_DETW_LOGO_MAXW;
    float h = onePg() ? NV_ONE_LOGO_H : NV_DETW_LOGO_H, w = h * asp;
    if (w > maxW) { w = maxW; h = w / asp; }
    // The logo settles above the TOP OF THE STATE BLOCK, whatever it is.
    //
    // DEFECT FIXED on 16/09, seen by the owner on an ended series: this line
    // looked only at `hasResume`. With a logo on screen, no progress and WITH a
    // schedule line ("Show ended · last episode on 13 November 2025"), the logo
    // anchored at `yActions` while the schedule was drawn one line above that —
    // that is, INSIDE the logo's box. The two things came out one on top of the
    // other.
    //
    // `yState` is already the top of the block after stacking resume and
    // schedule (zero, one or both), which is exactly the anchor that the branch
    // WITHOUT a logo, ten lines below, always used. The two branches now agree,
    // which is what stops the defect from coming back on the next new state.
    float baseLogo = (hasResume > 0.0f || agLine[0] ? yState : yActions)
                     - NV_DETW_LOGO_GAP;
    if (onePg()) baseLogo = ONE_PG_LOGO + offset;
    GfxRect r = { NV_DETW2_X, baseLogo - h, w, h };
    gfx_tex_aspect_current = 0.0f;   // the logo already comes in the right proportion
    // BLACK LOGO BECOMES WHITE. TMDB serves the same mark in a light and a dark
    // version and does NOT say which is which — there is no field for it, and
    // the web app's own ranking orders only by language and rating. When the
    // dark one falls, it shows up black on a dark backdrop and the title
    // vanishes from the screen: that is what happened with "The Invite".
    //
    // The decision is by MEASUREMENT, not by a fixed rule: tex_luminance
    // returns the mean of the opaque pixels, computed once on the decode thread.
    // Only truly dark art is tinted; a light or COLORED logo (the gold, the red)
    // passes through intact via GFX_TEXT, because flattening it to white would
    // be trading one defect for another.
    //
    // -1 = still loading: treat as light and do not tint. Erring on the side of
    // not touching the art is right while it is not known.
    { GfxMode m = tex_brand_dark(fileLogo) ? GFX_BRAND : GFX_TEXT;
      gfx_rect(r, texLogo, m, 0, 0, 0, 0.0f, 1, 1, 1, aLogo); }
  }
  if (showsName || aName > 0.01f) {
    // With no logo, the NAME. The box height stays the logo's, so that the
    // button row does not jump between a title with a logo and one without.
    const char *name_str = titleOf(idx);
    if (name_str) {
      // Same anchor as the logo: above the resume when there is one, otherwise the
      // actions. The BOX height stays the logo's, so that the action row does
      // not jump between a title with a logo and one without.
      float baseLogo = (hasResume > 0.0f || agLine[0] ? yState : yActions)
                       - NV_DETW_LOGO_GAP;
      if (onePg()) txt_name(name_str, NV_DETW2_X, ONE_PG_LOGO + offset, NV_DETW_LOGO_MAXW, aWhole * copyLogo * aName);
      else {
        float h = txt_name(name_str, NV_DETW2_X, 0.0f, NV_DETW_LOGO_MAXW, 0.0f);
        txt_name(name_str, NV_DETW2_X, baseLogo - (NV_DETW_LOGO_H - h) * 0.5f, NV_DETW_LOGO_MAXW, a * aName);
      }
    }
  }

  // --- buttons --------------------------------------------------------------
  // In FLOW, with 24px between neighbors — not the 63 that came from the web.
  // MEASURED on the device: pill 96..417, circles centered at 488.5 and 608.5
  // (step 120, diameter 96), which gives 23.5 and 24 of gap. The circles are 96
  // and not 84, and sit 1px taller than the pill (511..606 against 512..606),
  // which in practice is the same vertical center — and that is how they line up
  // here.
  //
  // Two label states, measured: "Retomar T2E3" when there is progress,
  // "Reproduzir" when there is not. (The web has a third, "Proximo T2E4", which
  // comes from the next unwatched episode — the native catalog does not keep
  // which episodes have been seen, so that state has nowhere to come from.)
  // THREE states, like the web: "Retomar TxEy" (in progress), "Próximo TxEy"
  // (first unwatched) and "Reproduzir" (never opened). The third state was
  // taken as impossible here; it is possible since extras_ep_watched exists.
  char rot[48];
  if (onePg()) drawWords(ci, dur, yActions + 2.0f, a * anim_clamp(buttonsK, 0.0f, 1.0f));
  else { int t = 0, e = 0, of = 0;
    if (ehSeries() && episodeTarget(&t, &e, &of) && t > 0 && e > 0 && of >= 2)
      // i18n IN THE FORMAT AND IN THE WORD. The assembled phrase never matches a
      // key (see lang.h), so translating only in the drawing left "Retomar
      // T1E1" in Portuguese with the interface in English — issue #12. The T/E
      // also changes: in English the abbreviation is S/E.
      snprintf(rot, sizeof rot, i18n("%s S%dE%d"),
               i18n(of == 2 ? "Resume" : "Next"), t, e);
    else if (ci && ci->progress > 0 && ci->progress < 90) snprintf(rot, sizeof rot, "Resume");
    else snprintf(rot, sizeof rot, "Play");
    // 1.6: THE BUTTON SAYS EXACTLY WHAT PLAYS. A series that was never opened
    // names its first episode ("Play S1E1"), and a resume says how much is left
    // ("Resume S1E2 · 18m left"), from the episode's or the movie's runtime.
    if (settings_style16()) {
      if (ehSeries() && of < 2 && t > 0 && e > 0 && !strcmp(rot, "Play"))
        snprintf(rot, sizeof rot, i18n("%s S%dE%d"), i18n("Play"), t, e);
      int pr = 0, minTot = 0;
      if (ci && ci->progress > 0 && ci->progress < 90) {
        if (!ehSeries()) { pr = ci->progress; minTot = cat_minutes(dur); }
        else if (of == 2 && ci->season == t && ci->episode2 == e) {
          pr = ci->progress;
          for (int k = 0, nk = cat_n_episodes(idx); k < nk; k++) {
            const CatEp *ek = cat_episode(idx, k);
            if (ek && ek->season == t && ek->episode2 == e) { minTot = cat_minutes(ek->duration); break; }
          }
        }
      }
      if (pr > 0 && minTot > 0) {
        int missing = (minTot * (100 - pr) + 50) / 100;
        char base[48]; snprintf(base, sizeof base, "%s", i18n(rot));
        if (missing < 1) missing = 1;
        if (missing >= 60)
          snprintf(rot, sizeof rot, i18n("%s · %dh %dm left"), base, missing / 60, missing % 60);
        else
          snprintf(rot, sizeof rot, i18n("%s · %dm left"), base, missing);
      }
    }
    // Already playing, in the corner: the same button only brings it back.
    if (ci && player_mini_is(ci->imdb, t, e)) snprintf(rot, sizeof rot, "Full screen"); }

  float centerBtn[DET_NBTN_ANIM] = { 0 };   // where each button's caption goes
  if (!onePg()) { float cyBtn = yActions + NV_DETW2_BTN_H * 0.5f;
    int nb = 0, n = nButtons();
    // Switching title with the focus on the last circular of a MOVIE and landing
    // on a series would leave `botao` = 3 on a row of 3 buttons: none would
    // appear focused and OK would not find an action. Fixed here, in the
    // drawing, which every frame goes through.
    if (button >= n) button = n - 1;
    float bx = NV_DETW2_X;
    float ga;
    GfxRect rp = { bx, yActions, glide(GL_PLAY, widthPrimary(rot), &ga), NV_DETW2_BTN_H };
    { static char label[48];
      static int of = -1;
      static Uint32 last;
      Uint32 now = SDL_GetTicks();
      float ms = now - last > 33u ? 33.0f : (float)(now - last);
      last = now;
      if (of != idx || glideSettle > 0 || app_snap_held_whole() || anim_policy_reduced) {
        of = idx; inkLabel = 1.0f;
        snprintf(label, sizeof label, "%s", rot);
      } else if (strcmp(label, rot)) {
        inkLabel -= ms / 90.0f;
        if (inkLabel <= 0.0f) { inkLabel = 0.0f; snprintf(label, sizeof label, "%s", rot); }
      } else inkLabel = anim_clamp(inkLabel + ms / 130.0f, 0.0f, 1.0f);
      drawButtonF(rp, label, 0, focusBtnA[nb], a);
    }
    if (a > 0.3f) pointer_target(rp.x, rp.y, rp.w, rp.h, pointerDetail, NULL, -1, nb);
    bx += rp.w + NV_DETW2_BTN_GAP; nb++;
    if (hasStart()) {
      // "Assistir do comeco" between the primary and the circulars (issue #46).
      const char *rotIni = i18n("Play from beginning");
      GfxRect rs = { glide(GL_START, bx, &ga), yActions, widthSecondary(rotIni), NV_DETW2_BTN_H };
      button_pill(rs, rotIni, NULL, focusBtnA[nb], 0, 0, a * ga);
      if (a > 0.3f) pointer_target(rs.x, rs.y, rs.w, rs.h, pointerDetail, NULL, -1, nb);
      bx += rs.w + NV_DETW2_BTN_GAP; nb++;
    }
    if (hasRemember()) {
      const CatItem *ciL = cat_item(idx);
      GfxRect rs = { glide(GL_REMEMBER, bx, &ga), cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      if (nb < DET_NBTN_ANIM) centerBtn[nb] = rs.x + rs.w * 0.5f;
      drawReminderF(rs, reminderOn(ciL), focusBtnA[nb], a * ga);
      if (a > 0.3f) pointer_target(rs.x, rs.y, rs.w, rs.h, pointerDetail, NULL, -1, nb);
      bx += NV_DETW2_CIRC + NV_DETW2_BTN_GAP; nb++;
    }
    for (; nb < n; nb++) {
      GfxRect rc = { glide(GL_BUTTONS + (actionEm(nb) & 15), bx, &ga), cyBtn - NV_DETW2_CIRC * 0.5f,
                     NV_DETW2_CIRC, NV_DETW2_CIRC };
      if (nb < DET_NBTN_ANIM) centerBtn[nb] = rc.x + rc.w * 0.5f;
      drawButtonF(rc, NULL, actionEm(nb), nb < DET_NBTN_ANIM ? focusBtnA[nb] : 0.0f, a * ga);
      if (a > 0.3f) pointer_target(rc.x, rc.y, rc.w, rc.h, pointerDetail, NULL, -1, nb);
      bx += NV_DETW2_CIRC + NV_DETW2_BTN_GAP;
    }
    drawReady(ci, bx + 8.0f, cyBtn, a); }

  // How much of the 1.6 circular caption is showing (see labelCircular). The
  // SUM of the springs and not the largest: they share one stiffness, so between
  // two circulars the sum stays at 1 while the largest dips to 0.5, and that dip
  // flashed the state line underneath on every step (Roro, 2026-12-22).
  float aSub = 0.0f;
  if (settings_style16() && level == 0 && !onePg()) {   // the words say it themselves
    int n = nButtons();
    for (int nb = 1; nb < n && nb < DET_NBTN_ANIM; nb++)
      if (labelCircular(actionEm(nb))) aSub += focusBtnA[nb];
    if (aSub > 1.0f) aSub = 1.0f;
  }

  // --- AGENDA line ----------------------------------------------------------
  // Highlight color and not white: it is the only line in the hero that talks
  // about a FUTURE date, and at 3 m it needs to set itself apart from the resume
  // right below without becoming a second title. The text already comes
  // translated and written out in full from schedule.c — there is no second date
  // formatter in this file.
  if (agLine[0]) {
    float ar, ag, ab;
    // WITH THE ALARM CLOCK IN FOCUS, this line stops talking about the TITLE and
    // talks about the BUTTON — name, state and what it really does. It is the
    // caption that a mute circular has nowhere to put, and it lands exactly at
    // the point where the eye has already gone: 37px above the button that just
    // received focus.
    //
    // The mechanism's phrase comes along on purpose. On a TV there is no
    // notification — neither webOS nor Tizen delivers anything to a closed app —
    // and "Lembrar-me" alone promises a warning that does not exist. The Agenda
    // screen already says this once; here is where the doubt arises.
    char sub[220];
    int emFocus = level == 0 && hasRemember() && actionEm(button) == ACTION_REMEMBER;
    if (emFocus && isFilm(ci)) {
      char of[64];
      filmReminds(ci, of, sizeof of);
      snprintf(sub, sizeof sub, "%s \xc2\xb7 %s", labelRemember(), of);
    } else if (emFocus) {
      snprintf(sub, sizeof sub, "%s \xc2\xb7 %s", labelRemember(),
               i18n("the notice shows up when you open the app that day"));
    } else {
      snprintf(sub, sizeof sub, "%s", agLine);
    }
    // ALWAYS WHITE (owner, 21/09/2026: "mantenha o texto sempre em branco").
    // It was the highlight color — pink on an orange gravel does not read.
    ar = ag = ab = 1.0f;
    { TxtLine l = txt_line_cut(TXT_COND_CAPTION, sub, (int)(ar * 255.0f + 0.5f),
                                   (int)(ag * 255.0f + 0.5f),
                                   (int)(ab * 255.0f + 0.5f), 255,
                                   NV_DETW2_TEXT_W);
      txt_draw_alpha(l, NV_DETW2_X, ySchedule + (NV_DETW_RESUME_H - l.h) * 0.5f,
                         hasResume > 0.0f ? a : a * (1.0f - aSub)); }
  }

  // --- 1.6 caption of the focused circular ---------------------------------
  // ONE dark pill that glides from button to button, right above the one it
  // names. Loose white text at the start of the row vanished over bright art,
  // and a pill per button overlapped two names mid-step (Roro, 2026-12-22).
  if (aSub > 0.01f) {
    int n = nButtons();
    float total = 0.0f, center = 0.0f, width = 0.0f;
    for (int nb = 1; nb < n && nb < DET_NBTN_ANIM; nb++) {
      const char *lg = labelCircular(actionEm(nb));
      if (!lg || focusBtnA[nb] <= 0.001f) continue;
      TxtLine l = txt_line(TXT_COND_CALLOUT, i18n(lg), 255, 255, 255, 255);
      total += focusBtnA[nb];
      center += focusBtnA[nb] * centerBtn[nb];
      width += focusBtnA[nb] * ((float)l.w + 48.0f);
    }
    if (total > 0.0f) {
      GfxRect p = { 0, yActions - 18.0f - 52.0f, width / total, 52.0f };
      p.x = center / total - p.w * 0.5f;
      if (p.x < NV_DETW2_X) p.x = NV_DETW2_X;
      gfx_color(p, NV_RADIUS_PILL, 0.06f, 0.065f, 0.08f, 0.92f * a * aSub);
      for (int nb = 1; nb < n && nb < DET_NBTN_ANIM; nb++) {
        const char *lg = labelCircular(actionEm(nb));
        // Only the name holding more than half of the focus is written, so two
        // names are never on screen together.
        float k = lg ? (focusBtnA[nb] / total - 0.5f) * 2.0f : 0.0f;
        if (k <= 0.0f) continue;
        TxtLine l = txt_line(TXT_COND_CALLOUT, i18n(lg), 255, 255, 255, 255);
        txt_draw_alpha(l, p.x + (p.w - l.w) * 0.5f, p.y + (p.h - l.h) * 0.5f,
                       a * aSub * k);
      }
    }
  }

  // --- resume line
  // ------------------------------------------------------------
  if (hasResume > 0.0f && aSub < 0.999f) {
    char ln[160];
    if (ci->season > 0)
      snprintf(ln, sizeof ln, i18n("Resume available   %d%%   Episode S%dE%d"),
               ci->progress, ci->season, ci->episode2);
    else
      snprintf(ln, sizeof ln, i18n("Resume available   %d%%"), ci->progress);
    TxtLine l = txt_line(TXT_COND_CAPTION, ln, 255, 255, 255, 255);
    txt_draw_alpha(l, NV_DETW2_X, yResume + (NV_DETW_RESUME_H - l.h) * 0.5f,
                       a * 0.82f * (1.0f - aSub));
  }

  // --- "Roteirista: ..." / "Diretor: ..." ------------------------------------
  // Same SIZE as the synopsis, and not a smaller one: in the reference the "R"
  // of "Roteirista" and the "C" of the synopsis measure the same 20 of cap
  // height. It was at TXT_DET_META (25) against TXT_DET_SIN (26) from a web
  // measurement, where the two lines do diverge.
  if (sup[0]) {
    TxtLine l = txt_line_cut(TXT_COND_DET_SIN, sup, 179, 179, 179, 255,
                                 NV_DETW2_TEXT_W);
    txt_draw_alpha(l, NV_DETW2_X, ySup, a);
  }

  // --- sinopse --------------------------------------------------------------
  if (sin && onePg())   // the button's caption comes up over its second line
    txt_block(TXT_COND_HERO_SIN, sin, 236, 237, 241, NV_DETW2_X, ySin, 900.0f, 37.0f,
              a * (1.0f - 0.85f * aSub), 2);
  else if (sin) txt_block(TXT_COND_DET_SIN, sin, 255, 255, 255, NV_DETW2_X, ySin,
                     NV_DETW2_TEXT_W, NV_DETW2_LD_SIN, a, NV_DETW2_SIN_LINES);

  // --- meta line 1: genres • genres  ·  year  ·  [IMDb] rating ---------------
  //
  // A single line, in the device's order. The IMDb badge goes in HERE, at the
  // end of the groups, and not against the right edge of the screen: it was
  // orphaned, more than 1000px from the text it is part of, because the
  // inherited value was NV_DETW_DIR.
  //
  // Two different separator dots, and the color difference is what groups the
  // line — see drawPoint.
  {
    float x = NV_DETW2_X, yc = yMeta1 + NV_DETW2_M1_H * 0.5f;
    const CatItem *badgeItem=cat_item(idx);
    if(badgeItem)x+=badges_draw(badges_provider(badgeItem->provName),x,yc-14,150,28,a);
    int something = 0, nFact = 0;
    float gx, ga;
    // GENRES without the first field. `genero` comes from the catalog as
    // "Programa de TV · Ação · Aventura" and the first piece is always the TYPE
    // (see catalog.c:539) — the reference does not show it on the meta line,
    // only the genres. Each one becomes its own piece with the "•" between them.
    const char *g = genreOf(idx);
    if (g) {
      const char *p = strstr(g, "\xc2\xb7");
      while (p) {
        char term[80]; size_t n;
        p += 2; while (*p == ' ') p++;
        const char *end_pos = strstr(p, "\xc2\xb7");
        n = end_pos ? (size_t)(end_pos - p) : strlen(p);
        while (n && p[n-1] == ' ') n--;
        if (n && n < sizeof term) {
          memcpy(term, p, n); term[n] = 0;
          if (something) x += NV_DETW2_BULLET_SEP * 2 + NV_DETW2_POINT_D;
          TxtLine lt = txt_line(TXT_COND_DET_SIN, term, 179, 179, 179, 255);
          gx = glide(GL_FACTS + nFact, x, &ga);
          if (nFact < 7) nFact++;
          if (something) drawPoint(gx - NV_DETW2_BULLET_SEP - NV_DETW2_POINT_D, yc, 0.702f, a * ga);   // 179
          txt_draw_alpha(lt, gx, yc - lt.h * 0.5f, a * ga);
          x += lt.w; something = 1;
        }
        p = end_pos;
      }
    }
    // YEAR. On a series the reference writes "2023-" and on a movie the full
    // date; the catalog only keeps the year in both cases (discovery.c cuts the
    // series' dash on purpose), so the year comes out. Empty when the metadata
    // has not arrived yet — and then the whole group disappears, with no
    // fallback value.
    if (year[0]) {
      if (something) x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D;
      TxtLine la = txt_line(TXT_COND_DET_SIN, year, 179, 179, 179, 255);
      gx = glide(GL_FACTS + 8, x, &ga);
      if (something) drawPoint(gx - NV_DETW2_SEP - NV_DETW2_POINT_D, yc, 0.502f, a * ga);    // 128
      txt_draw_alpha(la, gx, yc - la.h * 0.5f, a * ga);
      x += la.w; something = 1;
    }
    if (onePg() && !ehSeries() && dur[0]) {   // 2.0: the runtime follows the year
      if (something) x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D;
      TxtLine ld = txt_line(TXT_COND_DET_SIN, dur, 179, 179, 179, 255);
      gx = glide(GL_FACTS + 9, x, &ga);
      if (something) drawPoint(gx - NV_DETW2_SEP - NV_DETW2_POINT_D, yc, 0.502f, a * ga);
      txt_draw_alpha(ld, gx, yc - ld.h * 0.5f, a * ga);
      x += ld.w; something = 1;
    }
    // The catalog's IMDb rating; when the catalog has none, IMDb's own (same
    // source as the episode ratings below, imdb_ep.h).
    { int nt = (ci && badge_imdb_visible()) ? imdb_ep_rating_item(ci) : 0;
      if (nt > 0) {
        if (something) x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D;
        gx = glide(GL_FACTS + 10, x, &ga);
        if (something) drawPoint(gx - NV_DETW2_SEP - NV_DETW2_POINT_D, yc, 0.502f, a * ga);
        x += drawBadgeImdb(gx, yc, nt, a * ga);
        something = 1;
      }
    }
    // The episode the Play button points at (resume / next / focused) gets its
    // own IMDb rating right after the show's: "[IMDb] 9.0  [S6 E6] 8.7".
    if (ci && ehSeries() && badge_imdb_visible()) {
      int t = 0, e = 0;
      if (episodeTarget(&t, &e, NULL) && t > 0 && e > 0) {
        int ne = imdb_ep_rating(ci->imdb, t, e);
        if (ne > 0) {
          char et[24];
          badge_imdb_ep_tag(et, sizeof et, t, e);
          // The text column (1040), not the 640 of the synopsis: a long genre
          // list used to push the badge out and it silently disappeared.
          if (x + 14.0f + badge_imdb_ep_width(et, ne) <= NV_DETW2_X + NV_DETW2_TEXT_W) {
            x += something ? 14.0f : 0.0f;
            gx = glide(GL_FACTS + 11, x, &ga);
            x += badge_imdb_ep(gx, yc - BADGE_H * 0.5f, et, ne, 0, a * ga);
            something = 1;
          }
        }
      }
    }
    const int sources[] = { EX_TOMATOES, EX_TRAKT };
    for(int i=0;i<2;i++) {
      int n=extras_rating(sources[i]);
      if(n<=0) continue;
      // Rotten Tomatoes: FRESH tomato from 60% up, the green SPLAT below — it is
      // the site's own convention, and the icon is what gives the verdict before
      // the number. Trakt: the WORDMARK (name), not the icon.
      const char *brand;
      if(sources[i]==EX_TOMATOES) brand=extras_path_brand_name(n>=600?"tomatoes_fresh":"tomatoes_rotten");
      else brand=extras_path_brand_name("trakt_wordmark");
      GLuint logo=tex_get(brand);
      char value[20];snprintf(value,sizeof value,"%d%%",n/10);
      TxtLine lv=txt_line(TXT_COND_DET_META2,value,220,220,225,255);
      float mh=sources[i]==EX_TRAKT?22.0f:32.0f,mw=mh;
      if(logo){float ap=tex_aspect(brand);if(ap>0)mw=mh*ap;if(mw>110)mw=110;}
      if(x+24+mw+10+lv.w>NV_DETW2_X+NV_HERO_SIN_W)break;
      x+=24;
      gx=glide(GL_FACTS+12+i,x,&ga);
      // GFX_TEXT and not GFX_SNAP: SNAP ignores the texture's alpha and the tomato
      // came out with a dark square around it. TEXTO preserves the RGB and uses
      // the alpha. Trakt's wordmark is dark: it goes through GFX_BRAND, which
      // tints the alpha.
      if(logo){GfxMode m=sources[i]==EX_TRAKT&&tex_brand_dark(brand)?GFX_BRAND:GFX_TEXT;
        gfx_rect((GfxRect){gx,yc-mh*.5f,mw,mh},logo,m,0,0,0,0,.93f,.94f,.96f,a*ga);}
      else {TxtLine label=txt_line(TXT_COND_MINI,extras_source_brand(sources[i]),200,200,205,255);
        txt_draw_alpha(label,gx,yc-label.h*.5f,a*ga);mw=label.w;}
      txt_draw_alpha(lv,gx+mw+10,yc-lv.h*.5f,a*ga);x+=mw+10+lv.w;
    }
    // HOW MUCH OF THE SERIES YOU HAVE ALREADY SEEN, at the end of the meta line.
    //
    // It sits HERE and not in the state block right above the buttons because
    // that one talks about the NEXT STEP ("Retomada disponivel 42%", "Proximo
    // episodio T3E9") and this one talks about the WORK, like the year and the
    // ratings beside it. They are two subjects and the hero already stacks too
    // many lines.
    //
    // ZERO EXTRA REQUESTS: the two counters come from the top of the same
    // /shows/<id>/progress/watched response that the "seen" mark on the episode
    // card already downloads. See extras_progress_series.
    //
    // IT DOES NOT SHOW when the history has not yet arrived nor when the series
    // has not premiered — 0% there would be a statement about nothing, and
    // Trakt's denominator ("aired") already discounts what is yet to air. It
    // also does not show on a movie, where the question is different and the
    // resume bar already answers it.
    // Nor on a fully watched show: the line below already says "Watched".
    if (ehSeries() && !titleWatched(ci)) {
      int vis = 0, disp = 0;
      if (extras_progress_series(&vis, &disp)) {
        char pct[48];
        int p100 = (vis * 200 + disp) / (disp * 2);   // rounds, without float
        snprintf(pct, sizeof pct, i18n("%d%% watched · %d of %d"),
                 p100, vis, disp);
        { TxtLine lp = txt_line(TXT_COND_DET_SIN, pct, 179, 179, 179, 255);
          if (x + NV_DETW2_SEP * 2 + NV_DETW2_POINT_D + lp.w
              <= NV_DETW2_X + NV_HERO_SIN_W) {
            drawPoint(x + NV_DETW2_SEP, yc, 0.502f, a);
            x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D;
            txt_draw_alpha(lp, x, yc - lp.h * 0.5f, a);
            x += lp.w;
          } }
      }
    }
  }

  // --- meta line 2: [rating | status]  ·  duration  ·  country -------------
  //
  // The age rating and the production status live INSIDE the same outline
  // badge, with a divider between them ("TV-MA | RENOVADA", "R | LANÇADO").
  // Here the rating was a loose badge on the line above.
  //
  // STATUS: the CatItem does not have the field. It stays NULL, and the badge
  // comes out with only the rating — no divider and no fallback text. Stamping
  // "LANÇADO" on everything would repeat the mistake that already took out the
  // fixed "14" rating and the demo cast from here.
  //
  // DURATION only on a MOVIE. On a series the second field of `meta` is the
  // season count ("3 temporadas"), and the reference does not show it in the
  // hero — the ones that count seasons are the tabs right below the fold, which
  // this screen already draws. Repeating the information here would add what
  // the device took out.
  {
    float x = NV_DETW2_X, yc = yMeta2 + NV_DETW2_BADGE_H * 0.5f;
    int something = 0;
    const char *status=NULL,*raw=extras_sheet_status();
    // WATCHED: the movie, or every aired episode of the show (Roro,
    // 2026-12-22). First on the line, where the eye lands under the synopsis.
    if (titleWatched(ci)) {
      float ga = 1.0f;
      if (onePg()) glide(GL_WATCHED, x, &ga);
      x += drawWatched(x, yc, a * ga);
      something = 1;
    }
    if(ehSeries()) {
      if(!strcmp(raw,"canceled")||!strcmp(raw,"Canceled"))status="CANCELED";
      else if(!strcmp(raw,"ended")||!strcmp(raw,"Ended"))status="ENDED";
      else if(!strcmp(raw,"returning series"))status="AIRING";
      else if(!strcmp(raw,"renewed"))status="RENEWED";
    }
    if ((ci && ci->age_rating[0]) || status) {
      if (something) x += 26.0f;
      x += drawBadgeMeta(x, yMeta2, ci && ci->age_rating[0] ? ci->age_rating : status,
                           ci && ci->age_rating[0] ? status : NULL, a);
      something = 1;
    }
    if (!ehSeries() && dur[0] && !onePg()) {
      if (something) { drawPoint(x + NV_DETW2_SEP, yc, 0.502f, a);
                  x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D; }
      TxtLine ld = txt_line(TXT_COND_DET_META2, dur, 255, 255, 255, 255);
      txt_draw_alpha(ld, x, yc - ld.h * 0.5f, a);
      x += ld.w; something = 1;
    }
    if (ci && ci->country[0]) {
      if (something) { drawPoint(x + NV_DETW2_SEP, yc, 0.502f, a);
                  x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D; }
      TxtLine lp = txt_line(TXT_COND_DET_META2, ci->country, 255, 255, 255, 255);
      txt_draw_alpha(lp, x, yc - lp.h * 0.5f, a);
      x += lp.w; something = 1;
    }
    if (agFact[0]) {      // comes late on a movie, and makes room when "Watched" does
      int ir, ig, ib;
      float ga, gx;
      if (something) x += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D;
      settings_accent_text(&ir, &ig, &ib);
      TxtLine lf = txt_line_cut(TXT_COND_DET_META2, agFact, ir, ig, ib, 255,
                                NV_DETW2_X + 1200.0f - x);
      gx = glide(GL_FACTS + 23, x, &ga);
      if (something) drawPoint(gx - NV_DETW2_SEP - NV_DETW2_POINT_D, yc, 0.502f, a * ga);
      txt_draw_alpha(lf, gx, yc - lf.h * 0.5f, a * ga);
    }
  }
}

// ---------------------------------------------------------------------------
// PAGINA: temporadas, episodios, abas de informacao, elenco
// ---------------------------------------------------------------------------

// REAL number of the season at position `c`. A series that starts at 2 (which
// happens when Cinemeta does not have 1) showed "Temporada 1" pointing to 2,
// and the list below did not match the label.
static int seasonEm(int c) {
  const CatItem *ci = cat_item(idx);
  if (ci && ci->nSeasons > 0)
    return (c >= 0 && c < ci->nSeasons) ? ci->seasons[c] : ci->seasons[0];
  return c + 1;
}
static void labelSeason(int c, char *dst, size_t n) {
  int s = seasonEm(c);
  if (s == 0) snprintf(dst, n, "Specials");
  else snprintf(dst, n, i18n("Season %d"), s);
}
static float widthSeason(int c) {
  char rot[32]; labelSeason(c, rot, sizeof rot);
  TxtLine l = txt_line(TXT_COND_PLR_BODY, rot, 255, 255, 255, 255);
  return l.w + NV_DETP_TEMP_PADX * 2;
}
static float widthTabInfo(int i) {
  TxtLine l = txt_line(TXT_COND_PLR_BODY, TAB_LABEL[tabIdOf(i)], 255, 255, 255, 255);
  return l.w;
}

// HAS THIS EPISODE NOT AIRED YET?
//
// Cinemeta's `videos` lists the WHOLE season, including what is yet to premiere
// — and until now the list drew those episodes exactly like one you just had
// not seen. The card invited you to open what does not exist: OK led to a
// source search that never finds anything, and the only sign on screen was the
// ABSENCE of the Trakt rating badge, which is the same state as an obscure
// series nobody rated. Two different states drawn the same, which is the defect
// this file has already fixed three times elsewhere.
//
// THE SOURCE IS TMDB's `next_episode_to_air`, and it costs no request at all:
// it comes in the same /tv/<id> body that the page already downloads for
// networks, seasons and "mais como este" (see the schedule note in extras.h).
// What it says is the POSITION of the next episode to premiere; from there on,
// in order (season, episode), nothing has aired.
//
// WHY NOT BY THE EPISODE'S OWN DATE, which would be the obvious path:
// CatEp.data already arrives FORMATTED in full ("24 de setembro de 2026")
// because that is how the reference shows it, and the ISO is discarded at
// parse. Going back from it to a date would require recognizing month names —
// in Portuguese AND in English, because the formatting goes through i18n.
// Comparing episode position is exact and does not depend on language.
//
// WITHOUT A SCHEDULE NOTHING IS ASSERTED. An ended series, TMDB without the
// field or a response that has not arrived yet return 0, and then every
// episode goes back to being an ordinary episode. Saying "nao exibido" without
// a source would be inventing metadata, which is what PRODUCT.md forbids and
// what already took the fixed "14" rating out of here.
static int fromUnaired(const CatEp *ep, int t, int e) {
  if (!ep || t <= 0 || e <= 0) return 0;
  if (ep->season != t) return ep->season > t;
  return ep->episode2 >= e;
}
static int epNotShown(const CatEp *ep) {
  int t, e;
  const CatItem *ci = cat_item(idx);
  if (!ep || !episodes_unaired_from(idx, &t, &e)) return 0;
  return fromUnaired(ep, t, e) &&
         !(ci && watched_ep_state(cat_id_source(ci), ep->season, ep->episode2) == 1);
}

// WHAT THE SEASONS ROW DID NOT SAY.
//
// The pills were "Temporada 1 | Temporada 2 | Temporada 3" and nothing more.
// Whoever arrives at a five-season series has no way to know, without going
// down and counting cards, how many episodes each one has, how much of each
// they have seen, or that the current one is still on the air. The three
// answers are already IN MEMORY — the episode catalog, the vistoep map and the
// TMDB schedule —, and none of them costs a request.
//
// WHY A LINE AND NOT A SECOND FLOOR INSIDE THE PILL: the pill is 269x83
// MEASURED on the reference, with one 32 line; cramming a second text in there
// would force growing the piece (and the whole row with it) to say about five
// seasons what only matters for the chosen one. And the summary would change
// width with each season, making the neighboring pills dance when the focus
// moved.
//
// WHY ABOVE THE PILLS AND NOT BETWEEN THEM AND THE CARDS: between the two rows
// 43 px are left (1243 -> 1286) and the card's focus ring eats 4 of them; a
// 23 px line there sits 5 px from the ring, squeezed between two big blocks.
// Above, ~130 px are left — and it is the slot of the "Temporadas" header that
// was removed for repeating the pills' label. This text repeats nothing.
//
// AND IT FOLLOWS THE FOCUS, not OK: `temporada` is rewritten from the focused
// column every frame (detail_update), so sweeping the row with the D-pad
// keeps counting each season as it passes. It was exactly the information that
// was missing at the moment of choosing.
static void countSeason(int *total, int *watched2, int *future, int *knows) {
  const CatItem *ci = cat_item(idx);
  int target = seasonEm(season), n = cat_n_episodes(idx), i, ut, ue;
  *total = *watched2 = *future = 0;
  episodes_unaired_from(idx, &ut, &ue);
  // TRI-STATE, and that is the whole point: vistoep separates "not seen" from
  // "we do not know" (see watched_ep.h). Without a map for this series the line
  // does NOT write "0 assistidos" — it omits the clause, because zero would be
  // a statement about what nobody told us. The same reason the card does not
  // draw a "not watched" badge while Trakt has not responded.
  *knows = ci && ci->imdb[0] && watched_ep_known(cat_id_source(ci));
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idx, i);
    if (!e || e->season != target) continue;
    (*total)++;
    // SEEN WINS over not aired, as the check on the card does. It was the other way
    // round, and TMDB calls an episode "next" all through its first day: "0 of 8
    // watched" with the first one watched (Roro, 2026-12-25). Each counts once, so
    // the clauses never add up to more than the total.
    if (*knows && watched_ep_state(cat_id_source(ci), e->season, e->episode2) == 1)
      (*watched2)++;
    else if (fromUnaired(e, ut, ue)) (*future)++;
  }
}

// What the season's line says, for the walks: "1/8+6" is one watched of eight, six to air.
const char *detail_season_line(void) {
  static char s[40];
  int total = 0, watched2 = 0, future = 0, knows = 0;
  if (idx >= 0 && ehSeries()) countSeason(&total, &watched2, &future, &knows);
  snprintf(s, sizeof s, knows ? "%d/%d+%d" : "?%d/%d+%d", watched2, total, future);
  return s;
}

static void summarySeason(float x, float yPills, float a) {
  char line[192];
  int total = 0, watched2 = 0, future = 0, knows = 0;
  size_t k = 0;
  countSeason(&total, &watched2, &future, &knows);
  if (total <= 0) return;
  // The format goes through i18n BEFORE the snprintf, as the hero's progress
  // line already does: the assembled string would never match a key in the
  // table.
  //
  // WITH HISTORY THE LINE IS A FRACTION, and not two loose numbers. "24
  // episódios · 11 assistidos" forces the eye to subtract to know where the
  // person is; "11 de 24 assistidos" already IS the answer, and it is the SAME
  // form the hero's progress line uses for the whole series ("%d de %d") — the
  // same idea written the same way in both places on the screen.
  //
  // Without history no fraction is possible and the total is left, which is
  // still new information: how many episodes this season has.
  if (knows)
    k += (size_t)snprintf(line + k, sizeof line - k,
                          i18n("%d of %d watched"), watched2, total);
  else
    k += (size_t)snprintf(line + k, sizeof line - k,
                          i18n(total == 1 ? "%d episode" : "%d episodes"),
                          total);
  if (future > 0)
    snprintf(line + k, sizeof line - k,
             i18n(future == 1 ? " · %d not aired yet"
                               : " · %d not aired yet"), future);
  // #BEC0C8: the step of "label, caption, reference value" on the text ladder
  // (DESIGN.md section 2). It is not the footer floor (#9699A2) because this is
  // the information the row started giving, and not a provenance note; and it
  // is not white because white here would compete with the work's title right
  // above and with the pills' own label right below.
  { TxtLine l = txt_line(TXT_COND_DET_META2, line, 190, 192, 200, 255);
    txt_draw_alpha(l, x, yPills - NV_DETP_TEMP_SUMMARY_DY - l.h, a); }
}

// Season tab: 80 tall, radius 40 (pill), 1px border of
// rgba(255,255,255,0.16). Three MEASURED states, and not two:
//   normal      #222     text rgb(179,179,179)
//   chosen      #2d2d2d  white text
//   focused     #f5f5f5  text #111, no border
// Without the middle state, the user loses track of which season they are in as
// soon as the focus goes down to the list.
#define SEASON_CHECK 26.0f
static TxtLine barLine(int r, int c) {
  char name[48];
  if (r == SEC_SEASONS) labelSeason(c, name, sizeof name);
  else snprintf(name, sizeof name, "%s", i18n(TAB_LABEL[tabIdOf(c)]));
  return film_line(TXT_DK_END, name, 0);
}
static float barCheck(int r, int c) {
  return r == SEC_SEASONS && c >= 0 && c < BAR_CHECKS ? (SEASON_CHECK + 10.0f) * checkK[c] : 0.0f;
}
static float barWide(int r, int c) { return barLine(r, c).w + barCheck(r, c) + 2.0f * BAR_PAD; }
// Where a name is drawn: awake each has a pill around it, quiet they are plain text that
// starts at the page's edge.
static GfxRect barBox(int r, int c, float y) {
  float k = barK[r], s = BAR_SMALL + (1.0f - BAR_SMALL) * k, x = NV_DETP_X - BAR_PAD * (1.0f - k) - scrollSec[r];
  for (int i = 0; i < c; i++) x += (barWide(r, i) - 2.0f * BAR_PAD) * s + 38.0f + (2.0f * BAR_PAD + BAR_GAP - 38.0f) * k;
  return (GfxRect){ x, y, (barWide(r, c) - 2.0f * BAR_PAD) * s + 2.0f * BAR_PAD, BAR_H };
}
static void drawBarWord(int r, int c, GfxRect b, int sel, float f, float a) {
  float k = anim_clamp(barK[r], 0.0f, 1.0f), s = BAR_SMALL + (1.0f - BAR_SMALL) * k, ck = barCheck(r, c) * s;
  float accent[3], ink[3], on[3], x = b.x + BAR_PAD;
  TxtLine l = barLine(r, c);
  settings_accent(&accent[0], &accent[1], &accent[2]);
  film_light_lend(accent);
  gfx_color(b, 0.5f, 1, 1, 1, (sel ? 0.20f : 0.07f) * k * (1.0f - f) * a);
  film_fill(b, b.h * 0.5f, f, a);
  film_between(on, FILM_WHITE, film_light(FILM_LIT), sel ? k : 0.0f);
  film_between(ink, sel ? FILM_WHITE : FILM_SOFT, on, k);
  film_between(ink, ink, FILM_INK, f);
  if (ck > 1.0f) {
    float d = SEASON_CHECK * s;
    gfx_icon((GfxRect){ x, b.y + (b.h - d) * 0.5f, d, d }, "check", ink[0], ink[1], ink[2], a * checkK[c]);
  }
  if (l.tex && a > 0.003f) {
    GfxRect t = { x + ck, b.y + (b.h - l.h * s) * 0.5f, l.w * s, l.h * s };
    if (k < 0.004f || k > 0.996f) { t.x = roundf(t.x); t.y = roundf(t.y); }
    gfx_tex_aspect_current = 0;
    gfx_rect(t, l.tex, GFX_BRAND, 0, 0, 0, 0, ink[0], ink[1], ink[2], a);
  }
  film_light_back();
}
static void drawSeason(GfxRect r, int c, float f, float a) {
  char rot[32]; labelSeason(c, rot, sizeof rot);
  int sel = (c == season);
  float radius = NV_RADIUS_PILL;
  // EVERY season is a CHIP, chosen or not. Before, only the chosen one had a
  // container and the others were loose text over the background — they did not
  // read as a group of buttons, and there was no way to guess they were
  // clickable.
  //
  // MEASURED on the reference: #2D2D2D chips of 285x83; the CHOSEN one is
  // distinguished by the white TEXT (the background stays #2D2D2D), and the
  // FOCUSED one INVERTS — almost white background, dark text, NO ring.
  //
  // What was here put a white ring around it and left the middle at #2D2D2D with
  // gray 170 text: the focused item became the DIMMEST of the row, read on the
  // TV as "disabled". The inversion is the same focus language as the hero's
  // circular buttons, measured on the same reference — focus and "chosen" stop
  // colliding without needing two grays that at 3 meters nobody tells apart.
  // FIXED on 16/09/2026, the owner looking at the capture: "aqui tem que ser
  // fill quando selecionado e nao o contorno". The chosen-without-focus had a
  // #C2C4C9 ring over a #363636 middle almost equal to the others' — the ring
  // did all the work, and a ring is what the rule forbids.
  //
  // Now they are THREE FILLS of the same family, like the Library's tab bar and
  // the Serie|Episodio selector: #222 on the one that is nothing, 60% of the
  // focus surface (#939393) on the chosen one at rest, #F5F5F5 on the focused.
  // Three well-separated steps at 3 meters, and none of them is an outline.
  // The three steps in the HIGHLIGHT COLOR (layout.h): full on the focused,
  // 60% on the chosen at rest, #222 on the one that is nothing.
  float fr, fg, fb, ti = settings_accent_ink(&fr, &fg, &fb);
  { float br = sel ? fr * 0.6f : 0.133f, bg = sel ? fg * 0.6f : 0.133f,
          bb = sel ? fb * 0.6f : 0.133f;
    gfx_color(r, radius, br + (fr - br) * f, bg + (fg - bg) * f, bb + (fb - bb) * f, a); }
  // Text: light gray on the one that is nothing; over the highlight, the ink
  // that contrasts with it (ti).
  { int t = (int)(ti * 255.0f + 0.5f);
    // Both inks crossfaded: flipping halfway read as a flicker of the label.
    float w = sel ? 1.0f : f < 0.01f ? 0.0f : f > 0.99f ? 1.0f : f;
    // WHOLE SEASON WATCHED (Roro, 2026-12-22): a check before the label. It fits
    // in the pill's side padding, so the pill keeps its width and the row does
    // not move when the history arrives or the season is marked.
    float ck = episodes_season_watched(idx, seasonEm(c)) ? SEASON_CHECK + 10.0f : 0.0f;
    int k;
    for (k = 0; k < 2; k++) {
      int color = k ? t : 179;
      float al = k ? w : 1.0f - w;
      TxtLine l;
      if (al <= 0.0f) continue;
      l = txt_line(TXT_COND_PLR_BODY, rot, color, color, color, 255);
      // 500 weight on Inter Regular: a second pass half a pixel to the right.
      float lx = r.x + (r.w - l.w - ck) * 0.5f;
      if (ck > 0.0f)
        gfx_icon((GfxRect){ lx, r.y + (r.h - SEASON_CHECK) * 0.5f, SEASON_CHECK, SEASON_CHECK },
                 "check", color / 255.0f, color / 255.0f, color / 255.0f, a * al);
      txt_weight(l, lx + ck, r.y + (r.h - l.h) * 0.5f, a * al, 0.5f);
    } }
}

// The `.series-episode-overlay` gradient: vertical linear from rgba(0,0,0,0.06)
// to 0.95, with stops at 22% (0.18), 52% (0.62) and 82% (0.86). The shader has
// no mode for it — gfx.c is another agent's file — and the GFX_VEIL that exists
// darkens the left TOO, which here would wipe out half the card.
//
// It comes out in strips anchored at the BASE: each strip is a rounded
// rectangle that goes from a height to the end of the thumbnail, with the same
// absolute radius. That way the bottom corners follow the thumbnail (a strip
// with square corners would put two dark teeth outside the rounding) and the
// stacking reproduces the ramp, because compositing N layers of alpha `d`
// gives 1-(1-d)^n.
// THE CARD'S VEIL, IN ONE PASS AND WITHOUT STRIPS.
//
// There were 14 stacked rectangles, one per ramp step, each a full-width quad
// with SDF. On a 55" TV the steps SHOW: the owner sent a photo of the card with
// the strips countable by eye. Raising the number of steps does not fix it —
// the eye sees the second derivative and the seam between strips keeps showing,
// which is the same reason GFX_VEIL_LOW squares the smoothstep.
//
// The ramp did not change (the five stops of the web's `linear-gradient`); it
// just started being evaluated in the fragment. See GFX_VEIL_CARD in gfx.h. As a
// bonus that is 14 fewer fill passes per card, on a Mali-G71 that is already
// this screen's bottleneck.
//
// THE RADIUS COMES FROM THE HEIGHT, and not from min(w,h). The shader
// normalizes by `p = (uv - 0.5) * vec2(w/h, 1.0)`: the VERTICAL half-extent is
// always 0.5, so `raio * h` is the radius in pixels and the width does not
// enter the calculation (see gfx.h). Here the two came out the same by luck —
// the thumbnail is 640x414, and the smaller side IS the height —, but the wrong
// idiom has already produced four photographed defects in this repository, and
// a card narrower than tall (if the row ever changes shape) would come out with
// a capsule tip.
static void veilEpisode(GfxRect th, float a) {
  float radius = NV_DETP_EP_RADIUS / th.h;
  if (radius > 0.5f) radius = 0.5f;
  if (radius > 0.5f * th.w / th.h) radius = 0.5f * th.w / th.h;
  gfx_rect(th, 0, GFX_VEIL_CARD, 0, 0, 0, radius, 0, 0, 0, a);
}

// Episode rating: small provider, value in the foreground and a dot in the
// accent color. The previous version was a gray rectangle with the whole phrase
// at the same hierarchy; it looked like a loose caption and not like a piece of
// data on the card.
static float drawRatingEpisode(float x, float y, const char *source2,
                                 int rating, float a) {
  char value[12];
  float ar, ag, ab;
  TxtLine lf, lv;
  GfxRect badge;
  float point = 6.0f, pad = 10.0f, gap = 7.0f;
  if (rating <= 0) return 0.0f;
  snprintf(value, sizeof value, settings_lang_english() ? "%d.%d" : "%d,%d",
           rating / 10, rating % 10);
  lf = txt_line(TXT_COND_MINI, source2, 154, 159, 172, 255);
  lv = txt_line(TXT_COND_CAPTION2, value, 242, 245, 250, 255);
  badge = (GfxRect){ x, y, pad + point + gap + lf.w + gap + lv.w + pad, 28.0f };
  settings_accent(&ar, &ag, &ab);
  // Near-black background with a minimal wash of the accent: the mark stays
  // discreet over the photo and stops looking like a generic gray block.
  gfx_color(badge, 0.5f, .055f + ar * .06f, .062f + ag * .06f,
          .078f + ab * .07f, .94f * a);
  gfx_color((GfxRect){x + pad, y + (badge.h - point) * .5f, point, point},
          0.5f, ar, ag, ab, a);
  txt_draw_alpha(lf, x + pad + point + gap,
                     y + (badge.h - lf.h) * .5f + 1.0f, a);
  txt_draw_alpha(lv, x + pad + point + gap + lf.w + gap,
                     y + (badge.h - lv.h) * .5f, a);
  return badge.w + 12.0f;
}


// Episode card: 640x422, with the 640x414 thumbnail and ALL the text inside it,
// over the gradient. It is the structural difference from what was here before
// (thumbnail on top, text below, which is the Apple TV app).
// Trakt's per-episode rating from the extras table (0 = none).
static int ratingTraktEp(const CatEp *ep) {
  if (!ep) return 0;
  for (int st = 0; st < extras_n_seasons(); st++) {
    if (extras_season_number(st) != ep->season) continue;
    for (int ei = 0; ei < extras_n_eps(st); ei++)
      if (extras_ep_number(st, ei) == ep->episode2) return extras_ep_rating(st, ei);
    break;
  }
  return 0;
}

// The 1.6.1 clean card (see epClean). Same data and the same rules as the
// classic card below (no invented text, blurred unwatched, watched check,
// unaired badge, progress), laid out picture-first.
static void drawEpisodeClean(GfxRect r, int c, float f, float a, Uint32 now) {
  const CatEp *ep = cat_episode(idx, epAbsolute(c));
  const CatItem *series2 = cat_item(idx);
  GfxRect th = { r.x, r.y, r.w, epThumbH() };
  float radiusTh = 20.0f / th.h;
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);

  // Focus: accent ring (+ the soft 1.6 glow when that setting is on).
  if (f > 0.01f && !eyes_card(th, radiusTh, f, a)) {
    if (settings_focus_glow()) {
      float g = th.h * 0.14f;
      gfx_rect((GfxRect){ th.x - g, th.y - g, th.w + 2 * g, th.h + 2 * g }, 0,
               GFX_SHADOW, 0, 0, 0, 0.5f, ar, ag, ab, 0.28f * f * a);
    }
    float k = 4.0f;
    gfx_color((GfxRect){ th.x - k, th.y - k, th.w + 2 * k, th.h + 2 * k },
            (20.0f + k) / (th.h + 2 * k), ar, ag, ab, f * a);
  }

  const char *art_img = (ep && ep->thumb[0]) ? ep->thumb
                     : (series2 && series2->backdrop[0] ? series2->backdrop : NULL);
  GLuint t2 = art_img ? tex_get_larg(art_img, th.w) : 0;
  if (!t2 && ep && ep->thumb[0] && art_img == ep->thumb && tex_failed(art_img) && series2) {
    const char *fallback = series2->backdrop[0] ? series2->backdrop
                        : (series2->poster[0] ? series2->poster : NULL);
    GLuint t3 = fallback ? tex_get_larg(fallback, th.w) : 0;
    if (t3) { art_img = fallback; t2 = t3; }
  }
  float aArt = (c >= 0 && c < DET_REV_EP) ? reveal_art(&revEp[c], t2 != 0, now) : 1.0f;
  int watched = ep && series2 && series2->imdb[0] &&
              watched_ep_state(cat_id_source(series2), ep->season, ep->episode2) == 1;
  if (t2 && settings_blur_not_watched() && !watched) {
    GLuint tb = gfx_blurred(t2, art_img);
    if (tb) t2 = tb;
    else { t2 = 0; art_img = NULL; }
  }
  if (t2) {
    if (aArt < 0.999f) gfx_color(th, radiusTh, 0.10f, 0.10f, 0.11f, a);
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_rect(th, t2, GFX_CARD, 0, 0, 0, radiusTh, 0, 0, 0, a * aArt);
    gfx_tex_aspect_current = 0.0f;
  } else if (art_img && !tex_failed(art_img))
    gfx_skeleton(th, radiusTh, 0.10f, 0.10f, 0.11f, a);
  else gfx_color(th, radiusTh, 0.10f, 0.10f, 0.11f, a);

  const char *epName = (ep && ep->name_str[0])    ? ep->name_str    : NULL;
  const char *epDur  = (ep && ep->duration[0]) ? ep->duration : NULL;
  const char *epData = (ep && ep->data[0])    ? ep->data    : NULL;
  const char *epSin  = (ep && ep->synopsis[0]) ? ep->synopsis : NULL;
  int epNum = ep ? ep->episode2 : c + 1;

  // Progress of THIS episode (same 2..98% window as the classic card).
  int prog = 0;
  { const CatItem *ci = cat_item(idx);
    if (ci && ci->progress > 0 && ep && ci->season == ep->season &&
        ci->episode2 == ep->episode2) prog = ci->progress; }
  int hasBar = prog > 2 && prog < 98;

  // FOCUSED CARD: the synopsis rises over the bottom of the picture, on the
  // card's own focus spring (alpha only, so the text raster is cached once).
  // With the episode spotlight on it is already written, bigger, above the row.
  if (epSin && f > 0.01f && !settings_ep_spotlight()) {
    gfx_rect(th, 0, GFX_VEIL_CARD, 0, 0, 0, radiusTh, 0, 0, 0, a * f);
    float ld = 28.0f, base = th.y + th.h - (hasBar ? 30.0f : 18.0f);
    float hs = txt_block(TXT_COND_CAPTION, epSin, 255, 255, 255, -1.0f, 0.0f,
                         th.w - 40.0f, ld, 0.0f, 3);
    txt_block(TXT_COND_CAPTION, epSin, 255, 255, 255, th.x + 20.0f, base - hs,
              th.w - 40.0f, ld, a * f * 0.95f, 3);
  }
  if (hasBar) {
    GfxRect tr = { th.x + 20.0f, th.y + th.h - 16.0f, th.w - 40.0f, 6.0f };
    gfx_color(tr, 0.5f, 0, 0, 0, 0.55f * a);
    gfx_color((GfxRect){ tr.x, tr.y, tr.w * (prog / 100.0f), tr.h }, 0.5f, ar, ag, ab, a);
  }
  if (watched) {
    float d = 32.0f;
    gfx_color(th, radiusTh, 0.0f, 0.0f, 0.0f, 0.22f * a);
    card_watched_disc(th.x + th.w - d - 14.0f, th.y + 14.0f, d, a);
  }
  if (epNotShown(ep)) {
    const char *rot = epData ? i18n("AIRS") : i18n("NOT AIRED");
    TxtLine l = txt_line(TXT_COND_CAPTION2, rot, 20, 20, 20, 255);
    GfxRect sl = { th.x + 14.0f, th.y + 14.0f, l.w + 28.0f, 34.0f };
    gfx_color(sl, 0.5f, 0.961f, 0.780f, 0.302f, a);
    txt_weight(l, sl.x + 14.0f, sl.y + (sl.h - l.h) * 0.5f, a, 1.0f);
  }

  // Below the picture: "3 · Name", then runtime, ratings and the date.
  float ty = th.y + th.h + 16.0f;
  { char line[200];
    if (epName) snprintf(line, sizeof line, "%d \xc2\xb7 %s", epNum, epName);
    else snprintf(line, sizeof line, i18n("Episode %d"), epNum);
    TxtLine l = txt_line_cut(TXT_COND_PLR_BODY, line, 255, 255, 255, 255, r.w);
    txt_weight(l, r.x, ty, a * (0.86f + 0.14f * f), 0.6f + 0.6f * f); }
  { float x = r.x, y = ty + 46.0f;
    if (epDur) {
      TxtLine ld = txt_line(TXT_COND_CAPTION2, epDur, 179, 179, 179, 255);
      txt_draw_alpha(ld, x, y, a); x += ld.w + 14.0f;
    }
    if (ep && series2 && badge_imdb_visible()) {
      int ni = imdb_ep_rating(series2->imdb, ep->season, ep->episode2);
      if (ni > 0) x += badge_imdb(x, y - 3, ni, 0, a) + 10.0f;
    }
    int rating = ratingTraktEp(ep);
    if (rating > 0 && settings_mdblist_source(EX_TRAKT) && x + 140.0f < r.x + r.w)
      x += drawRatingEpisode(x, y - 3, "Trakt", rating, a);
    if (epData) {
      const char *data = epData;
      size_t nData = strlen(epData);
      if (!settings_data_complete() && nData >= 4) data = epData + nData - 4;
      float available = r.x + r.w - x - 8.0f;
      if (available > 48) {
        // Runtime and ratings beside a long date: the year alone rather than a cut date.
        if (nData >= 4 && txt_line(TXT_COND_CAPTION2, data, 140, 140, 140, 255).w > available)
          data = epData + nData - 4;
        TxtLine lf = txt_line_cut(TXT_COND_CAPTION2, data, 140, 140, 140, 255, available);
        txt_draw_alpha(lf, r.x + r.w - lf.w, y, a);
      }
    } }
}

static void drawEpisode(GfxRect r, int c, float f, float a, Uint32 now) {
  const CatEp *ep = cat_episode(idx, epAbsolute(c));
  if (epClean()) { (void)ep; drawEpisodeClean(r, c, f, a, now); return; }
  GfxRect th = { r.x, r.y, r.w, NV_DETP_EP_THUMB_H };
  float radiusTh = NV_DETP_EP_RADIUS / NV_DETP_EP_THUMB_H;

  // Focus: on the web it is a box-shadow on the THUMBNAIL, not on the card, and
  // there is no scale at all (`transform: none`). The color follows the chosen
  // accent — the fixed white ring made this row clash precisely when the rest of
  // the screen already followed the theme.
  if (f > 0.01f && !eyes_card(th, radiusTh, f, a)) {
    GfxRect ring = { th.x - NV_DETP_RING, th.y - NV_DETP_RING,
                     th.w + NV_DETP_RING * 2, th.h + NV_DETP_RING * 2 };
    float ar, ag, ab;
    settings_accent(&ar, &ag, &ab);
    gfx_color(ring, radiusTh, ar, ag, ab, f * a);
  }

  const CatItem *series2 = cat_item(idx);
  const char *art_img = (ep && ep->thumb[0]) ? ep->thumb
                     : (series2 && series2->backdrop[0] ? series2->backdrop : NULL);
  GLuint t2 = art_img ? tex_get_larg(art_img, th.w) : 0;
  // STILL THAT EXISTS NEITHER ON METAHUB NOR ON TMDB (One Piece from the 2nd
  // season on, 23/09): the card does not go gray, it takes the series'
  // background — the episode's number and name are already in the text on top.
  // The still keeps being requested above, so tex_cache's backoff tries again.
  if (!t2 && ep && ep->thumb[0] && art_img == ep->thumb && tex_failed(art_img) && series2) {
    const char *fallback = series2->backdrop[0] ? series2->backdrop
                        : (series2->poster[0] ? series2->poster : NULL);
    GLuint t3 = fallback ? tex_get_larg(fallback, th.w) : 0;
    if (t3) { art_img = fallback; t2 = t3; }
  }
  float aArt = (c >= 0 && c < DET_REV_EP) ? reveal_art(&revEp[c], t2 != 0, now) : 1.0f;
  // BLUR UNWATCHED (blurUnwatchedEpisodes, #133). The setting existed on the
  // screen and in the math and nothing read it — the card came out sharp on
  // every platform. "Unwatched" is everything the map does NOT assert as seen:
  // including the "don't know" (-1) of someone with no Trakt or whose history
  // has not yet arrived. Here the safe error is the opposite of the check:
  // blurring an episode the person has already seen costs nothing; showing
  // sharp what they asked to hide is the spoiler.
  if (t2 && settings_blur_not_watched() &&
      !(ep && series2 && series2->imdb[0] &&
        watched_ep_state(cat_id_source(series2), ep->season, ep->episode2) == 1)) {
    GLuint tb = gfx_blurred(t2, art_img);
    // Copy not yet generated (at most two per frame): the card's background, and
    // never the sharp art for a frame.
    if (tb) t2 = tb;
    else { t2 = 0; art_img = NULL; }
  }
  if (t2) {
    if (aArt < 0.999f) gfx_color(th, radiusTh, 0.133f, 0.133f, 0.133f, a);
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_rect(th, t2, GFX_CARD, 0, 0, 0, radiusTh, 0, 0, 0, a * aArt);
    gfx_tex_aspect_current = 0.0f;
  } else if (art_img && !tex_failed(art_img))
    gfx_skeleton(th, radiusTh, 0.133f, 0.133f, 0.133f, a);
  else gfx_color(th, radiusTh, 0.133f, 0.133f, 0.133f, a);
  veilEpisode(th, a);

  // EPISODE ALREADY WATCHED, according to Trakt: dark mask over the thumbnail and
  // a check in the corner. The owner's request, and it solves a question the
  // list did not answer — where he stopped.
  //
  // The mask comes AFTER the text veil on purpose: it needs to cover the whole
  // thumbnail, including the part already darkened, otherwise the seen card and
  // the unseen one look alike right over the text.
  //
  // THE SOURCE IS THE MAP (vistoep), and no longer extras.c's matrix. It was the
  // defect the owner reported like this: "se eu desmarcar ou marcar como
  // assistido ele nao atualiza os cards". The watched menu writes to
  // watched_ep_mark_batch and this card read extras_ep_watched — two different
  // truths, and the one the person had just changed was not the one drawn.
  //
  // The warning was already written, in episodes.c, when the SHEET went through
  // the same fix: "desenhar de uma fonte e agir sobre outra faria a linha nao
  // mudar depois do gesto". The sheet was fixed, this copy was not — and nothing
  // pointed from one to the other.
  //
  // The matrix also only keeps the "yes": it does not distinguish "not seen"
  // from "don't know", and it silently cut off season 21 and episode 40.
  if (ep && series2 && series2->imdb[0] &&
      watched_ep_state(cat_id_source(series2), ep->season, ep->episode2) == 1) {
    float d = 36.0f;
    gfx_color(th, radiusTh, 0.0f, 0.0f, 0.0f, 0.22f * a);
    card_watched_disc(th.x + th.w - d - 16.0f, th.y + 16.0f, d, a);
  }

  // NO INVENTED FALLBACK. Here the four lines fell into a demonstration table
  // (name, duration, date and synopsis of "Shrinking"), so an episode with no
  // data did not appear empty: it appeared with ANOTHER SERIES' TEXT,
  // indistinguishable from real information. A missing field now stays missing,
  // and the drawing below already omits each piece that comes up empty.
  const char *epName = (ep && ep->name_str[0])    ? ep->name_str    : NULL;
  const char *epDur  = (ep && ep->duration[0]) ? ep->duration : NULL;
  const char *epData = (ep && ep->data[0])    ? ep->data    : NULL;
  const char *epSin  = (ep && ep->synopsis[0]) ? ep->synopsis : NULL;
  int epNum = ep ? ep->episode2 : c + 1;

  float tx = r.x + NV_DETP_EP_PAD;

  // The absence of a check does not assert that the history has arrived. Avoids
  // an invented "not watched" badge while Trakt is still being queried.

  // "EPISÓDIO n" badge: 43-tall box, radius 12, translucent dark background,
  // uppercase text.
  //
  // It went back to being "EPISÓDIO n" and not "T2E4". The short form came in
  // from an old capture by the owner, but the reference on the device writes
  // "EPISÓDIO 1" in full — and the argument that the short form "says which
  // season it is" does not hold up: the card only appears inside the chosen
  // season's tab, which is drawn right above it.
  { char cab[24];
    float xs = tx;
    snprintf(cab, sizeof cab, i18n("EPISODE %d"), epNum);
    { TxtLine l = txt_line(TXT_COND_CAPTION2, cab, 255, 255, 255, 255);
      float w = l.w + NV_DETP_EP_BADGE_PADX * 2;
      GfxRect s = { xs, r.y + NV_DETP_EP_BADGE_Y, w, NV_DETP_EP_BADGE_H };
      gfx_color(s, 12.0f / NV_DETP_EP_BADGE_H, 0.05f, 0.05f, 0.06f, 0.78f * a);
      txt_weight(l, s.x + NV_DETP_EP_BADGE_PADX,
               s.y + (NV_DETP_EP_BADGE_H - l.h) * 0.5f, a, 1.0f);
      xs += w + NV_DETP_EP_BADGE_GAP; }

    // NOT YET AIRED: a second badge, glued to the first.
    //
    // WHY A FILLED AMBER BADGE and not a dimmed card: at 3 meters a difference
    // in opacity between neighboring cards does not read — and on this screen it
    // would also fight the focus ring, which is the other thing that changes a
    // card's brightness. A filled surface with dark text is the same focus
    // vocabulary as this codebase (DESIGN.md section 5), and amber #F5C74D is the
    // position that the data palette reserves for "attention without alarm" — it
    // is not red, which would say error, nor green, which would say ready.
    //
    // THE WORD DEPENDS ON WHAT THERE IS TO READ. With a date, the badge says only
    // "ESTREIA" and whoever carries the when is the date already drawn on the
    // right of the footer, in the SAME column as all the other cards — repeating
    // the date in here would be writing the same thing twice on the same card,
    // and the long version ("ESTREIA 24 DE SETEMBRO DE 2026") goes past 350 px
    // and fights the number badge inside the 576 of text. Without a date there
    // is nothing on the right for "ESTREIA" to point to, and then the badge has
    // to be self-sufficient: "NÃO EXIBIDO".
    if (epNotShown(ep)) {
      const char *rot = epData ? i18n("AIRS") : i18n("NOT AIRED");
      TxtLine l = txt_line(TXT_COND_CAPTION2, rot, 20, 20, 20, 255);
      float w = l.w + NV_DETP_EP_BADGE_PADX * 2;
      GfxRect s = { xs, r.y + NV_DETP_EP_BADGE_Y, w, NV_DETP_EP_BADGE_H };
      gfx_color(s, 12.0f / NV_DETP_EP_BADGE_H, 0.961f, 0.780f, 0.302f, a);
      // Same extra weight as the neighboring badge: they are the same typographic
      // piece, and dark text on a light surface already looks thicker than it is
      // (text.c's optical rule), so 1.0 is the ceiling here.
      txt_weight(l, s.x + NV_DETP_EP_BADGE_PADX,
               s.y + (NV_DETP_EP_BADGE_H - l.h) * 0.5f, a, 1.0f);
    } }

  // Title: 32/800. The 800 does not exist in the embedded family and the 32 only
  // exists in Regular in the style table, so it comes from three passes.
  // With no episode name, "Episodio N" — which is a TRUE label, deduced from the
  // number, and not the title of another series.
  { char fallback[32];
    const char *name_str = epName;
    if (!name_str) { snprintf(fallback, sizeof fallback, i18n("Episode %d"), epNum);
                 name_str = fallback; }
    TxtLine l = txt_line_cut(TXT_COND_PLR_BODY, name_str, 255, 255, 255, 255,
                                 NV_DETP_EP_TEXT_W);
    txt_weight(l, tx, r.y + NV_DETP_EP_TITLE_Y, a, 1.4f); }

  // Synopsis: three lines, like the reference, with block truncation.
  // With no synopsis the space
  // stays empty: better a card with less text than a card with wrong text.
  if (epSin)
    txt_block(TXT_COND_DET_SIN, epSin, 255, 255, 255, tx, r.y + NV_DETP_EP_SIN_Y,
              NV_DETP_EP_TEXT_W, NV_DETP_EP_LD_SIN, a * 0.9f, 3);

  // Meta: clock + duration + date, 20/400 rgb(179,179,179), with 38 of slack
  // between the two blocks.
  { float x = tx, y = r.y + NV_DETP_EP_META_Y;
    // 28x28 clock. The web glyph is a FILLED disc in rgb(179,179,179) with the
    // hands CUT OUT — the SVG's `path` cuts the hand's L out of the disc. Here
    // the cut-out is done by painting the hands black on top: at that point of
    // the thumbnail the veil is already at 0.95, so what would be behind the cut
    // is practically black. Drawing the hands in the SAME color as the disc, as
    // it was, makes them vanish and leaves only a gray dot.
    // The clock only enters WITH the duration beside it. Alone it is not an icon,
    // it is a label with no value: a loose gray disc in the card's corner, which
    // reads as a drawing defect.
    if (epDur) {
      float cx = x + NV_DETP_EP_ICON * 0.5f, cy = y + NV_DETP_EP_ICON * 0.5f;
      GfxRect rim = { x, y, NV_DETP_EP_ICON, NV_DETP_EP_ICON };
      GfxRect pv = { cx - 1.5f, cy - 8, 3, 9.5f };
      GfxRect ph = { cx - 1.5f, cy - 1.5f, 8, 3 };
      gfx_rect(rim, 0, GFX_RING, 0, 2.0f / NV_DETP_EP_ICON, 0, 0.5f,
               0.76f, 0.77f, 0.79f, a);
      gfx_color(pv, 0.0f, 0.76f, 0.77f, 0.79f, a);
      gfx_color(ph, 0.0f, 0.76f, 0.77f, 0.79f, a);
      x += NV_DETP_EP_ICON + 8.0f;
      { TxtLine ld = txt_line(TXT_COND_CAPTION2, epDur, 179, 179, 179, 255);
        txt_draw_alpha(ld, x, y, a); x += ld.w + 16; }
    }
    // Extras provides the Trakt rating per episode, not IMDb. Never use
    // the series' rating or another provider's badge in this footer.
    int rating = 0;
    if (ep) for (int st = 0; st < extras_n_seasons(); st++) {
      if (extras_season_number(st) != ep->season) continue;
      for (int ei = 0; ei < extras_n_eps(st); ei++)
        if (extras_ep_number(st, ei) == ep->episode2) {
          rating = extras_ep_rating(st, ei); break;
        }
      break;
    }
    // IMDb first: the rating most people know (Roro, 2026-12-06). Real IMDb
    // per-episode rating from imdb_ep.h, in the yellow IMDb badge.
    if (ep && series2 && badge_imdb_visible()) {
      int ni = imdb_ep_rating(series2->imdb, ep->season, ep->episode2);
      if (ni > 0) x += badge_imdb(x, y - 3, ni, 0, a) + 12.0f;
    }
    if (rating > 0 && settings_mdblist_source(EX_TRAKT))
      x += drawRatingEpisode(x, y - 3, "Trakt", rating, a);
    // The TMDB vote goes in BESIDE Trakt's, in the same compact badge
    // (issue #87). They are different sources — the label says which is which,
    // and an episode may have one, the other or both.
    if (ep && ep->rating > 0 && settings_mdblist_source(EX_TMDB))
      x += drawRatingEpisode(x, y - 3, "TMDB", ep->rating, a);
    // The DATE goes to the right of the card, as in the reference: the left keeps
    // only the duration, and the two stop competing for the same running line.
    if (epData) {
      const char *data = epData;
      size_t nData = strlen(epData);
      if (!settings_data_complete() && nData >= 4) data = epData + nData - 4;
      float available = r.x + r.w - NV_DETP_EP_PAD - x;
      if (available > 48) {
        TxtLine lf = txt_line_cut(TXT_COND_CAPTION2, data, 179, 179, 179, 255, available);
        txt_draw_alpha(lf, r.x + r.w - NV_DETP_EP_PAD - lf.w, y, a);
      }
    } }

  // Progress bar: 576x8, 16px from the bottom of the thumbnail, track
  // rgba(0,0,0,0.45) and fill rgb(158,158,158). It only shows between 2% and
  // 98% — the same range as the web, and what keeps a just-started episode
  // from getting a zero-width bar.
  { int prog = 0;
    const CatItem *ci = cat_item(idx);
    if (ci && ci->progress > 0 && ep && ci->season == ep->season &&
        ci->episode2 == ep->episode2) prog = ci->progress;
    if (prog > 2 && prog < 98) {
      GfxRect tr = { tx, r.y + NV_DETP_EP_BAR_Y, NV_DETP_EP_TEXT_W,
                     NV_DETP_EP_BAR_H };
      GfxRect at = { tr.x, tr.y, tr.w * (prog / 100.0f), tr.h };
      gfx_color(tr, 0.5f, 0, 0, 0, 0.45f * a);
      gfx_color(at, 0.5f, 0.62f, 0.62f, 0.62f, a);
    } }
}

// Info tabs: plain text, no pill. The chosen (or focused) one in white, the
// others in #808080; the "|" divider is 32/700 #808080. Focus on the web is
// `transform: scale(1.03)` — the only place on this screen that scales.
static void drawTabInfo(float x, float y, int i, float f, float a) {
  int sel = (i == tabInfo);
  // 1.6: real tabs. Two cached rasters (grey rest, white chosen/focused)
  // crossfaded, plus an accent underline that grows with the selection spring.
  if (settings_style16()) {
    float s = (i >= 0 && i < 8) ? tabSelA[i] : (float)sel;
    float bright = s > f ? s : f;
    TxtLine lc = txt_line(TXT_COND_PLR_BODY, TAB_LABEL[tabIdOf(i)], 140, 140, 140, 255);
    TxtLine lb = txt_line(TXT_COND_PLR_BODY, TAB_LABEL[tabIdOf(i)], 255, 255, 255, 255);
    float ty = y + (NV_DETP_TAB_H - lb.h) * 0.5f;
    // FOCUSED = a solid white pill with dark ink (the top bar's focus), which
    // the merely CHOSEN tab never has: it keeps only the accent underline.
    if (f > 0.01f) {
      GfxRect pil = { x - 20.0f, y + (NV_DETP_TAB_H - 50.0f) * 0.5f, lb.w + 40.0f, 50.0f };
      button_light(pil, f, a);
      gfx_color(pil, 0.5f, 1, 1, 1, 0.96f * f * a);
    }
    bright *= 1.0f - f;
    if (bright < 0.999f && f < 0.999f) txt_weight(lc, x, ty, a * (1.0f - bright) * (1.0f - f), 0.5f);
    if (bright > 0.001f) txt_weight(lb, x, ty, a * bright, 0.9f);
    if (f > 0.001f) {
      TxtLine le = txt_line(TXT_COND_PLR_BODY, TAB_LABEL[tabIdOf(i)], 18, 18, 20, 255);
      txt_weight(le, x, ty, a * f, 0.9f);
    }
    s *= 1.0f - f;
    if (s > 0.01f) {
      float ar, ag, ab;
      settings_accent(&ar, &ag, &ab);
      float uw = lb.w * (0.4f + 0.6f * s);
      gfx_color((GfxRect){ x + (lb.w - uw) * 0.5f, y + NV_DETP_TAB_H + 6.0f, uw, 4.0f },
              0.5f, ar, ag, ab, a * s);
    }
    return;
  }
  int base = sel ? 255 : 128;
  int color = (int)(base + (255 - base) * f);
  TxtLine l = txt_line(TXT_COND_PLR_BODY, TAB_LABEL[tabIdOf(i)], color, color, color, 255);
  txt_weight(l, x, y + (NV_DETP_TAB_H - l.h) * 0.5f, a, 0.5f + f * 0.6f);
}

// Cast: round 140 avatar ALIGNED LEFT in the 220 card (not centered, which
// was the previous design), name 26/500 rgb(179,179,179) and role 21/400
// rgb(128,128,128) below it.
// --- TRAILER card ------------------------------------------------------------
//
// 520x292 thumbnail with radius 24, play badge in the center, name below and
// the type in gray. The thumbnail comes from img.youtube.com by a predictable
// URL, and tex_get downloads and caches it on its own — there is no network
// code here.
//
// It is focusable and OK opens the video in the platform's native app: the
// webOS browser (luna-send), a Tizen tab (window.open) or the desktop browser
// (open).
//
// FOCUS (23/09/2026, the owner: "today it doesn't show what is selected"): the
// ring in the highlight color around the THUMBNAIL, the same as the episode
// card right above on the page — it is the same kind of card (video with a
// caption below), so the focus has to be the same. `f` is the section's focus
// animation (animFocus).
static void drawTrailer(float x, float y, int c, float f, float a) {
  const char *mini = extras_trailer_thumbnail(c);
  GfxRect v = { x, y, NV_DETF_TR_W, NV_DETF_TR_VIDEO_H };
  float radius = NV_DETF_TR_RADIUS / NV_DETF_TR_VIDEO_H;   // fracao do MENOR lado
  GLuint tex = (mini && mini[0]) ? tex_get_larg(mini, NV_DETF_TR_W) : 0;

  if (f > 0.01f && !eyes_card(v, radius, f, a)) {
    GfxRect ring = { v.x - NV_DETP_RING, v.y - NV_DETP_RING,
                     v.w + NV_DETP_RING * 2, v.h + NV_DETP_RING * 2 };
    float ar, ag, ab;
    settings_accent(&ar, &ag, &ab);
    gfx_color(ring, radius, ar, ag, ab, f * a);
  }

  if (tex) {
    gfx_tex_aspect_current = tex_aspect(mini);
    gfx_rect(v, tex, GFX_CARD, 0, 0, 0, radius, 1, 1, 1, a);
    gfx_tex_aspect_current = 0.0f;
  } else {
    gfx_color(v, radius, 0.13f, 0.13f, 0.13f, a);
  }

  // Play badge: dark disc and the triangle on top, centered on the thumbnail.
  { float d = NV_DETF_TR_PLAY_D;
    GfxRect disk = { x + (NV_DETF_TR_W - d) * 0.5f,
                      y + (NV_DETF_TR_VIDEO_H - d) * 0.5f, d, d };
    GfxRect tri   = { disk.x + d * 0.34f, disk.y + d * 0.28f,
                      d * 0.36f, d * 0.44f };
    gfx_color(disk, 0.5f, 0.0f, 0.0f, 0.0f, a * 0.48f);
    gfx_rect(tri, 0, GFX_PLAY, 0, 0, 0, 0.0f, 1, 1, 1, a); }

  { TxtLine ln = txt_line_cut(TXT_COND_ROW_TITLE, extras_trailer_name(c),
                                  245, 248, 255, 255, NV_DETF_TR_W);
    txt_draw_alpha(ln, x, y + NV_DETF_TR_NAME_DY, a); }
  { TxtLine lt = txt_line(TXT_COND_CAPTION2, "YouTube", 179, 179, 179, 255);
    txt_draw_alpha(lt, x, y + NV_DETF_TR_KIND_DY, a * 0.9f); }
}

// --- "Movie Details" table ("Detalhes do Filme") ----------------------------
//
// Two columns: key in gray on the left, value in white in a FIXED column.
// The value column does not follow the key width — if it did, each row
// would start at a different x and the table would look jagged. 1px divider
// under every row but the last, as in the reference.
//
// It receives `f` only to know whether the section is focused: the table has
// no item-by-item focus, so focus on it is the section itself, and the
// highlight is subtle on purpose — there is nothing to choose here, only
// something to read.
static void drawDetails(float x, float y, float f, float a) {
  LineDet l[NV_DETF_DET_MAXL];
  int n = buildDetails(l, NV_DETF_DET_MAXL), i;
  for (i = 0; i < n; i++) {
    float ly = y + i * NV_DETF_DET_LINE;
    float yc = ly + NV_DETF_DET_LINE * 0.5f;
    TxtLine lk = txt_line(TXT_COND_DET_META2, l[i].key2, 150, 154, 163, 255);
    TxtLine lv = txt_line_cut(TXT_COND_DET_META, l[i].value, 235, 238, 245, 255,
                                  NV_DETF_DET_W - NV_DETF_DET_KEY_W);
    txt_draw_alpha(lk, x, yc - lk.h * 0.5f, a * 0.9f);
    txt_draw_alpha(lv, x + NV_DETF_DET_KEY_W, yc - lv.h * 0.5f, a);
    if (i < n - 1) {
      GfxRect d = { x, ly + NV_DETF_DET_LINE - 1.0f, NV_DETF_DET_W, 1.0f };
      gfx_color(d, 0.0f, 1, 1, 1, a * (0.10f + 0.06f * f));
    }
  }
}

static void drawCast(float x, float y, int c, float f, float a) {
  const CatItem *ci = cat_item(idx);
  const char *name_str = NULL, *role = NULL, *photo = NULL;
  if (ci && c < ci->nCast) {
    name_str = ci->cast[c].name_str;
    role = ci->cast[c].role;
    if (ci->cast[c].photo[0]) photo = ci->cast[c].photo;
  }
  if (ci && ci->nCast > 0 && c >= ci->nCast) return;
  // NO CAST, NO INVENTED CAST. There used to be a hardcoded fallback
  // (`ELENCO[c % N_CAST]`) that filled the row with the cast of
  // "Shrinking" — and the result was Spider-Man crediting Jason Segel and
  // Harrison Ford, looking like real data. Same defect as the "14" that was
  // hardcoded in discovery.c: demo value shown as information.
  //
  // The row doesn't even get here without data, because sectionN returns 0 (and
  // focus_move skips an empty row). This `return` is the second lock.
  if (!name_str || !name_str[0]) return;

  GfxRect av = { x, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
  // 1.6: the focused member LIFTS and grows a little, with the soft accent
  // glow of the Home cards, and the name turns white: same focus language as
  // everywhere else, so the cast row reads as "here" at a glance.
  if (settings_style16() && f > 0.001f) {
    float g = NV_DETP_EL_AVATAR * 0.06f * f;
    av = (GfxRect){ x - g, y - g - 10.0f * f, NV_DETP_EL_AVATAR + 2 * g, NV_DETP_EL_AVATAR + 2 * g };
    if (settings_focus_glow() && !eyes_card(av, 0.5f, f, 0.0f)) {
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      float h = av.h * 0.22f;
      gfx_rect((GfxRect){ av.x - h, av.y - h, av.w + 2 * h, av.h + 2 * h }, 0, GFX_SHADOW,
               0, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
    }
  }
  if (f > 0.01f && !eyes_card(av, 0.5f, f, a)) {
    GfxRect ring = { av.x - NV_DETP_RING, av.y - NV_DETP_RING,
                     av.w + NV_DETP_RING * 2, av.h + NV_DETP_RING * 2 };
    float ar, ag, ab;
    settings_accent(&ar, &ag, &ab);
    gfx_color(ring, 0.5f, ar, ag, ab, f * a);
  }
  GLuint t2 = photo ? tex_get_larg(photo, NV_DETP_EL_AVATAR) : 0;
  if (t2) {
    gfx_tex_aspect_current = tex_aspect(photo);
    // GFX_AVATAR does the cover and the radial mask in the same pass. GFX_CARD
    // rounded the rectangle but kept the poster framing logic — strips were
    // left over and the photo did not fill the whole circle.
    gfx_rect(av, t2, GFX_AVATAR, 0, 0, 0, 0.0f, 0, 0, 0, a);
    gfx_tex_aspect_current = 0.0f;
  } else {
    // Without a photo, the initial on #222 (#303030 when focused) — which is what
    // the web does with `.movie-cast-avatar-fallback`.
    float lum = 0.133f + 0.055f * f;
    gfx_color(av, 0.5f, lum, lum, lum, a);
    char ini[5] = {0};
    for (int k = 0; k < 4 && name_str[k] && (unsigned char)name_str[k] >= 0x20; k++) {
      ini[k] = name_str[k];
      if ((name_str[k] & 0xC0) != 0x80) { if (k) { ini[k] = 0; break; } }
    }
    TxtLine li = txt_line(TXT_COND_TITLE3, ini, 210, 212, 220, 255);
    txt_draw_alpha(li, av.x + (av.w - li.w) * 0.5f,
                       av.y + (av.h - li.h) * 0.5f, a * 0.9f);
  }
  float yn = y + NV_DETP_EL_AVATAR + NV_DETP_EL_NAME_DY;
  TxtLine ln = txt_line_cut(TXT_COND_CALLOUT, name_str, 179, 179, 179, 255, NV_DETP_EL_W);
  if (settings_style16() && f > 0.001f) {
    TxtLine lw = txt_line_cut(TXT_COND_CALLOUT, name_str, 255, 255, 255, 255, NV_DETP_EL_W);
    txt_draw_alpha(ln, x, yn, a * (1.0f - f));
    txt_draw_alpha(lw, x, yn, a * f);
  } else
  txt_draw_alpha(ln, x, yn, a);
  if (role && role[0]) {
    TxtLine lp = txt_line_cut(TXT_COND_CAPTION2, role, 128, 128, 128, 255,
                                  NV_DETP_EL_W);
    txt_draw_alpha(lp, x, yn + NV_DETP_EL_ROLE_DY, a * 0.95f);
  }
  // What they have been seen in, brighter than the character: it is what one looks for.
  // With one row at a time there is room for a long title to go on in a second line.
  { static RevealArt arrives[CAT_CAST_MAX];
    const char *from = known_from_text(ci->cast[c].tmdb, ci, role);
    float in = reveal_art(&arrives[c % CAT_CAST_MAX], from[0] != 0, SDL_GetTicks());
    if (in > 0.0f)
      txt_block(TXT_COND_DET_META2, from, 226, 228, 234, x, yn + NV_DETP_EL_ROLE_DY + (role && role[0] ? 34.0f : 0.0f),
                NV_DETP_EL_STEP - 18.0f, 30.0f, a * in, onePg() ? 2 : 1); }
}

// "Avaliacoes" (Ratings) tab. On the web (metaDetailsScreen.js:3699) there are
// two cards side by side, IMDb and TMDB: .movie-rating-card of 160x120, radius
// 14, background rgba(18,23,31,.9) with a 1px border at 16%, 56x28 logo on top
// and the value in 34/800 below; when the data is missing the card shows "-".
//
// NOTED DIVERGENCE: for a SERIES the web swaps this for a ratings panel PER
// EPISODE (renderSeriesRatingsPanel), with a season selector. This port has
// no per-episode rating in any source — Cinemeta does not return it — so a
// series shows the same two cards as a movie. It is not the web's screen; it
// is what the data allows, and showing two correct cards is better than an
// empty grid.
#define APPROVAL_CARD_W  160.0f
#define APPROVAL_CARD_H  120.0f
#define APPROVAL_CARD_GAP 16.0f
// 1px outline at 16%, in four strips: there is no border helper in gfx and
// this same drawing serves both the rating card and the comment card.
// `raio` in PIXELS; the conversion to the fraction of the shorter side that
// gfx expects is done here. Passing 14 directly (the CSS radius) saturated the
// SDF and the card came out with square corners — the gfx value is a
// fraction, not pixels.
// POSTER RADIUS, as a fraction of the shorter side — the shader's SDF is
// normalized.
//
// It exists because five places in this file did `NV_RADIUS_CARD / largura`, and
// NV_RADIUS_CARD IS ALREADY A FRACTION (0.055). Dividing again by the width gave
// ~0.0003, i.e. a square corner: that is why the "Recomendações" posters
// and the filmography photos came out square while the home ones were
// rounded. The value comes from the same `posterCardCornerRadiusDp` as the
// home, so both screens have the same corner.
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced:
// in FS_SDF (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and
// `b = vec2(0.5*asp, 0.5) - r`, i.e. the vertical half-extent is always 0.5
// and `r` is measured against it. Dividing by the SHORTER SIDE, as it was
// here, is only right for a rectangle wider than tall; on a (portrait) poster
// the shorter side is the WIDTH, and asking for 24/width over a greater height
// asked for a much tighter corner than the 24 px the comment claimed to
// guarantee. The cap is half the WIDTH measured on the same scale, otherwise a
// rectangle wider than tall ends up with a square corner horizontally and a
// round one vertically.
static float radiusPoster(float w, float h) {
  if (h <= 0.0f) return NV_RADIUS_CARD;
  { float r = settings_radius_poster_px() / h;
    float ceiling = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > ceiling)  r = ceiling;
    return r; }
}

// `raio` arrives in PIXELS and leaves as a fraction of the HEIGHT, for the
// same reason written in radiusPoster: the SDF's `r` is measured against the
// half-height. Here the rectangle is lying down, so the shorter side was the
// height and the old formula gave the same result by accident — what was
// missing was the cap by width.
static void frame(GfxRect r, float radius, float a) {
  float ceiling = r.h > 0.0f ? 0.5f * r.w / r.h : 0.5f;
  radius = r.h > 0.0f ? radius / r.h : 0.0f;
  if (radius > 0.5f) radius = 0.5f;
  if (radius > ceiling) radius = ceiling;
  // TINTED DARK SURFACE, one step above the background. The #2D2D2D gray of the
  // first version competed with the graphics and made this tab look like a
  // separate modal; the near-black navy keeps the hierarchy without turning
  // into a slab.
  gfx_color(r, radius, 0.082f, 0.094f, 0.118f, 0.92f * a);
  // NO OUTLINE. There used to be a white ring at 14% here that existed to
  // "close" the card over the background art — the owner had it removed on
  // 16/09 ("remove this outline here too"), and it went against the rule: on
  // this screen an outline only appears where filling is impossible, and here
  // the #151820 fill already separates the card from the background by itself.
}

// Rating card: the BRAND on top and the value below, like the web's
// .movie-rating-card (logo 56x28, value 34/800). The brands are the web app's
// own files converted to PNG in art/marcas — drawing a colored rectangle with
// the initials, which is what was here, looks like a sketch next to
// components that use real art.
static void cardRating(float x, float y, const char *brand, const char *value,
                       float a) {
  GfxRect card = { x, y, APPROVAL_CARD_W, APPROVAL_CARD_H };
  const char *cam = brand;
  GLuint t;
  frame(card, 14.0f, a);
  t = tex_get(cam);
  { TxtLine lv = txt_line(TXT_COND_TITLE3, value, 245, 248, 255, 255);
    float hLogo = 28.0f, hBlock = hLogo + 12.0f + lv.h;
    float yb = y + (APPROVAL_CARD_H - hBlock) * 0.5f;
    if (t) {
      float ap = tex_aspect(cam);
      float w;
      if (ap <= 0.0f) ap = 2.0f;
      w = hLogo * ap;
      if (w > 96.0f) { w = 96.0f; hLogo = w / ap; }
      { GfxRect rl = { x + (APPROVAL_CARD_W - w) * 0.5f, yb, w, hLogo };
        // GFX_CARD and not GFX_TEXT: text mode paints the shape with the given
        // COLOR and throws away the texture's RGB — the IMDb logo would come out
        // as a white silhouette. Here the brand has to keep its color.
        gfx_tex_aspect_current = 0.0f;
        gfx_rect(rl, t, GFX_CARD, 0, 0, 0, 0.0f, 0, 0, 0, a); }
    }
    txt_draw_alpha(lv, x + (APPROVAL_CARD_W - lv.w) * 0.5f, yb + 28.0f + 12.0f, a);
  }
}

// The ROW of ratings, in the web's order: trakt, imdb, tmdb, tomatoes,
// audience, metacritic, letterboxd. Only a source that HAS a rating gets in —
// the web does the same (`.filter(([,,value]) => value != null)`), and a row
// of "-" tells nothing. IMDb comes from the catalog when mdbList did not
// answer for it.
// EPISODE RATING CHIP. The colors and ranges are the web's
// (ratingToneClass, metaDetailsScreen.js:912, and the
// .series-episode-rating-chip.* rules): >=9 excellent, >=8 great, >=7.5 good,
// >=7 mixed, >=6 bad, >0 awful. The number is the Trakt rating, not IMDb's.
static void colorDaRating(int ratingDec, float *r, float *g, float *b, float *tx) {
  series_audio_color_rating(ratingDec, r, g, b, tx);
}


// SERIES panel: THE WHOLE SHOW AT A GLANCE (1.5.108, Roro 2026-12-09: "only
// shows one season at a time ... a way to see an overview of the scores across
// the whole show"). A season x episode heatmap: one row per season, one cell
// per episode, colored with the shared rating palette, the number written in
// the cell when the cell is wide enough, and the season's average on the left.
// The chosen season (ratTemp, left/right) is outlined; the bar chart below
// shows that season in detail, so even a show too long for numbers in the
// cells (South Park) reads exactly one row down.
//
// COST, counted: one draw per cell plus one per number. Values are read through
// a cache refreshed every HM_REFRESH_MS instead of every frame (each read is a
// mutex + table scan in imdb_ep.c), and at most HM_LINES_MAX seasons are drawn,
// a window that follows the chosen one.
#define HM_LINES_MAX  8
#define HM_CEL_H       46.0f
#define HM_GAP          5.0f
#define HM_ROT_W      150.0f
#define HM_CAB_H       50.0f
#define HM_FOOTER_H    38.0f
#define HM_REFRESH_MS 500

static short hmRating[EX_TEMP_MAX][EX_EP_MAX];
static int   hmImdb, hmIdx = -1, hmNt;
static Uint32 hmWhen;

static void hmWindow(int nt, int *first, int *nv) {
  int p = 0, v = nt < HM_LINES_MAX ? nt : HM_LINES_MAX;
  if (nt > v) {
    p = ratTemp - v / 2;
    if (p > nt - v) p = nt - v;
    if (p < 0) p = 0;
  }
  *first = p; *nv = v;
}

static float hmHeight(void) {
  int nt = extras_n_seasons(), p, nv;
  if (nt <= 0) return 0.0f;
  hmWindow(nt, &p, &nv);
  return HM_CAB_H + nv * (HM_CEL_H + HM_GAP) - HM_GAP + HM_FOOTER_H;
}

static void hmUpdate(void) {
  int nt = extras_n_seasons(), p, nv, t, i;
  Uint32 now = SDL_GetTicks();
  if (nt > EX_TEMP_MAX) nt = EX_TEMP_MAX;
  if (hmIdx == idx && hmNt == nt && now - hmWhen < HM_REFRESH_MS) return;
  hmIdx = idx; hmNt = nt; hmWhen = now; hmImdb = 0;
  hmWindow(nt, &p, &nv);
  // Only the visible window is read, so a 27-season show asks IMDb for the
  // seasons on screen (three at a time, imdbep's own limit), not all of them.
  for (t = p; t < p + nv; t++) {
    int ne = extras_n_eps(t);
    if (ne > EX_EP_MAX) ne = EX_EP_MAX;
    for (i = 0; i < ne; i++) {
      int fi = 0;
      hmRating[t][i] = (short)ratingEpChart(t, i, &fi);
      hmImdb |= fi;
    }
  }
}

static void drawRatingsEpisode(float x, float y, float a) {
  int nt = extras_n_seasons(), t, i, first, nv, maxEps = 1;
  float cw, gx = x + HM_ROT_W, gw = NV_SCREEN_W - NV_DETP_X - gx;
  int numbers;
  char txt[48];
  if (nt > EX_TEMP_MAX) nt = EX_TEMP_MAX;
  if (ratTemp >= nt) ratTemp = 0;
  hmUpdate();
  hmWindow(nt, &first, &nv);
  for (t = 0; t < nt; t++) {
    int ne = extras_n_eps(t);
    if (ne > maxEps) maxEps = ne;
  }
  if (maxEps > EX_EP_MAX) maxEps = EX_EP_MAX;
  cw = (gw + HM_GAP) / (float)maxEps - HM_GAP;
  if (cw > 84.0f) cw = 84.0f;
  if (cw < 6.0f) cw = 6.0f;
  numbers = cw >= 44.0f;

  // HEADER: whose ratings + the palette legend, right-aligned to the grid.
  { const CatItem *ci = cat_item(idx);
    int notice = !hmImdb && settings_ratings_chart_imdb();
    const char *cab = hmImdb ? "IMDb ratings · whole show"
                    : !notice ? "Trakt ratings · whole show"
                    : (ci && imdb_ep_loading(ci->imdb, extras_season_number(ratTemp)))
                      ? "Loading IMDb ratings… showing Trakt's for now"
                      : "IMDb ratings unavailable — showing Trakt's";
    TxtLine l = notice ? txt_line(TXT_COND_DET_META2, i18n(cab), 245, 190, 70, 255)
                       : txt_line(TXT_COND_DET_META2, i18n(cab), 200, 202, 210, 255);
    static const int SUB[] = { 90, 85, 80, 70, 60, 50, 40 };
    static const char *const LEGT[] = { "9+", "8.5+", "8+", "7+", "6+", "5+", "<5" };
    float lx = NV_SCREEN_W - NV_DETP_X, ly = y + 4.0f;
    int k;
    txt_draw_alpha(l, x, y + 4.0f, a);
    for (k = 6; k >= 0; k--) {
      float cr, cg, cb, tx;
      TxtLine lt = txt_line(TXT_COND_CW_BADGE, LEGT[k], 170, 173, 182, 255);
      lx -= lt.w;
      txt_draw_alpha(lt, lx, ly + (l.h - lt.h) * 0.5f, a);
      lx -= 8.0f + 18.0f;
      colorDaRating(SUB[k], &cr, &cg, &cb, &tx);
      gfx_color((GfxRect){ lx, ly + (l.h - 18.0f) * 0.5f, 18.0f, 18.0f }, 0.25f,
              cr, cg, cb, a);
      lx -= 18.0f;
    } }

  y += HM_CAB_H;
  for (t = first; t < first + nv; t++) {
    int ne = extras_n_eps(t), sum = 0, q = 0, sel = (t == ratTemp);
    float ry = y + (t - first) * (HM_CEL_H + HM_GAP);
    if (ne > maxEps) ne = maxEps;
    for (i = 0; i < ne; i++) if (hmRating[t][i] > 0) { sum += hmRating[t][i]; q++; }
    // Row label: "S2" and the season average in its own color.
    { int c = sel ? 255 : 190;
      TxtLine ls;
      snprintf(txt, sizeof txt, i18n("S%d"), extras_season_number(t));
      ls = txt_line(TXT_COND_PANEL_ITEM, txt, c, c, c + (sel ? 0 : 6), 255);
      txt_draw_alpha(ls, x, ry + (HM_CEL_H - ls.h) * 0.5f, a);
      if (q > 0) {
        int med = (sum + q / 2) / q;
        float cr, cg, cb, tx;
        GfxRect pm = { x + 54.0f, ry + 7.0f, 70.0f, HM_CEL_H - 14.0f };
        colorDaRating(med, &cr, &cg, &cb, &tx);
        gfx_ring(pm, 0.5f, 2.0f, cr, cg, cb, a);
        snprintf(txt, sizeof txt, "%.1f", med / 10.0);
        { TxtLine lm = txt_line(TXT_COND_CW_BADGE, txt, 240, 242, 246, 255);
          txt_draw_alpha(lm, pm.x + (pm.w - lm.w) * 0.5f,
                             pm.y + (pm.h - lm.h) * 0.5f, a); }
      } }
    for (i = 0; i < ne; i++) {
      int nd = hmRating[t][i];
      float cx = gx + i * (cw + HM_GAP), cr, cg, cb, tx;
      GfxRect c = { cx, ry, cw, HM_CEL_H };
      colorDaRating(nd, &cr, &cg, &cb, &tx);
      gfx_color(c, (cw < 16.0f ? cw * 0.3f : 7.0f) / HM_CEL_H, cr, cg, cb,
              a * (nd > 0 ? 1.0f : 0.8f));
      if (numbers) {
        int k = (int)(tx * 255.0f);
        TxtLine lv;
        if (nd > 0) snprintf(txt, sizeof txt, "%.1f", nd / 10.0);
        else        snprintf(txt, sizeof txt, "–");
        lv = txt_line(TXT_COND_PANEL_ITEM, txt, k, k, k, 255);
        txt_draw_alpha(lv, cx + (cw - lv.w) * 0.5f,
                           ry + (HM_CEL_H - lv.h) * 0.5f, a);
      }
    }
    // The chosen season: a white outline around its whole row.
    if (sel && ne > 0) {
      GfxRect o = { gx - 6.0f, ry - 5.0f, ne * (cw + HM_GAP) - HM_GAP + 12.0f,
                    HM_CEL_H + 10.0f };
      gfx_ring(o, 12.0f / o.h, 3.0f, 1.0f, 1.0f, 1.0f, a * 0.95f);
    }
  }
  // FOOTER: episode numbers would not fit per cell on long shows, so the
  // footer says how to read and move instead.
  { float fy = y + nv * (HM_CEL_H + HM_GAP) + 6.0f;
    char pe[160];
    if (nt > nv)
      snprintf(pe, sizeof pe, i18n("Seasons %d–%d of %d  ·  left/right picks the season for the chart below"),
               extras_season_number(first),
               extras_season_number(first + nv - 1), nt);
    else
      snprintf(pe, sizeof pe, "%s", i18n("Columns = episodes  ·  left/right picks the season for the chart below"));
    { TxtLine l = txt_line(TXT_COND_DET_META2, pe, 150, 153, 162, 255);
      txt_draw_alpha(l, x, fy, a); } }
}

static void drawRatings(float x, float y, float a) {
  int i, col = 0;
  for (i = 0; i < EX_NSOURCES; i++) {
    int v = extras_rating(i);
    char txt[8];
    // Without mdbList the IMDb still comes from the catalog, which stores 0..100;
    // in the vector the scale is "raw x 10", and for imdb the raw is 0..10.
    if (i == EX_IMDB && settings_mdblist_source(EX_IMDB)) {
      // IMDb's own daily file first (1.6.14), mdbList's copy only without it.
      const CatItem *cx = cat_item(idx);
      int d = cx ? imdb_ep_rating_title(cx->imdb) : 0;
      if (d > 0) v = d; else if (!v) v = ratingOf(idx);
    }
    if (!v) continue;
    if (extras_source_percent(i))
      snprintf(txt, sizeof txt, "%d%%", (v + 5) / 10);
    else
      snprintf(txt, sizeof txt, "%.1f", v / 10.0f);
    cardRating(x + col * (APPROVAL_CARD_W + APPROVAL_CARD_GAP), y,
               extras_path_brand(i), txt, a);
    col++;
  }
}

// "Mais como este" (More like this) tab: Trakt's /related. A column of titles
// with the year, and not the web's posters — Trakt's related returns an
// identifier and a name, and fetching a poster for twelve titles just to paint
// this tab would cost twelve network requests on every open. What the tab has
// to answer is "what else looks like this", and the name answers it.
// "Mais como este" in POSTERS, and not as a text list: that is how the web
// shows it (renderPreviewRail) and it is what the owner asked for on seeing
// the raw list. The poster comes from Trakt itself, with `extended=images` on
// /related — fetching art from another service would be one request per title
// just to paint this tab.
// "Mais como este" appears through TWO paths and they are not the same state:
//   SERIES -> it is a TAB, drawn in the SEC_CAST slot, with its own focus
//             (`relFocus`), because the cast row has a different count.
//   MOVIE  -> it is its own SECTION, SEC_RELATED, and `foco.coluna` rules.
//
// Only the first case was handled. In the movie the row RECEIVED focus (sectionN
// returns the right count) but nothing lit up and OK did not respond — it
// looked as if the whole section did not exist for the D-pad. This pair solves
// both at once.
static int relInList(void) {
  return focus.row == SEC_CAST || focus.row == SEC_RELATED;
}
static int relIndex(void) {
  return (focus.row == SEC_RELATED) ? focus.column : relFocus;
}

static void drawRelated(float x, float y, float a) {
  int n = extras_n_related(), i;
  int inList = relInList();
  int foc = relIndex();
  for (i = 0; i < n && i < 7; i++) {
    float cx = x + i * (REL_CARD_W + REL_CARD_GAP);
    GfxRect r = { cx, y, REL_CARD_W, REL_CARD_H };
    int lit = inList && i == foc;
    const char *po = extras_related_poster(i);
    const char *year = extras_related_year(i);
    GLuint t = po[0] ? tex_get_larg(po, REL_CARD_W) : 0;
    float radius = radiusPoster(REL_CARD_W, REL_CARD_H);
    if (cx + REL_CARD_W > NV_SCREEN_W - NV_DETP_X) break;
    // The same glass/accent card as the studios wraps art and caption;
    // the poster stays intact on top, getting no tint or frame.
    if (lit) {
      float ar, ag, ab;
      float heightSubtitle = 12.0f + 22.0f + (year[0] ? 6.0f + 18.0f : 0.0f) + 8.0f;
      GfxRect card = { cx - 8.0f, y - 8.0f,
                         REL_CARD_W + 16.0f, REL_CARD_H + heightSubtitle + 16.0f };
      settings_accent(&ar, &ag, &ab);
      gfx_card_focus_glass(card, 12.0f / card.h, 1.0f, a, ar, ag, ab);
    }
    { float aArt = reveal_art(&revRel[i], t != 0, SDL_GetTicks());
      if (t) {
        if (aArt < 0.999f) gfx_color(r, radius, 0.133f, 0.133f, 0.133f, a);
        gfx_tex_aspect_current = tex_aspect(po);
        gfx_rect(r, t, GFX_CARD, 0, 0, 0, radius, 0, 0, 0, a * aArt);
        gfx_tex_aspect_current = 0.0f;
      } else if (po[0] && !tex_failed(po)) {
        gfx_skeleton(r, radius, 0.133f, 0.133f, 0.133f, a);
      } else {
        gfx_color(r, radius, 0.133f, 0.133f, 0.133f, a);
      } }
    { int c = lit ? 255 : 225;
      TxtLine lt = txt_line_cut(TXT_COND_DET_META2, extras_related_title(i),
                                    c, c, c, 255, REL_CARD_W);
      txt_draw_alpha(lt, cx, y + REL_CARD_H + 12.0f, a);
      if (year[0]) {
        int cy = lit ? 174 : 156;
        TxtLine la = txt_line(TXT_COND_MINI, year, cy, cy + 2, cy + 9, 255);
        txt_draw_alpha(la, cx, y + REL_CARD_H + 12.0f + lt.h + 6.0f,
                           a * 0.95f);
      } }
  }
}

// Studio/network card: centered TMDB logo when there is one, the name when
// not — the web's `.detail-company-card` makes the same choice (img or span).
// The card is FOCUSABLE and OK opens the entity's browse (the same synthetic
// TMDB folder as the collections).
// THE NETWORK/STUDIO CARD. Three defects in one screenshot ("there's a messed
// up logo in network and studios"), and all three had the same root: the logo
// was drawn with GFX_CARD.
//
// 1. GFX_CARD IGNORES THE TEXTURE'S ALPHA — it reads only the RGB and clips by
//    the SDF. A brand logo is almost always cut out over transparency, so what
//    showed was the RGB of the transparent background (black, in most PNGs) as
//    if it were drawing. That was the "square" around the letters.
// 2. GFX_CARD does a 3% OVER-SCAN on each edge, a parallax reserve that only
//    makes sense on a poster. On a wordmark it eats the margin the file itself
//    reserves, and the art comes out with the ends cut off.
// 3. GFX_CARD DARKENS the art by 20% when `foco` is 0 (`cor *= 0.80`). A
//    brand logo has its own color; darkening it invents another.
//
// GFX_ART solves all three: full RGB and alpha, clipped by the same rounded
// mask, with no over-scan and no gain. The monochrome cut-out stays in
// GFX_BRAND; since the focused surface remains dark, the brand stays light
// while the card gets the configurable accent.
static void drawStudio(float x, float y, int i, float f, float a) {
  GfxRect r = { x, y, EST_CARD_W, EST_CARD_H };
  const char *logo = extras_studio_logo(i);
  float ar, ag, ab;
  GLuint t;
  if (f > 0.001f) {
    settings_accent(&ar, &ag, &ab);
    gfx_card_focus_glass(r, 14.0f / EST_CARD_H, f, a, ar, ag, ab);
  } else {
    frame(r, 14.0f, a);
  }
  t = logo[0] ? tex_get(logo) : 0;
  if (t) {
    float ap = tex_aspect(logo), w, h, fr, fg, fb;
    int crop;
    if (ap <= 0.0f) ap = 3.0f;
    h = 52.0f; w = h * ap;
    if (w > EST_CARD_W - 36.0f) { w = EST_CARD_W - 36.0f; h = w / ap; }
    // CUT-OUT = the image's edge is transparent (tex_color_bg returns 2).
    // It is the same measure the guide uses to decide between tinting and
    // drawing, and it looks at the FILE, it does not guess from the name.
    crop = tex_color_bg(logo, &fr, &fg, &fb) != 1;
    { GfxRect rl = { x + (EST_CARD_W - w) * 0.5f,
                     y + (EST_CARD_H - h) * 0.5f, w, h };
      gfx_tex_aspect_current = 0.0f;
      if (crop && tex_brand_dark(logo)) {
        float tone = 0.93f;
        gfx_rect(rl, t, GFX_BRAND, 0, 0, 0, 0.0f, tone, tone, tone, a);
      } else {
        gfx_rect(rl, t, GFX_ART, 0, 0, 0, 8.0f / h, 1, 1, 1, a);
      } }
  } else {
    int c = 208;
    TxtLine ln = txt_line_cut(TXT_COND_DET_META2, extras_studio_name(i),
                                  c, c, 220, 255,
                                  EST_CARD_W - 28.0f);
    txt_draw_alpha(ln, x + (EST_CARD_W - ln.w) * 0.5f,
                       y + (EST_CARD_H - ln.h) * 0.5f, a * 0.95f);
  }
}

// COLLECTION tab: the parts of the franchise, in the order TMDB returns them.
// Same vertical list as "Mais como este" — what changes is the source and the
// header with the collection's name.
static void drawCollection(float x, float y, float a) {
  int n = extras_n_collection(), i;
  float y0 = y;
  if (extras_collection_name()[0]) {
    TxtLine ln = txt_line_cut(TXT_COND_DET_META2, extras_collection_name(),
                                  150, 154, 163, 255, 900.0f);
    txt_draw_alpha(ln, x, y0, a * 0.9f);
    y0 += ln.h + 16.0f;
  }
  for (i = 0; i < n && i < 7; i++) {
    float yl = y0 + i * 52.0f;
    int lit = (focus.row == SEC_CAST) && i == relFocus;
    int c = lit ? 255 : 225;
    if (lit) {
      GfxRect track = { x - 16.0f, yl - 8.0f, 940.0f, 48.0f };
      gfx_color(track, 10.0f / 48.0f, 1, 1, 1, 0.12f * a);
    }
    { TxtLine lt = txt_line_cut(TXT_COND_DET_META, extras_collection_title(i),
                                    c, c, c, 255, 900.0f);
      txt_draw_alpha(lt, x, yl, a);
      { const char *year = extras_collection_year(i);
        if (year[0]) {
          TxtLine la = txt_line(TXT_COND_DET_META2, year, 150, 154, 163, 255);
          txt_draw_alpha(la, x + lt.w + 18.0f, yl + 2.0f, a * 0.9f);
        } } }
  }
}

// "Comentarios" (Comments) tab: Trakt's /comments/likes, most liked first. One
// line with the user and the likes, and the wrapped text below.
// Comments in CARDS side by side, with the same frame as the rating cards, so
// they don't look like loose text in the middle of a screen made of components.
// Comment card IN THE REFERENCE'S FORMAT. MEASURED on the TCL: 722x466, gap of
// 25, corner ~20. What was here was 560x240 with the name and the likes on the
// SAME line — the card fit three lines of text and cut off the rest, and the
// commenter's rating did not show.
//
// The reference splits it into three blocks, and the order matters: NAME alone
// at the top, TEXT in the middle taking what is left, and a footer "10/10  17
// likes" stuck to the bottom. Read the name, decide whether it is of interest,
// and only then read — in that order.
// Section header, as in the reference: the trakt WORDMARK, "Comentários"
// beside it, "Avaliações do Trakt" below, and the "Série | Episódio" selector.
//
// None of this existed — the cards appeared loose, without saying where they
// came from or that there were two sets. The selector is not decoration:
// EPISODE comments are another query on Trakt, and without it half the content
// was unreachable.
#define WITH_PILL_H    64.0f
#define WITH_PILL_PAD  34.0f
// Header height, measured the same way headerComments walks it: 46 for
// the title + 44 for the subtitle + the pills (series only) + 28 of breathing
// room. It comes from a function and not a constant precisely because the
// movie one is smaller — hardcoding a single number would make one of the two
// wrong.
// BASE OF THE ACTIVE TAB on the series: the ABSOLUTE y where the content of
// the SEC_CAST slot ends.
//
// It exists because that slot draws things of VERY different heights depending
// on the tab: the cast is ~230, but "Mais como este" has a 318 poster plus the
// label. The Trakt section was always stacked from the height of the CAST, so
// on choosing "Recomendações" the posters went down over it. A single height
// can't be used: using the largest would push Trakt away from the cast for no
// reason, and using the smallest is the defect the owner saw.
static float baseDaTabActive(void) {
  // The cast is drawn at NV_DETP_EL_Y itself; the other tabs at EL_Y + 40
  // (the `yTab` of drawSection). They are two different starting points.
  switch (tabIdOf(tabInfo)) {
    // Details: the stacked sections start right under the tab bar.
    case TAB_DETAILS:
      return NV_DETP_EL_Y - NV_DETP_EL_GAP_TRAKT + 44.0f;
    case TAB_RELATED:
      return NV_DETP_EL_Y + 40.0f + REL_CARD_H + 12.0f
           + NV_DETP_EL_LINE * 2.0f;          // titulo + ano sob o cartaz
    case TAB_RATINGS:
      if (ehSeries() && extras_n_seasons() > 0)
        return NV_DETP_EL_Y + 40.0f + hmHeight();
      return NV_DETP_EL_Y + 40.0f + APPROVAL_CARD_H;
    case TAB_COLLECTION: {
      int n = extras_n_collection();
      if (n > 7) n = 7;
      return NV_DETP_EL_Y + 40.0f + 30.0f + (float)n * 52.0f;
    }
    default:
      return NV_DETP_EL_Y + NV_DETP_EL_AVATAR + NV_DETP_EL_NAME_DY
           + NV_DETP_EL_ROLE_DY + NV_DETP_EL_LINE * 2.0f;
  }
}

static float heightCabComments(void) {
  return 46.0f + 44.0f + (ehSeries() ? WITH_PILL_H : 0.0f) + 28.0f;
}

// Selector labels, at file scope: the column count and the item width
// need them outside the drawing.
static const char *WITH_ROT[2] = { "TV Show", "Episode" };
// The episode pill SAYS which episode: "Episódio · T1E3". Without it the
// person has no way of knowing the cards follow the episode in focus on the
// row up there (the owner's request, #78). The text already comes out
// translated piece by piece because the assembled line is not in the language
// table.
static const char *labelPillWith(int k) {
  static char buf[64];
  int t = 0, ep = 0;
  if (k != 1) return WITH_ROT[0];
  if (episodeOfComments(&t, &ep) && t > 0 && ep > 0) {
    char te[24];
    snprintf(te, sizeof te, i18n("S%dE%d"), t, ep);
    snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s", i18n(WITH_ROT[1]), te);
    return buf;
  }
  return WITH_ROT[1];
}

// The comments row has TWO natures in sequence: the selector pills (series
// only) and, after them, the CARDS.
//
// The cards had to become columns: they were drawn three and that was it,
// with no focus, so the other five that Trakt sends (EX_COMMENT_MAX = 8) were
// unreachable — that was the "I couldn't navigate the comments".
static int nPillsWith(void) { return ehSeries() ? 2 : 0; }
static int nCardsWith(void) {
  int n = (ehSeries() && commentEp) ? extras_n_comments_ep()
                                 : extras_n_comments();
  return n > EX_COMMENT_MAX ? EX_COMMENT_MAX : n;
}

static float widthPillWith(const char *rot) {
  TxtLine l = txt_line(TXT_COND_PLR_BODY, rot, 255, 255, 255, 255);
  return l.w + WITH_PILL_PAD * 2;
}

// Draws the header and returns the Y where the CARDS start.
static float headerComments(float x, float y, float a) {
  float yy = y;
  // Wordmark. The brand is already in art/marcas/trakt.png, the same one the
  // ratings row uses — there is no "trakt" text drawn with a font, because the
  // logotype has its own design and writing the word would come out different
  // from the reference.
  //
  // GFX_CARD and not GFX_BRAND/GFX_TEXT, for the same reason as the rating
  // card: the shape modes paint with the given color and discard the texture's
  // RGB, and the wordmark would become a silhouette. gfx_icon doesn't work
  // either — it builds the path from art/icones/, and the brand lives in
  // art/marcas/.
  //
  // art/marcas/trakt_wordmark.png (282x106, with alpha) — the real wordmark,
  // supplied by the owner. Before, I drew here the circular LOGOMARK
  // (trakt.png, 96x96) stretched to the width of a wordmark, and it came out
  // as a deformed red seal that was neither one thing nor the other.
  //
  // GFX_BRAND, and not GFX_CARD: card mode IGNORES THE TEXTURE'S ALPHA and
  // paints the whole rectangle, so a BOX came out behind the letters — with
  // the old file (screenshot, flat background) and with the vector one too,
  // because there the background is transparent and the RGB underneath is
  // black.
  //
  // GFX_BRAND exists exactly for this: the shape comes from the ALPHA and the
  // color comes from uCor. It works because the wordmark is ONE COLOR ONLY. It
  // would not work for the IMDb badge, which is yellow and black and needs the
  // file's RGB — and that is why the rating card stays on GFX_CARD.
  //
  // The height rules and the width comes from the file's REAL aspect —
  // hardcoding the width would deform the drawing if the art is replaced.
  float widthBrand = 0.0f;
  { const char *cam = extras_path_brand_name("trakt_wordmark");
    GLuint t = tex_get_larg(cam, 160.0f);
    if (t) {
      float ap = tex_aspect(cam);
      float h = 34.0f;
      if (ap <= 0.0f) ap = 282.0f / 106.0f;
      widthBrand = h * ap;
      { GfxRect m = { x, yy + 6.0f, widthBrand, h };
        gfx_tex_aspect_current = 0.0f;
        gfx_rect(m, t, GFX_BRAND, 0, 0, 0, 0.0f, 1, 1, 1, a); }
      widthBrand += 14.0f;
    } }
  // Without the word "Comentários" beside the wordmark: the trakt logo already
  // says whose they are, and the subtitle right below already says what they
  // are. That was three labels for one thing.
  (void)widthBrand;
  yy += 46.0f;
  { TxtLine ls = txt_line(TXT_COND_DET_META2, "Trakt ratings", 179, 179, 179, 255);
    txt_draw_alpha(ls, x, yy, a * 0.95f); }
  yy += 44.0f;

  // The two pills. In a MOVIE only the series one exists — there is no
  // episode —, so the whole row disappears instead of showing a dead control.
  if (ehSeries()) {
    float px = x;
    int k;
    int row = SEC_COMMENTS;
    for (k = 0; k < 2; k++) {
      float w = widthPillWith(labelPillWith(k));
      GfxRect r = { px, yy, w, WITH_PILL_H };
      // MEASURED on the reference: the CHOSEN pill is WHITE with dark text, and the
      // other is #2D2D2D with white text. It is the opposite of the season
      // pills, where the chosen one stays dark and only the text turns white —
      // they are two components with their own rules, and I had applied the
      // wrong rule here.
      //
      // That is why FOCUS cannot be the inversion: the inversion is already
      // the "chosen" state. What remains is the white ring, which is the app's
      // other focus language and collides with nothing.
      float f = (level >= 1 && focus.row == row && focus.column == k)
                ? animFocus[row][k] : 0.0f;
      int sel = (commentEp == k);
      // FOCUS: white ring on the DARK pill, GROWTH on the white pill.
      //
      // A white ring around a white fill leaves a dark gap between the two,
      // and that gap is the "weird halo" — two whites separated by a black
      // line, which reads neither as focus nor as selection. On the already
      // inverted pill the focus is marked by SIZE, which is the same language
      // measured on the hero's circular buttons.
      //
      // REVISED on 16/09/2026 (NV_COR_FOCO rule, layout.h): FOCUS is the pill
      // filled in the highlight color with dark text, no ring. The CHOSEN pill
      // without focus is marked by the #6e6e6e border (3.9:1 over the
      // background) — "where you are" and "where the focus is" are
      // two things, and white is only the second. Before, the chosen one was
      // white and the focused one had a ring; with the focus also white there
      // would be two whites.
      // FIXED on 16/09/2026, the owner looking at the screenshot: "here it has
      // to be fill when selected and not the outline". The chosen-without-focus
      // was a #6e6e6e outline, and outline is precisely what the rule forbids.
      //
      // The THREE states became three FILLS of the same family, like the
      // Library's tab bar: full highlight on the focused one, highlight at 60%
      // on the chosen one at rest, #2D2D2D on the one that is neither. They are
      // three well-separated brightness steps, and none of them is a ring.
      { float grows = 1.0f + 0.07f * f;
        float dw = r.w * (grows - 1.0f), dh = r.h * (grows - 1.0f);
        GfxRect rc = { r.x - dw * 0.5f, r.y - dh * 0.5f, r.w + dw, r.h + dh };
        float lum = 0.176f;                     // #2D2D2D
        gfx_color(rc, NV_RADIUS_PILL, lum, lum, lum, a);
        if (f > 0.01f) { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
                         gfx_color(rc, NV_RADIUS_PILL, ar, ag, ab, f * a); }
        else if (sel) { float ar, ag, ab; settings_accent(&ar, &ag, &ab);
                        gfx_color(rc, NV_RADIUS_PILL, ar * 0.6f, ag * 0.6f,
                                ab * 0.6f, a); }
        r = rc; }
      // THE TEXT INK IS COMPUTED, not hardcoded: the highlight color is the
      // person's choice in Settings, and with a dark highlight black over its
      // 60% would be the same contrast defect in reverse. Rec.709 luminance of
      // the surface the text will land on, as a STEP in the middle of the
      // spring (f > 0.5) because an already rasterized line does not change
      // color.
      { float ar, ag, ab, ls; int color;
        settings_accent(&ar, &ag, &ab);
        if (f > 0.5f)   ls = 0.2126f*ar + 0.7152f*ag + 0.0722f*ab;
        else if (sel)   ls = (0.2126f*ar + 0.7152f*ag + 0.0722f*ab) * 0.6f;
        else            ls = 0.176f;
        color = (ls > 0.55f) ? 17 : 255;
        { TxtLine l = txt_line(TXT_COND_PLR_BODY, labelPillWith(k), color, color, color, 255);
          txt_weight(l, r.x + (r.w - l.w) * 0.5f, r.y + (r.h - l.h) * 0.5f, a, 0.5f); } }
      px += w + WITH_PILL_GAP;
    }
    yy += WITH_PILL_H;
  }
  return yy + 28.0f;
}

static void drawComments(float x, float y, float a) {
  int daSeries = !(ehSeries() && commentEp);
  int n = daSeries ? extras_n_comments() : extras_n_comments_ep();
  int i;
  y = headerComments(x, y, a);
  // Loading and "there is none" are the SAME empty list; without separating the
  // two, the episode seemed never to have any comment at all.
  if (n == 0 && settings_style16() && !daSeries && extras_comments_ep_loading()) {
    for (int k = 0; k < 3; k++)
      gfx_skeleton((GfxRect){ x + k * (WITH_CARD_W + 24.0f), y, WITH_CARD_W, WITH_CARD_H },
                    24.0f / WITH_CARD_H, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
                    NV_COLOR_SKELETON_B, a);
    return;
  }
  if (n == 0) {
    const char *msg = (!daSeries && extras_comments_ep_loading())
                    ? "Loading comments…"
                    : "No comments yet.";
    TxtLine l = txt_line(TXT_COND_DET_META2, msg, 150, 154, 163, 255);
    txt_draw_alpha(l, x, y, a * 0.9f);
    return;
  }
  // ALL the cards, not three: the others Trakt sends were unreachable. What
  // limits what appears is the side clipping below, and what brings those
  // off-screen is the row's horizontal scroll.
  for (i = 0; i < n; i++) {
    float cx = x + i * (WITH_CARD_W + WITH_CARD_GAP) - scrollSec[SEC_COMMENTS];
    GfxRect card = { cx, y, WITH_CARD_W, WITH_CARD_H };
    int foc = (level >= 1 && focus.row == SEC_COMMENTS &&
               focus.column - nPillsWith() == i);
    float px, larg;
    // Off screen on both sides: don't even draw. There are up to 8 cards of 722
    // px, and painting those nobody sees costs fill rate on a device where it
    // is the scarce resource.
    if (cx > NV_SCREEN_W || cx + WITH_CARD_W < 0.0f) continue;
    char footer[64];
    px = cx + WITH_PAD; larg = WITH_CARD_W - WITH_PAD * 2;
    // FILLED FOCUS, NOT OUTLINED. It was a ring in the highlight color around
    // the card; the owner had the outline removed here too. The focused card
    // becomes the light surface #F5F5F5 and the three lines of text invert —
    // same language as the rest of the app (font sheet, side panel, Agenda).
    //
    // The swap is a STEP and not interpolated: `txt_line` keeps the line
    // already rasterized in the requested color, so a color varying per frame
    // would be a new cache entry per frame.
    frame(card, 20.0f, a);
    int inkEsc = 1;   // tinta escura sobre o foco (realce claro); 0 = clara
    if (foc) { float fr, fg, fb; inkEsc = settings_accent_ink(&fr, &fg, &fb) < 0.5f;
      gfx_color(card, 20.0f / (WITH_CARD_W < WITH_CARD_H ? WITH_CARD_W
                                                     : WITH_CARD_H),
              fr, fg, fb, a); }

    { TxtLine lu = txt_line_cut(TXT_COND_ROW_TITLE,
                                    daSeries ? extras_comment_user(i)
                                            : extras_comment_ep_user(i),
                                    foc ? (inkEsc ? 17 : 255) : 238, foc ? (inkEsc ? 17 : 255) : 241,
                                    foc ? (inkEsc ? 20 : 255) : 248, 255, larg);
      txt_draw_alpha(lu, px, y + WITH_PAD, a); }

    // The text stops BEFORE the footer: without the line cap it went over the
    // likes. 6 lines of 30 end at 246; the footer starts at 288.
    txt_block(TXT_COND_DET_META2, daSeries ? extras_comment_text(i)
                                     : extras_comment_ep_text(i),
              foc ? (inkEsc ? 45 : 235) : 190, foc ? (inkEsc ? 47 : 236) : 195, foc ? (inkEsc ? 52 : 240) : 205,
              px, y + WITH_PAD + 42.0f, larg, 30.0f, a * 0.95f, 6);

    { int rating = daSeries ? extras_comment_rating(i)
                         : extras_comment_ep_rating(i);
      int cur  = daSeries ? extras_comment_likes(i)
                         : extras_comment_ep_likes(i);
      if (rating > 0)
        snprintf(footer, sizeof footer, i18n("%d/10   %d likes"), rating, cur);
      else
        snprintf(footer, sizeof footer, i18n("%d likes"), cur);
      { TxtLine lr = txt_line(TXT_COND_CAPTION2, footer,
                                foc ? (inkEsc ? 88 : 215) : 132, foc ? (inkEsc ? 90 : 216) : 138,
                                foc ? (inkEsc ? 96 : 222) : 150, 255);
        txt_draw_alpha(lr, px, y + WITH_CARD_H - WITH_PAD - lr.h, a * 0.9f); } }
  }
}

// --- THE TWO ON-DEMAND SECTIONS ---------------------------------------------
//
// THE TEASER: what the section shows before anyone enters it. Three lines in
// the SAME typography and the SAME gaps that the header of the two modules uses
// (TXT_HEADLINE, then TXT_DET_META2), so the title doesn't jump when the real
// panel is born on top of it — only the body appears below.
//
// The third line states the COST. It is not a technical excuse leaked onto the
// screen: it is the answer to the question the drawing raises by itself ("why
// is this empty if everything else has already loaded?"). The same one the
// comments section answers with the "Série | Episódio" selector, which also
// only fetches when chosen.
static float drawCall(float x, float y, const char *title_text,
                            const char *source2, const char *cost, float a) {
  TxtLine lt = txt_line(TXT_COND_HEADLINE, i18n(title_text), 255, 255, 255, 255);
  TxtLine lf = txt_line_cut(TXT_COND_DET_META2, i18n(source2), 150, 153, 162, 255,
                                NV_SCREEN_W - NV_DETP_X * 2);
  TxtLine lc = txt_line_cut(TXT_COND_DET_META2, i18n(cost), 108, 111, 120, 255,
                                NV_SCREEN_W - NV_DETP_X * 2);
  txt_draw_alpha(lt, x, y, a);
  txt_draw_alpha(lf, x, y + lt.h + 6.0f, a * 0.95f);
  txt_draw_alpha(lc, x, y + lt.h + 6.0f + lf.h + 10.0f, a * 0.9f);
  return lt.h + 6.0f + lf.h + 10.0f + lc.h;
}

// THE THREE CHARTS, stacked. Each returns what it occupied — the only way to
// know the height, because it depends on the text that fit and on how many
// episodes answered.
//
// The page's `a` is not passed on: the modules draw with txt_draw and
// gfx_color with their own alpha, with no opacity parameter. It is not a problem
// here because these sections sit ~1900 px from the top of the document and
// only show with the page already settled (pg == 1); opening the screen never
// shows them.
static float drawAudience(int band, float x, float y, float a) {
  GfxRect r = { x, y, NV_SCREEN_W - NV_DETP_X * 2, 0.0f };
  // The TEASER stays only in the FIRST band: the other two don't even exist
  // before someone enters (sectionN returns 0), so repeating the notice three
  // times would be three times the same paragraph about the same thing.
  if (!audIsOpen)
    return drawCall(x, y, "Season audience",
                          "How many people on Trakt watched each episode",
                          "Loads when you move down here",
                          a);
  if (band == 0) return series_audio_arc(r);
  if (band == 1) return series_audio_radar(r);
  return series_audio_digital(r);
}

// QUOTES ON THE LEFT, FACT SHEET ON THE RIGHT. They are two different sources
// (Wikiquote and Wikidata) with VERY different coverage — 11 of 14 movies have
// quotes, 2 of 12 series; the Wikidata sheet almost always has some field —,
// and that is why they sit side by side and not one under the other: the right
// column is what keeps the section from being a whole screen with a single
// "there is none" line in the middle.
static float drawPhrases(float x, float y, float a) {
  GfxRect q = { x, y, FR_COL_W, 0.0f };
  GfxRect f = { x + FR_COL_W + FR_COL_GAP, y,
                NV_SCREEN_W - NV_DETP_X * 2 - FR_COL_W - FR_COL_GAP, 0.0f };
  float hq, hf;
  if (!phrasesIsOpen)
    return drawCall(x, y, "Quotes and production sheet",
                          "From Wikiquote and Wikidata",
                          "Loads when you move down here",
                          a);
  hq = series_quotes_draw(q);
  hf = series_quotes_draw_facts(f);
  return hq > hf ? hq : hf;
}

// POINTER (#99). r < 0 = hero button `c` (level 0); otherwise section r,
// column c (level 1) — the same variables the arrows change in detail_event.
static void pointerDetail(int r, int c) {
  if (r < 0) {
    if (c < 0 || c >= nButtons()) return;
    level = 0; button = c;
    return;
  }
  if (r >= N_SECTIONS || c < 0 || c >= sectionColumns(r)) return;
  level = 1;
  focus.row = r; focus.column = c; focus.columnRemembered[r] = c;
}
// Height of the clickable area of a section item; 0 = a section the pointer
// does not focus per item (single drawing, internal list with its own focus).
static float heightTarget(int r) {
  switch (r) {
    case SEC_SEASONS: return seasonH();
    case SEC_EPISODES:  return epH();
    case SEC_TABS_INFO:  return onePg() ? BAR_H : NV_DETP_TAB_H;
    case SEC_TRAILERS:   return NV_DETF_TR_VIDEO_H;
    case SEC_STUDIOS:   return EST_CARD_H;
    case SEC_CAST:     return NV_DETP_EL_AVATAR + 90.0f;
    default:             return 0.0f;
  }
}

static float groupAlpha(int r) {
  float gone = (winTop - (groupTop[r] - scrollY)) / 90.0f;
  if (r == SEC_PHRASES && focus.row == r && level >= 1) gone = 0.0f;
  return (0.72f + 0.28f * anim_clamp(pg, 0.0f, 1.0f)) * (1.0f - anim_clamp(gone, 0.0f, 1.0f));
}
// At rest only the names of a film's tabs show, not the tops of what is under them.
static float underTabs(int r) {
  if (!tabsFirst() || r == SEC_TABS_INFO || groupTop[r] != groupTop[SEC_TABS_INFO]) return 1.0f;
  return anim_clamp(barK[SEC_TABS_INFO], 0.0f, 1.0f);
}
static void drawSection(int r, float a, Uint32 now) {
  int n = sectionN(r);
  // 1.6: WHICH ROW HAS THE FOCUS must read from across the room (Roro: the
  // cast row and the tab row looked alike). Rows other than the focused one
  // step back to 55%, on a spring; nothing dims while the hero has focus.
  if (settings_style16() && r < 16 && !isBar(r)) {
    float k = lineFocusA[r] < 0.0f ? 0.0f : lineFocusA[r] > 1.0f ? 1.0f : lineFocusA[r];
    a *= 0.55f + 0.45f * k;
  }
  if (onePg() && r < N_SECTIONS) {
    // Steps back while the buttons have the focus, and a group that leaves
    // through the top fades within its first 90 px instead of crossing the text.
    a *= groupAlpha(r);
    a *= underTabs(r);
    if (a <= 0.005f) return;
  }
  // Info tab other than "Criador e elenco": the web SWAPS the section's
  // content (per-episode ratings, row of similar titles, trailer). None of
  // that data exists in the native catalog, and the web shows exactly this
  // line when the data is missing (`.series-insight-empty`).
  //
  // Swap, and not overlay: on the first capture from the device the message
  // came out ON TOP of the cast avatars, and both became illegible.
  if (ehSeries()) { int tab = tabIdOf(tabInfo);
    float yTab = onePg() ? contentSec[SEC_CAST] - scrollY + 10.0f
                         : NV_DETP_EL_Y - scrollY + 40.0f;
    if (r == SEC_CAST && tab == TAB_RATINGS) {
      // A series with per-episode ratings shows the web's panel; the rest (movie, or
      // a series without that source) falls back to the rating cards.
      if (ehSeries() && extras_n_seasons() > 0)
        drawRatingsEpisode(NV_DETP_X, yTab, a);
      else
        drawRatings(NV_DETP_X, yTab, a);
      return;
    }
    if (r == SEC_CAST && tab == TAB_RELATED) {
      drawRelated(NV_DETP_X, yTab, a); return;
    }
    if (r == SEC_CAST && tab == TAB_COLLECTION) {
      drawCollection(NV_DETP_X, yTab, a); return;
    }
    if (r == SEC_CAST && tab == TAB_COMMENTS) {
      drawComments(NV_DETP_X, yTab, a); return;
    } }
  if (n <= 0) return;
  // MOVIE reads the stacked layout; SERIES keeps the measured coordinates. Note
  // that on the series the GROUP's top and the DRAWING y are different numbers
  // (the seasons group starts at 1080 and the pill is drawn at 1160), which is
  // why the two constants coexist instead of one coming from the other.
  float y;
  if (!ehSeries() || onePg()) y = contentSec[r];
  else switch (r) {
    case SEC_SEASONS: y = NV_DETP_TEMP_Y; break;
    case SEC_EPISODES:  y = NV_DETP_EP_Y;   break;
    case SEC_TABS_INFO:  y = NV_DETP_TAB_Y;  break;
    // THE TRAKT SECTION IS STACKED, not measured: it comes AFTER the cast and the
    // cast's height varies (a long name wraps onto two lines). The `default`
    // below sent it to NV_DETP_EL_Y, which is the y of the CAST itself — that is
    // why it was drawn over the avatars.
    //
    // Fixing recomputeLayout was not enough: that governs focus and scroll,
    // and this switch is what chooses where to DRAW. They were two numbers for
    // the same place, and only one of them had been fixed.
    // Studios is stacked like the comments: it comes AFTER the tab's row, and
    // the `default` would send it to the cast's y — over the avatars.
    case SEC_AUD_ARC:
    case SEC_AUD_RADAR:
    case SEC_AUD_DIGITAL:
    case SEC_TRAILERS:
    case SEC_PHRASES:
    case SEC_COMMENTS:
    case SEC_STUDIOS:    y = contentSec[r]; break;
    default:             y = NV_DETP_EL_Y;   break;
  }
  y -= scrollY;

  // SECTION TITLE ("Temporadas", "Elenco"), like the reference. The port had
  // no header at all and the rows appeared loose, without saying what they
  // were. It sits ABOVE the row and disappears along with it on scroll.
  // Only "Temporadas". The cast row is already labeled by the TAB above it
  // ("Criador e elenco"), and an "Elenco" header right below it said the same
  // thing twice — on the first attempt the two even overlapped.
  // On the SERIES only "Temporadas": the cast row is already labeled by the
  // "Criador e elenco" tab right above, and an "Elenco" header below it said
  // the same thing twice. On the MOVIE there are no tabs, so each section
  // carries its own name — which is what makes the page legible without the bar.
  //
  // On the SERIES there is NO header AT ALL. There used to be "Temporadas"
  // above the row of pills; the reference on the device doesn't have it: the
  // "Temporada 1" pill already says what the row is, and the label above it
  // repeated the word twice on consecutive lines. On the MOVIE each section
  // still carries its own name, because there is no tab bar there to say what
  // is what.
  { const char *cab = headerOf(r);   // on the series, only "Trailers"
    if (cab) {
      TxtLine lc = txt_line(TXT_COND_HEADLINE, cab, 245, 248, 255, 255);
      txt_draw_alpha(lc, NV_DETP_X, y - lc.h - NV_DETF_CAB_GAP, a);
    } }
  { float alt = heightSection(r);
    if (y > NV_SCREEN_H || y + alt < -40.0f) return; }

  // The summary of the CHOSEN season, above the pills. After the culling (it
  // draws above `y`, within the same strip) and before the column loop,
  // because it belongs to no pill: it is one line per ROW. On a movie
  // sectionN(SEC_SEASONS) already returned 0 and we never get here.
  if (r == SEC_SEASONS && onePg()) {
    // No line of its own here: it closes the seasons' line on the right.
    GfxRect b = barBox(r, n - 1, y);
    float end = b.x + b.w + 14.0f;
    summarySeason(end, y + NV_DETP_TEMP_SUMMARY_DY + seasonH() * 0.5f + 14.0f, a);
  } else if (r == SEC_SEASONS) summarySeason(NV_DETP_X, y, a);

  // On the series the studios/networks section has no external header — the
  // title comes out here, like the "trakt Comentarios" comes out inside the
  // comments section.
  if (r == SEC_STUDIOS && ehSeries()) {
    TxtLine lt = txt_line(TXT_COND_DET_META2, "Networks and studios", 150, 154, 163, 255);
    txt_draw_alpha(lt, NV_DETP_X, y, a * 0.9f);
  }

  for (int c = 0; c < n && c < N_ITEMS; c++) {
    float f = animFocus[r][c];
    float x = xItem(r, c) - scrollSec[r];
    float w = widthItem(r, c);
    if (isBar(r)) { GfxRect b = barBox(r, c, y); x = b.x; w = b.w; }
    if (x > NV_SCREEN_W || x + w < -w) continue;
    if (pointer_active() && a > 0.3f && c < sectionColumns(r) && heightTarget(r) > 0.0f)
      pointer_target(x, r == SEC_STUDIOS && ehSeries() ? y + EST_TITLE_H : y,
                    w, heightTarget(r), pointerDetail, NULL, r, c);
    switch (r) {
      case SEC_SEASONS: {
        GfxRect b = { x, y, w, seasonH() };
        if (isBar(r)) drawBarWord(r, c, b, c == season, f, a);
        else drawSeason(b, c, f, a);
        if (focus.row == r && focus.column == c) drawHold(b, a);
        break;
      }
      case SEC_EPISODES: {
        GfxRect b = { x, y, epW(), epH() };
        drawEpisode(b, c, f, a, now);
        if (focus.row == r && focus.column == c) {
          GfxRect th = { x, y, epW(), epThumbH() };
          drawHold(th, a);
        }
        break;
      }
      case SEC_TABS_INFO: {
        if (isBar(r)) { drawBarWord(r, c, (GfxRect){ x, y, w, BAR_H }, c == tabInfo, f, a); break; }
        drawTabInfo(x, y, c, f, a);
        if (c + 1 < n && !settings_style16()) {
          TxtLine d = txt_line(TXT_COND_PLR_BODY, "|", 128, 128, 128, 255);
          txt_weight(d, x + w + NV_DETP_TAB_SEP,
                   y + (NV_DETP_TAB_H - d.h) * 0.5f, a, 1.4f);
        }
        break;
      }
      case SEC_TRAILERS: drawTrailer(x, y, c, f, a); break;
      // They reuse the drawing that already served the series TABS: it is the same
      // content, only now in a section of its own instead of behind a tab.
      case SEC_RELATED:
        if (c == 0) {
          if (relatedLoading()) drawSkeletonRelated(y, a);
          else                          drawRelated(NV_DETP_X, y, a);
        }
        break;
      case SEC_COMMENTS:  drawComments(NV_DETP_X, y, a); break;
      // ONCE ONLY, and not once per column: the columns of these two are positions
      // inside a single drawing (the featured episode, the featured quote),
      // like the "Mais como este" posters on the movie. The measured height goes
      // back to the next frame's stacking.
      case SEC_AUD_ARC:
      case SEC_AUD_RADAR:
      case SEC_AUD_DIGITAL:
        if (c == 0)
          audAlt[r - SEC_AUD_ARC] =
              drawAudience(r - SEC_AUD_ARC, NV_DETP_X, y, a);
        break;
      case SEC_PHRASES:
        if (c == 0) phrasesAlt = drawPhrases(NV_DETP_X, y, a);
        break;
      case SEC_STUDIOS:
        drawStudio(x, y + (ehSeries() ? EST_TITLE_H : 0.0f), c, f, a);
        break;
      case SEC_DETAILS: drawDetails(x, y, f, a); break;
      default: drawCast(x, y, c, f, a); break;
    }
  }

}

// The page's structure shows while Cinemeta answers. It does not enter
// sectionN(): a skeleton gets no focus and invents no items. It takes exactly
// the final coordinates of the seasons/episodes, so the answer only fills in
// the blocks and doesn't shift the page under the remote control.
static void drawSkeletonEpisodes(float a) {
  int c;
  float yt, ye;
  if (!ehSeries() || cat_n_episodes(idx) > 0 ||
      !desc_episodes_loading(idx)) return;
  if (onePg()) a *= groupAlpha(SEC_SEASONS);   // they leave like the real ones
  if (a <= 0.005f) return;
  yt = (onePg() ? contentSec[SEC_SEASONS] : NV_DETP_TEMP_Y) - scrollY;
  ye = (onePg() ? contentSec[SEC_EPISODES] : NV_DETP_EP_Y) - scrollY;

  if (yt < NV_SCREEN_H && yt + seasonH() > 0) {
    for (c = 0; c < 3; c++) {
      float w = c == 0 ? 238.0f : 214.0f;
      GfxRect p = { NV_DETP_X + c * 276.0f, yt, w, seasonH() };
      if (onePg()) p = (GfxRect){ NV_DETP_X + c * 156.0f, yt + BAR_H * 0.5f - 12.0f, 116.0f, 24.0f };
      gfx_color(p, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    }
  }
  if (onePg() && epClean())
    for (c = 0; c < 5; c++)
      gfx_skeleton((GfxRect){ NV_DETP_X + c * epStep(), ye, epW(), epThumbH() },
                   20.0f / epThumbH(), 0.10f, 0.10f, 0.11f, a);
  if (ye < NV_SCREEN_H && ye + epH() > 0 && !epClean()) {
    for (c = 0; c < 3; c++) {
      float x = NV_DETP_X + c * NV_DETP_EP_STEP;
      GfxRect card = { x, ye, NV_DETP_EP_W, NV_DETP_EP_H };
      GfxRect badge = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_BADGE_Y,
                       108.0f, NV_DETP_EP_BADGE_H };
      GfxRect title_text = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_TITLE_Y,
                         292.0f, 25.0f };
      GfxRect sin1 = { x + NV_DETP_EP_PAD, ye + NV_DETP_EP_SIN_Y,
                       NV_DETP_EP_TEXT_W, 18.0f };
      GfxRect sin2 = { sin1.x, sin1.y + NV_DETP_EP_LD_SIN, 420.0f, 18.0f };
      gfx_color(card, NV_DETP_EP_RADIUS / NV_DETP_EP_H,
              0.105f, 0.11f, 0.12f, a * 0.82f);
      gfx_color(badge, 0.48f, 0.19f, 0.20f, 0.22f, a * 0.70f);
      gfx_color(title_text, 0.5f, 0.25f, 0.26f, 0.28f, a * 0.62f);
      gfx_color(sin1, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
      gfx_color(sin2, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.52f);
    }
  }
}

// The movie's RECOMMENDATIONS: five posters and the title line, at the final
// coordinates. Same rule as the episodes skeleton — it takes exactly the place
// the content will take, so the arrival of the answer only fills in.
static void drawSkeletonRelated(float y, float a) {
  int c;
  if (y > NV_SCREEN_H || y + REL_CARD_H < -40.0f) return;
  for (c = 0; c < 5; c++) {
    float x = NV_DETP_X + c * (REL_CARD_W + REL_CARD_GAP);
    GfxRect card = { x, y, REL_CARD_W, REL_CARD_H };
    GfxRect ttl  = { x, y + REL_CARD_H + 12.0f, REL_CARD_W * 0.82f, 20.0f };
    GfxRect year  = { x, y + REL_CARD_H + 40.0f, 62.0f, 15.0f };
    if (x + REL_CARD_W > NV_SCREEN_W - NV_DETP_X) break;
    gfx_color(card, radiusPoster(REL_CARD_W, REL_CARD_H), 0.133f, 0.133f, 0.133f, a * 0.82f);
    gfx_color(ttl, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_color(year, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// Same idea for the movie's CAST: six avatars and the two text lines at
// the final coordinates, with the "Elenco" header in its place.
static void drawSkeletonCast(float a) {
  if (!castLoading()) return;
  float y = contentSec[SEC_CAST] - scrollY;
  if (y > NV_SCREEN_H || y + NV_DETF_EL_ALT < -40.0f) return;
  if (onePg()) a *= groupAlpha(SEC_CAST) * underTabs(SEC_CAST);
  if (a <= 0.005f) return;
  if (headerOf(SEC_CAST)) {
    TxtLine lc = txt_line(TXT_COND_HEADLINE, headerOf(SEC_CAST), 245, 248, 255, 255);
    txt_draw_alpha(lc, NV_DETP_X, y - lc.h - NV_DETF_CAB_GAP, a); }
  for (int c = 0; c < 6; c++) {
    float x = NV_DETP_X + c * NV_DETP_EL_STEP;
    GfxRect av = { x, y, NV_DETP_EL_AVATAR, NV_DETP_EL_AVATAR };
    GfxRect name_str = { x, y + NV_DETP_EL_AVATAR + NV_DETP_EL_NAME_DY + 4.0f,
                     c % 2 ? 150.0f : 184.0f, 20.0f };
    GfxRect role = { x, name_str.y + NV_DETP_EL_ROLE_DY, 110.0f, 16.0f };
    gfx_color(av, 0.5f, 0.17f, 0.18f, 0.20f, a * 0.62f);
    gfx_color(name_str, 0.5f, 0.22f, 0.23f, 0.25f, a * 0.55f);
    gfx_color(role, 0.5f, 0.20f, 0.21f, 0.23f, a * 0.45f);
  }
}

// PERSON SHEET — the screen the web calls castDetailScreen. It takes the whole
// screen over an opaque background, with the photo and bio on the left and the
// filmography in poster cards on the right. There is no measured web layout to
// copy here (the web screen is a scrollable page of fluid width), so the
// measurements follow those this screen already uses: gutter of 96, poster of
// 212x318, card with the same radius as the others.

static void drawPerson(float a) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, a);

  { GLuint t = person_photo()[0] ? tex_get(person_photo()) : 0;
    GfxRect r = { NV_DETP_X, 96.0f, PES_PHOTO_W, PES_PHOTO_H };
    if (t) {
      gfx_tex_aspect_current = tex_aspect(person_photo());
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, radiusPoster(PES_PHOTO_W, PES_PHOTO_H), 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(r, radiusPoster(PES_PHOTO_W, PES_PHOTO_H), 0.13f, 0.13f, 0.13f, a);
    } }

  { float y = 96.0f + PES_PHOTO_H + 32.0f;
    TxtLine ln = txt_line_cut(TXT_COND_TITLE3, person_name(), 245, 248, 255, 255,
                                  PES_PHOTO_W);
    txt_draw_alpha(ln, NV_DETP_X, y, a);
    y += ln.h + 10.0f;
    if (person_area()[0]) {
      TxtLine la = txt_line(TXT_COND_DET_META2, person_area(), 150, 154, 163, 255);
      txt_draw_alpha(la, NV_DETP_X, y, a * 0.9f);
      y += la.h + 18.0f;
    }
    if (person_bio()[0])
      txt_block(TXT_COND_DET_META2, person_bio(), 190, 195, 205, NV_DETP_X, y,
                PES_PHOTO_W, 32.0f, a * 0.9f, 6);
  }

  { int n = person_n_credits(), i;
    float x0 = PES_COL_X;
    TxtLine lt = txt_line(TXT_COND_HEADLINE, "Filmography", 245, 248, 255, 255);
    int watched = 0;
    txt_draw_alpha(lt, x0, 96.0f, a);
    for (i = 0; i < n; i++) watched += known_seen(person_credit_kind(i), person_credit_tmdb(i), NULL) == 2;
    if (watched) {
      char s[64];
      snprintf(s, sizeof s, i18n("%d watched"), watched);
      TxtLine l = txt_line(TXT_COND_DET_META2, s, 150, 154, 163, 255);
      txt_draw_alpha(l, x0 + lt.w + 22.0f, 96.0f + (lt.h - l.h) * 0.5f + 2.0f, a);
    }
    // An empty grid said nothing (Roro saw a blank page, 2026-12-08): say
    // whether it is still loading, failed, or the person has no titles.
    if (n == 0) {
      int st = person_state();
      TxtLine lm = txt_line(TXT_COND_DET_META2,
                              st == 0 ? "Loading filmography…"
                              : st < 0 ? "Could not load the filmography."
                                       : "No titles found.",
                              150, 154, 163, 255);
      txt_draw_alpha(lm, x0, 96.0f + lt.h + 28.0f, a);
    }
    for (i = 0; i < n; i++) {
      int col = i % PES_BY_LINE, lin = i / PES_BY_LINE;
      float x = x0 + col * (PES_CARD_W + PES_CARD_GAP);
      float y = 96.0f + lt.h + 28.0f + (lin - personLine) * (PES_CARD_H + 92.0f);
      if (lin < personLine) continue;
      GfxRect r = { x, y, PES_CARD_W, PES_CARD_H };
      const char *po = person_credit_poster(i);
      GLuint t = po[0] ? tex_get_larg(po, PES_CARD_W) : 0;
      if (y + PES_CARD_H > NV_SCREEN_H - 24.0f) break;
      if (i == personFocus && !eyes_card(r, radiusPoster(PES_CARD_W, PES_CARD_H), 1.0f, a)) {
        GfxRect ring = { r.x - 4, r.y - 4, r.w + 8, r.h + 8 };
        gfx_color(ring, radiusPoster(PES_CARD_W, PES_CARD_H), 1, 1, 1, a);
      }
      if (t) {
        gfx_tex_aspect_current = tex_aspect(po);
        gfx_rect(r, t, GFX_CARD, i == personFocus ? 1.0f : 0.0f, 0, 0,
                 radiusPoster(PES_CARD_W, PES_CARD_H), 0, 0, 0, a);
        gfx_tex_aspect_current = 0.0f;
      } else {
        gfx_color(r, radiusPoster(PES_CARD_W, PES_CARD_H), 0.13f, 0.13f, 0.13f, a);
      }
      // The same check as on every poster. A show watched in part says how much.
      { const char *seen = known_seen_text(person_credit_kind(i), person_credit_tmdb(i));
        if (known_seen(person_credit_kind(i), person_credit_tmdb(i), NULL) == 2)
          card_watched_disc(r.x + r.w - 40.0f, r.y + 12.0f, 28.0f, a);
        else if (seen[0]) {
          TxtLine l = txt_line_cut(TXT_COND_MINI, seen, 235, 235, 240, 255, r.w - 48.0f);
          GfxRect pill = { r.x + 12.0f, r.y + r.h - l.h - 24.0f, l.w + 24.0f, l.h + 12.0f };
          gfx_color(pill, 0.5f, 0.13f, 0.13f, 0.15f, 0.94f * a);
          txt_draw_alpha(l, pill.x + 12.0f, pill.y + 6.0f, a);
        } }
      { TxtLine lc = txt_line_cut(TXT_COND_DET_META2, person_credit_title(i),
                                      230, 234, 242, 255, PES_CARD_W);
        txt_draw_alpha(lc, x, y + PES_CARD_H + 12.0f, a);
        { const char *year = person_credit_year(i);
          const char *pap = person_credit_role(i);
          char sub[96];
          snprintf(sub, sizeof sub, "%s%s%s", year,
                   (year[0] && pap[0]) ? "  \xc2\xb7  " : "", pap);
          if (sub[0]) {
            TxtLine ls = txt_line_cut(TXT_COND_MINI, sub, 140, 144, 153, 255,
                                          PES_CARD_W);
            txt_draw_alpha(ls, x, y + PES_CARD_H + 12.0f + lc.h + 6.0f,
                               a * 0.9f);
          } } }
    } }
}


// The focused episode, written big over the show's art. Laid out from the top
// down with fixed places, so moving along the row changes words, not positions.
static const CatEp *episodeOf(int s, int e) {
  for (int k = 0, n = cat_n_episodes(idx); k < n; k++) {
    const CatEp *ep = cat_episode(idx, k);
    if (ep && ep->season == s && ep->episode2 == e) return ep;
  }
  return NULL;
}
static void drawEpWords(const CatItem *ci, const CatEp *ep, float a) {
  char line[200];
  float x = NV_DETP_X, y = onePg() ? NV_ONE_TEXT_Y - 4.0f + heroDrop() : 172.0f;
  snprintf(line, sizeof line, i18n("Season %d  \xc2\xb7  Episode %d"), ep->season, ep->episode2);
  txt_draw_alpha(txt_line(TXT_COND_DET_META2, line, 196, 199, 206, 255), x, y, a);
  y += 34.0f;
  if (ep->name_str[0]) snprintf(line, sizeof line, "%s", ep->name_str);
  else snprintf(line, sizeof line, i18n("Episode %d"), ep->episode2);
  { TxtLine l = txt_line_cut(TXT_COND_TITLE2, line, 255, 255, 255, 255, 1000.0f);
    txt_draw_alpha(l, x, y, a); y += l.h + 10.0f; }

  // runtime · date · ratings, and how much is left when it was started
  { float cx = x, yc = y + 16.0f;
    const char *parts[2] = { ep->duration, ep->data };
    if (watched_ep_state(cat_id_source(ci), ep->season, ep->episode2) == 1)
      cx += drawWatched(cx, yc, a);
    for (int i = 0; i < 2; i++) {
      if (!parts[i][0]) continue;
      if (cx > x) { drawPoint(cx + NV_DETW2_SEP, yc, 0.502f, a); cx += NV_DETW2_SEP * 2 + NV_DETW2_POINT_D; }
      TxtLine l = txt_line(TXT_COND_DET_META, parts[i], 205, 207, 213, 255);
      txt_draw_alpha(l, cx, yc - l.h * 0.5f, a); cx += l.w;
    }
    if (badge_imdb_visible()) {
      int ni = imdb_ep_rating(ci->imdb, ep->season, ep->episode2);
      if (ni > 0) cx += 22.0f + badge_imdb(cx > x ? cx + 22.0f : cx, yc - BADGE_H * 0.5f, ni, 0, a);
    }
    if (ci->progress > 2 && ci->progress < 90 && ci->season == ep->season && ci->episode2 == ep->episode2) {
      int tot = cat_minutes(ep->duration), left = tot * (100 - ci->progress) / 100;
      float ar, ag, ab; settings_accent(&ar, &ag, &ab);
      GfxRect tr = { cx + 26.0f, yc - 3.0f, 200.0f, 6.0f };
      gfx_color(tr, 0.5f, 1, 1, 1, 0.25f * a);
      gfx_color((GfxRect){ tr.x, tr.y, tr.w * (ci->progress / 100.0f), tr.h }, 0.5f, ar, ag, ab, a);
      if (left > 0) {
        snprintf(line, sizeof line, i18n("%dm left"), left);
        TxtLine l = txt_line(TXT_COND_DET_META, line, 205, 207, 213, 255);
        txt_draw_alpha(l, tr.x + tr.w + 16.0f, yc - l.h * 0.5f, a);
      }
    }
    y += 46.0f; }
  if (ep->synopsis[0])
    txt_block(TXT_COND_DET_SIN, ep->synopsis, 236, 237, 241, x, y, onePg() ? 900.0f : 840.0f, 36.0f, a,
              onePg() ? 2 : 3);
}

// THE WORDS OF ONE EPISODE FADE INTO THE NEXT'S (2.0). The new ones wait, unseen,
// until their text is rasterized: a new episode on every step emptied the block.
#define EP_WORDS_MS 200.0f
static void drawEpSpotlight(float a, Uint32 now) {
  static struct { int season, ep; float a; int waited; } w[3];
  static int n, ofIdx = -1;
  static Uint32 last;
  const CatEp *ep = cat_episode(idx, epAbsolute(epSpotColumn()));
  const CatItem *ci = cat_item(idx);
  float x = NV_DETP_X, y = 64.0f, ms = last && now - last < 200u ? (float)(now - last) : 16.0f;
  last = now ? now : 1u;
  if (ms > 33.0f) ms = 33.0f;
  if (spotK <= 0.0f || !ep || !ci || ofIdx != idx) { n = 0; ofIdx = idx; }
  if (spotK <= 0.0f || !ep || !ci) return;
  // The show itself: small logo, or its name. (2.0: the page's own logo stays.)
  if (!onePg()) { const char *lg = logoOf(idx);
    GLuint tl = lg ? tex_get_larg_any(lg, NV_DETW_LOGO_MAXW) : 0;
    float ap = tl ? tex_aspect(lg) : 0.0f;
    if (tl && ap > 0.0f) {
      float h = 76.0f, w = h * ap;
      if (w > 300.0f) { w = 300.0f; h = w / ap; }
      gfx_tex_aspect_current = 0.0f;
      gfx_rect((GfxRect){ x, y + (76.0f - h) * 0.5f, w, h }, tl,
               tex_brand_dark(lg) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a * 0.92f);
    } else if (!lg || tex_failed(lg)) {
      TxtLine l = txt_line_cut(TXT_COND_HEADLINE, titleOf(idx) ? titleOf(idx) : "", 255, 255, 255, 255, 700.0f);
      txt_draw_alpha(l, x, y + (76.0f - l.h) * 0.5f, a * 0.92f);
    } }
  if (!n || w[0].season != ep->season || w[0].ep != ep->episode2) {
    // One nobody saw yet is replaced, not pushed down.
    if (n && w[0].a > 0.0f) { if (n < 3) n++; w[2] = w[1]; w[1] = w[0]; w[0].waited = 0; }
    else if (!n) { n = 1; w[0].waited = 0; }
    w[0].season = ep->season; w[0].ep = ep->episode2; w[0].a = 0.0f;
  }
  { unsigned long before = txt_refused;
    int i, ready;
    if (w[0].a < 1.0f) txt_boost(6);
    if (w[0].a <= 0.0f) drawEpWords(ci, ep, 0.0f);
    ready = txt_refused == before || ++w[0].waited > 12;
    // Alone, it comes in with the whole block.
    if (anim_policy_reduced || (n == 1 && ready)) { w[0].a = 1.0f; n = 1; }
    else if (ready || w[0].a > 0.0f) {
      w[0].a = anim_clamp(w[0].a + ms / EP_WORDS_MS, 0.0f, 1.0f);
      for (i = 1; i < n; i++) w[i].a -= ms / EP_WORDS_MS;
      while (n > 1 && w[n - 1].a <= 0.0f) n--;
    }
    if (a <= 0.005f) return;
    for (i = n - 1; i >= 0; i--) {
      const CatEp *e = i ? episodeOf(w[i].season, w[i].ep) : ep;
      if (e && w[i].a > 0.0f) drawEpWords(ci, e, a * anim_smooth(w[i].a));
    } }
}

static void drawDetail(Uint32 now) {
  if (!is_open) return;
  // LIVE COLOR: the title page rules the color, above the home that may be
  // drawn underneath (the priority resolves the same frame). The key is the
  // SAME art the background asks for at full screen right below.
  { const char *cv = artOf(idx), *lg = logoOf(idx);
    if (cv) live_color_set(cv, LIVE_COLOR_DETAIL);
    if (lg) live_color_set_logo(lg, LIVE_COLOR_DETAIL); }
  float s = smooth(t), a2 = phase2();
  if (glideSettle > 0) glideSettle--;
  pageFrame++;

  if (!detail_covers_screen()) {
    GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, s);   // #0d0d0d, the web's background
    // Immersive: the SAME light that main.c paints after the clear, rising along
    // with the background. Without it, on the frame where the detail starts to
    // cover the screen (the home stops being drawn) the light underneath
    // appeared all at once.
    gfx_ambient(s);
  }
  gfx_no_crop();

  // --- full-bleed backdrop --------------------------------------------------
  // The detail screen is a 1920x1080 image at (0,0) with the vignette on top;
  // there is no card, no frame, no neighboring titles.
  //
  // THE BACKDROP DOES NOT GROW FROM THE CARD. It was the last remnant of the
  // Apple app's flight: the rectangle came out of item.rect and opened up to
  // the screen. The owner described the right behavior — "only the posters go
  // down and keep the background, and the background is the art of the selected
  // movie" — and flying the rectangle is the opposite of that: the art comes in
  // small and grows, instead of already being there.
  //
  // Now the art takes the screen from the first frame and only gains opacity.
  // What moves are the home's rows, which go down (see home_draw, which
  // reads detail_progress).
  // THE BACKGROUND DOES NOT SWAP: it CONTINUES. The home hero already showed
  // this same title's art, so the detail backdrop is born in the exact rect it
  // was in and grows from there to full screen, without flicker and without
  // crossfade — with the full-screen hero the two rects are practically the
  // same and the eye sees no movement at all, only the text rearranging.
  // Before, the art came in from zero gaining opacity over the identical art
  // that was already there, which gave a flash in the middle of the transition.
  GfxRect target; float aEntry;
  // FULL-SCREEN TRAILER: the whole screen is a hole, nothing from the page on top.
  if (pageFull()) {
    GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    // SOUND SWAP (twin playlist reload): the plane is empty for a moment, so
    // the backdrop covers it and then fades off the video as it comes back,
    // instead of a black screen (Roro, 07/12).
    static Uint32 swapEnd;
    static int swapped;
    float aArt = 0.0f;
    Uint32 nowT = SDL_GetTicks();
    if (trailer_swapping()) { aArt = 1.0f; swapped = 1; swapEnd = 0; }
    else if (swapped) {
      if (!swapEnd) swapEnd = nowT;
      aArt = 1.0f - (float)(nowT - swapEnd) / 280.0f;
      if (aArt <= 0.0f) { aArt = 0.0f; swapped = 0; }
    }
    gfx_hole(screen);
    if (aArt > 0.0f) {
      const char *artT = artOf(idx);
      GLuint texT = artT ? tex_get_hero(artT) : 0;
      if (texT) gfx_rect(screen, texT, GFX_DETAIL, 0.0f, 0, 0, 0.0f, 0, 0, 0, aArt);
      else gfx_color(screen, 0.0f, 0.05f, 0.05f, 0.055f, aArt);
    }
    return;
  }
  backdropRect(&target, &aEntry);
  const char *art_img = artOf(idx);
  int artPoster = artDetailEhPoster(idx);
  // Full-screen backdrop: asks for the 1920 cap. With the common cap of 960 the
  // art was decoded at half resolution and enlarged to double on the screen.
  GLuint tex = art_img ? tex_get_hero(art_img) : 0;
  // On scroll, the web does NOT blur the art: it ERASES it. Measured in
  // `.series-detail-shell.detail-scrolled` — the backdrop goes to `opacity: 0.15`
  // and the vignette to 0, both in 0.8s cubic-bezier(.4,0,.2,1).
  //
  // THE VEIL IS FULL SCREEN and was expensive on a GPU already drowning in fill
  // (measured: clr=38.3ms with the CPU idle). But it paints #0d0d0d — which is
  // EXACTLY the color main.c clears the frame with (NV_COR_FUNDO_*). With the
  // screen already covered by the detail, there is no home or other screen
  // underneath: there is the glClear. Painting #0d0d0d over #0d0d0d doesn't
  // change a pixel, and the whole layer goes away.
  //
  // It stays when the screen is NOT covered: there the home is underneath, and
  // the veil is what erases it.
  if (pg > 0.01f && !detail_covers_screen() && !onePg()) {
    GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
    gfx_color(screen, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, pg);
  }
  // 4th parameter = strength of the VIGNETTE, not "focus". It goes to 0 along
  // with the scroll, which is the missing pair: the web erases the art to 15%
  // AND removes the vignette at the same time. The fallback poster uses a
  // contained composition, with no cover crop.
  // Art that was still decoding fades in when it lands instead of popping.
  if (!tex && art_img) app_snap_wait();
  float rv = app_snap_held_whole() && tex ? reveal_settled(&revHero) : reveal_art(&revHero, tex != 0, now);
  if (tex && rv < 1.0f)
    gfx_color(target, 0.0f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, aEntry);
  drawArtDetail(target, tex, art_img, artPoster,
                     tex ? rv * aEntry * (onePg() ? 1.0f : 1.0f - 0.85f * pg) : 1.0f, pg);
  // The show's art comes back at full strength behind the episode spotlight,
  // with Home's ramps: dark under the text on the left and under the cards.
  if (epSpotA > 0.005f && tex && !artPoster && !trailer_is_open() && !onePg()) {
    gfx_tex_aspect_current = tex_aspect(art_img);
    gfx_drift(settings_art_drift());
    gfx_rect(target, tex, GFX_HERO_FULL, 0, 0, 0, 0, 0, 0, 0, epSpotA * aEntry);
    gfx_drift(0);
    gfx_tex_aspect_current = 0.0f;
  }


  // The hero SCROLLS with the document: it neither disappears nor is replaced by
  // a fixed header. That was what made the port's page look like another screen
  // instead of the same screen scrolled.
  // The content RISES into place while appearing, instead of just popping in:
  // it is the counterpart of the home's text, which goes down and fades. Together
  // it reads as one block changing arrangement, which is what the owner asked
  // for.
  { float c = anim_smooth(trailerCopy);
    // Cinema mode: the block goes down 220 px while fading; the small logo enters
    // in the bottom corner. The two springs are the same, so the crossing is
    // clean. With "Trocar arte" (Change art) open, the page text leaves and the
    // art stays: what is being chosen is the background, and it needs the screen
    // (the screen draws the logo).
    float ta = art_swap_visible();
    if (onePg()) {
      copyRest = shown(restK);
      copyLogo = shown(logoK);
      heroWeb(a2 * (1.0f - c) * (1.0f - ta), heroDrop() + c * 220.0f);
    } else
    heroWeb(a2 * (1.0f - c) * (1.0f - ta) * shown(restK), -scrollY + (1.0f - a2) * NV_SCREEN_H * 0.05f + c * 220.0f);
    if (c > 0.005f) logoCinema(c * a2);
    if (ta > 0.005f) art_swap_draw(logoOf(idx)); }


  // How visible the sections are. In the classic page they arrive with the
  // scroll; in 2.0 the first group is there from the start and only leaves for
  // the trailer and for the artwork picker.
  float aSec = pg;
  if (onePg()) aSec = a2 * (1.0f - anim_smooth(trailerCopy)) * (1.0f - art_swap_visible());
  if (onePg() ? aSec <= 0.005f : pg <= 0.01f && scrollY < 1.0f) {
    if (personIsOpen) { pointer_layer(); drawPerson(s); }
    if (episodes_menu_is_open()) pointer_layer();
    return;
  }
  drawEpSpotlight(shown(spotK) * a2, now);
  drawSkeletonEpisodes(aSec);
  drawSkeletonCast(aSec);
  for (int r = 0; r < N_SECTIONS; r++) drawSection(r, aSec, now);
  // ON TOP of everything: the sheet is another screen, not a section of this one.
  // The pointer (#99) reaches the page underneath neither of the two.
  if (personIsOpen) { pointer_layer(); drawPerson(s); }
  // And the watched menu on top of the sheet too: it is the last to open.
  if (episodes_menu_is_open()) pointer_layer();
  episodes_menu_draw();
}

int detail_index(void) { return idx; }
// AGE-RATING LIMIT (restriction.c): a play request for a title above the active
// profile's limit is swallowed here and a banner explains why. Same rating the
// sheet shows: TMDB's for the viewer's country, else the catalog's.
static Uint32 blockUntil;
static int blocked(void) {
  const CatItem *ci = cat_item(idx);
  const char *v = extras_sheet_rating();
  if (!v || !v[0]) v = (ci && ci->age_rating[0]) ? ci->age_rating : NULL;
  if (!restriction_blocks(v)) return 0;
  blockUntil = SDL_GetTicks() + 3500;
  return 1;
}
static int release_(int request) { return request && !blocked(); }

// A TRAILER THE PERSON ASKED FOR (button or Extras card) plays full screen WITH
// SOUND (Roro, 06/12: "it should play the trailer with sound by default").
// DOWN still mutes. Autoplay and poster trailers stay muted. When the muted
// background trailer is already on, it grows and trailer_set_sound swaps to
// the audio playlist at the same second instead of restarting.
static void trailerRequest(const char *u) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  fullBack = 0;
  trailer_player_open(cat_item(idx));
  if (trailer_is_open()) { trailer_open(u, screen, 0, 1); trailer_set_sound(1); }
  else trailer_open(u, screen, 1, 1);
}


void detail_draw(Uint32 now) {
  float k = anim_smooth(fullK);
  drawDetail(now);
  if (is_open && !pageFull()) gfx_hole_fade((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, k);
  if (is_open) trailer_player_draw(k);
  if (is_open && noTrailerUntil && (int)(noTrailerUntil - now) > 0) {
    TxtLine l = txt_line(TXT_BODY, i18n("No trailer found for this title."),
                           245, 245, 245, 255);
    TxtLine m = txt_line_cut(TXT_CAPTION, noTrailerBecause, 190, 193, 200, 255, NV_SCREEN_W - 240.0f);
    float w = (noTrailerBecause[0] && m.w > l.w ? m.w : l.w);
    float h = l.h + (noTrailerBecause[0] ? m.h + 10.0f : 0.0f);
    GfxRect r = { (NV_SCREEN_W - w) * .5f - 36, NV_SCREEN_H - 150 - h, w + 72, h + 36 };
    gfx_color(r, noTrailerBecause[0] ? .12f : .5f, .08f, .08f, .09f, .92f);
    txt_draw_alpha(l, (NV_SCREEN_W - l.w) * .5f, r.y + 18, 1.f);
    if (noTrailerBecause[0]) txt_draw_alpha(m, (NV_SCREEN_W - m.w) * .5f, r.y + 18 + l.h + 10.0f, 1.f);
  }
  if (!is_open || !blockUntil || (int)(blockUntil - now) <= 0) return;
  TxtLine l = txt_line(TXT_BODY, i18n("Blocked by this profile's maximum rating."),
                         245, 245, 245, 255);
  GfxRect r = { (NV_SCREEN_W - l.w) * .5f - 36, NV_SCREEN_H - 170, l.w + 72, l.h + 36 };
  gfx_color(r, .5f, .08f, .08f, .09f, .92f);
  gfx_ring(r, .5f, 2, .9f, .3f, .3f, .9f);
  txt_draw_alpha(l, r.x + 36, r.y + 18, 1.f);
}

int detail_asked_play(void) { int v = pedPlay; pedPlay = 0; return release_(v); }
// Playback request coming from OUTSIDE the screen (OK on the "Continuar
// assistindo" card, issue #93): the next frame falls into the same branch of
// detail_asked_play in app.c, with the page already open underneath.
void detail_request_play(void) { pedPlay = 1; }
void detail_request_of_start(void) { pedOfStart = 1; }
int detail_asked_open(void) { int v = pedOpen; pedOpen = -1; return v; }
int detail_asked_watched(void) { int v = pedWatched; pedWatched = 0; return v; }
int detail_asked_mark(void)     { int v = pedMark;     pedMark = 0;     return v; }
int detail_asked_sources(void)     { int v = pedSources;     pedSources = 0;     return release_(v); }
// "Reproduzir desde o inicio" (Play from the beginning) still falls into the
// same path as the primary: the router only knows how to open the player at
// the saved point. Consuming the request here keeps it from hanging around.
int detail_asked_of_start(void)  { int v = pedOfStart;   pedOfStart = 0;   return release_(v); }
