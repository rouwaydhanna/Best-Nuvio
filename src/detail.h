// Title detail screen.
//
// The transition is the point: on Apple TV the card does NOT go away to make
// room for a new screen — it grows until it becomes the detail's hero, and the
// rest comes in afterwards. That is why detail_open receives the card's real
// origin rectangle on screen, and not just the title: it is that rect that
// gives the movement continuity.
#ifndef NV_DETAIL_H
#define NV_DETAIL_H
#include <SDL2/SDL.h>
#include "home.h"

void detail_open(const HomeItem *item);
int  detail_is_open(void);
// Titles opened from a title page keep a trail, and Back walks it.
int  detail_return_from_see_all(void);   // 1 when a title page came back
void detail_replace_next(void);          // the next open is the same title
void detail_forget_trail(void);
void detail_close_now(void);              // no fade, no page before it
const char *detail_imdb(void);           // "" when closed or closing
// 0..1 of how much the detail has taken the screen; the home uses it to lower the rows.
float detail_progress(void);        // 1 while the screen exists, including while leaving
// 1 when the card already covers the whole screen and drawing the home
// underneath is wasted work. Measured: the home costs the full-screen hero
// plus ~20 cards, and without this cut the detail page ran at 20fps.
int  detail_covers_screen(void);
// 1 when the card has already stopped in place and is not stretched: in that
// state the home behind only shows through the frame.
int  detail_settled(void);

// Which catalog title is on stage, and the requests the screen does not
// resolve by itself: play and add to the list. The detail does not call the
// player or the library directly — the one that knows the other screens is the
// router.
int  detail_index(void);
// Season and episode in focus (1 = there is an episode; 0 = title without episodes).
int  detail_ep_focus(int *season, int *episode2);
// What the season's line counts, for the walks (tools/walk): "1/8+6".
const char *detail_season_line(void);
int  detail_asked_play(void);   // consome o pedido
void detail_request_play(void);   // arms the request (OK on the resume card)

// Index of the title the screen asked to OPEN in place of the current one, or
// -1. Consumes the request. It is born in two places: a credit in an actor's
// filmography and an item of the "Mais como este" tab — both bring an IMDb id,
// and the one that knows how to translate that into an index is the catalog.
// The one that SWAPS titles is the router in app.c, not this screen: reopening
// itself in the middle of its own drawing is the kind of thing that breaks
// silently.
int  detail_asked_open(void);

// The eye button: mark the title as WATCHED. It is not the same as
// detail_asked_mark, which is "add to the list" — the eye fell into the same
// `else` as the sources button and never marked anything.
int  detail_asked_watched(void);
int  detail_asked_mark(void);       // botao "+"
int  detail_asked_sources(void);       // OK held down, or the "..." button
// Secondary "Reproduzir desde o inicio" button, which only exists when there is
// progress. For now it also sets `detail_asked_play`, because the router
// does not yet know how to open the player ignoring the saved point.
int  detail_asked_of_start(void);
// Same as the "Watch from the beginning" button (home poster menu).
void detail_request_of_start(void);
// --- Title page (below the fold) --------------------------------------------
// EVERYTHING from here down was measured on the LOGGED-IN web app, at
// 1920x1080, on the series "Silo" (getBoundingClientRect / getComputedStyle),
// on 2026-08-31. The numbers do not come from the CSS: the stylesheet declares
// `clamp(440px, 29vw, 540px)` for the episode card and what the screen draws
// is 640 — reading the stylesheet is off by 100px.
//
// They live here and not in layout.h because layout.h is being touched by other
// agents in this same session.
//
// The model is the web's: ONE scrollable document 2144px tall, of which the
// screen shows 1080. The hero takes 0..1080 and SCROLLS along — there is no
// fixed header, no centered logo at the top (that was from the Apple TV app).
// The sections sit at ABSOLUTE document coordinates, and scrolling is just
// subtracting scrollY.
#define NV_DETP_X             96.0f   // row gutter (--tv-safe-gutter-wide)
// End of the scrollable document. It is NOT where the cast ends (2024): it is
// the web's scrollable height, because below the cast it still mounts the
// comments and studios sections, which this port does not have.
//
// The number comes from the measurement, not the arithmetic: with the cast
// focused the web stops at scrollTop 1393, and for the group's top (1749) to
// land at 33% of the screen (356) the document needs at least 1393 + 1080 =
// 2473. With the 2144 from the "cast + padding" arithmetic the scroll hit the
// ceiling at 1064 and the cast row stayed at y=693 instead of y=364 — half a
// screen out of place, and that is how it showed up on the first capture from
// the device.
#define NV_DETP_END         2473.0f
// The web's scroll rule, found in the source and checked with four
// measurements: the top of the focused GROUP goes to 33% of the usable height
// (40% on the tabs). Constants DETAIL_ROW_FOCUS_TARGET /
// DETAIL_TAB_FOCUS_TARGET of metaDetailsScreen.js.
// Checked: seasons -> scrollTop 724, episodes -> 838, tabs -> 1248,
// cast -> 1393. All four match to the pixel.
#define NV_DETP_TARGET_ROW  0.33f
#define NV_DETP_TARGET_TABS     0.40f
// Gap between items of a meta row. The flex declares 24 and what is measured
// is 38 (edge to edge) in the SIX occurrences: genre->dot, dot->year,
// year->IMDb, badge->duration, duration->country, country->language. You
// measure, you don't read.
#define NV_DETP_SEP           38.0f

// Top of each focusable GROUP, in document coordinates.
#define NV_DETP_G_TEMP      1080.0f
#define NV_DETP_G_EP        1194.0f
#define NV_DETP_G_TABS      1680.0f
#define NV_DETP_G_CAST    1749.0f

// Season tabs: 269x80 at x=96, step 321 (gap 52), radius 40, font 32/500.
// The width comes from the text + padding, and is not a constant: "Especiais"
// measures 219.
#define NV_DETP_TEMP_Y      1160.0f
#define NV_DETP_TEMP_H        83.0f   // MEASURED on the reference (was 80)
#define NV_DETP_TEMP_PADX     40.0f
#define NV_DETP_TEMP_GAP      52.0f
// From the base of the season summary ("12 episódios · 5 assistidos") to the
// TOP of the pills. The slack lives in the slot of the "Temporadas" header
// that was removed: the group starts at NV_DETP_G_TEMP (1080) and the pill only
// at 1160, so there are 80 px free and a 23 line fits with 20 above and 22
// below. Less than this and the line sticks to the pill and reads as part of
// it.
#define NV_DETP_TEMP_SUMMARY_DY 22.0f

// Episode: card 640x422 at x=96, step 726, radius 32. The structural
// difference from the previous port (which was from the Apple TV app) is that
// the TEXT STAYS INSIDE the thumbnail, over a vertical gradient, and not below
// it.
#define NV_DETP_EP_Y        1286.0f
// THE CARD'S MEASUREMENTS WERE REDONE ON THE DEVICE (TCL, 1920x1080, series
// "Furious", 2026-09-01), because the web's were wrong on nearly all of them:
// the step was 726 against the 671 measured (the card ended up with an 86px
// gap instead of 31) and the text block came 30px above its place, stuck to the
// middle of the thumbnail.
//
// Reference read: focused card with a 4px ring at x=94..737 and y=245..662,
// i.e. box 96..735 x 247..660 — 640x414. The next card starts at x=767.
#define NV_DETP_EP_W         640.0f
#define NV_DETP_EP_H         414.0f   // the box IS the thumbnail: the text stays inside
#define NV_DETP_EP_STEP     672.0f   // 767 - 96 = 671, rounded to 640+32
#define NV_DETP_EP_THUMB_H   414.0f
#define NV_DETP_EP_RADIUS       32.0f
#define NV_DETP_EP_PAD        32.0f   // margin of the text inside the thumbnail
#define NV_DETP_EP_TEXT_W   576.0f
// "EPISÓDIO n" badge: box 152x43 at (32,155) inside the card, text ink at
// 147..266 — 19 of slack on the left. Measured on card 1 of "Furious".
#define NV_DETP_EP_BADGE_Y    124.0f
#define NV_DETP_EP_BADGE_H     38.0f
#define NV_DETP_EP_BADGE_PADX  18.0f
// Gap between the number badge and the "not yet aired" badge, when it exists.
// 12 is the same distance that separates the clock from the duration in the
// card's footer (8) plus the half-slack of a badge — below that the two fills
// read as a single piece from 3 meters, and above it the pair detaches from the
// corner.
#define NV_DETP_EP_BADGE_GAP   12.0f
// The three offsets below are the TOP OF THE LINE'S BOX, not the top of the
// ink: the measured ink (title cap height at +221, synopsis at +274, footer at
// +349) sits a few pixels below the top of the box that SDL_ttf returns, and
// the discount is the difference between the ascender and the cap height of
// Inter at each line's body size.
#define NV_DETP_EP_TITLE_Y     174.0f   // titulo separado do selo
#define NV_DETP_EP_SIN_Y     224.0f   // three lines before the footer
#define NV_DETP_EP_LD_SIN     32.0f
#define NV_DETP_EP_META_Y    344.0f   // relogio + duracao + data, tinta em +349
#define NV_DETP_EP_ICON      28.0f
#define NV_DETP_EP_BAR_Y   390.0f   // barra 576x8, raio 999
#define NV_DETP_EP_BAR_H     8.0f
#define NV_DETP_EP_STATUS     48.0f   // dashed circle of "not watched"
// Focus ring. The web uses 2px on the episode thumbnail and 4px on the hero's
// buttons; here it is 4 on both, because the stylesheet declares CSS pixels
// and this page's screen runs with a scale factor of ~1.6 over the `clamp`s —
// i.e. the episode's 2px ring comes out near 3 real px, and 4 is the integer
// value that comes closest without vanishing on the TV.
#define NV_DETP_RING           4.0f

// Tabs "Criador e elenco | Avaliacoes | Mais como este | Trailer": font 32/500,
// selected white, the others #808080; the "|" divider is 32/700 #808080, with
// 20 of slack on each side.
#define NV_DETP_TAB_Y       1758.0f
#define NV_DETP_TAB_H         51.0f
#define NV_DETP_TAB_SEP       20.0f

// Cast: card 220 wide, step 270; avatar 140x140 ALIGNED LEFT in the card (not
// centered); name 26/500 rgb(179,179,179) and role 21/400 rgb(128,128,128)
// below.
#define NV_DETP_EL_Y        1817.0f
#define NV_DETP_EL_W         220.0f
#define NV_DETP_EL_STEP     270.0f
#define NV_DETP_EL_AVATAR    140.0f
#define NV_DETP_EL_NAME_DY    10.0f   // base of the avatar -> top of the name
#define NV_DETP_EL_ROLE_DY   43.0f   // top of the name -> top of the role
// Height of a text line of the cast card (name or role), and the MEASURED gap
// between the base of the cast and the top of the Trakt wordmark in the
// reference capture (~105 px at 1920). They exist so the stacking of the
// comments section on the SERIES doesn't have to guess where the cast ends —
// using NV_DETF_EL_ALT, which is the height of the MOVIE's cast, put the
// section ON TOP of the avatars.
#define NV_DETP_EL_LINE      34.0f
#define NV_DETP_EL_GAP_TRAKT 105.0f

// Badges of the HERO's meta stack, measured in the same session.
#define NV_DETW_IMDB_W       109.0f   // logo 60x60 + folga + nota 20.7/400
#define NV_DETW_IMDB_H        60.0f
#define NV_DETW_BADGE_H        45.0f   // .detail-meta-badge, raio 8, borda 1px
#define NV_DETW_BADGE_PADX     10.0f
// Secondary "Reproduzir desde o inicio" button: 345x96, radius 64, #222
// background, white text; focused it becomes #f5f5f5 with #111 text and the 4px
// ring.
#define NV_DETW_BTN2_PADX     28.0f   // 34 on the web's measurement; 28 goes with the 72 pill

// --- HERO BLOCK, MEASURED ON THE DEVICE -------------------------------------
//
// Everything with the NV_DETW2_ prefix was measured PIXEL BY PIXEL on
// captures of the reference app running on the TCL at 1920x1080 (adb exec-out
// screencap), on a SERIES ("Lioness") and a MOVIE ("Ma"), on 2026-09-01. The
// two captures were read by a PNG decoder of our own, not by eye.
//
// WHY A SECOND SET, and not fixing NV_DETW_*: those came from the WEB app
// (getBoundingClientRect over .series-detail-shell). The web and the TV are two
// different applications and diverge on almost everything here — the column
// starts at 96 and not 72, the primary button measures 94 tall and not 96, the
// focus is SCALE and not a ring, and the IMDb badge is 60x30 and not 109x60.
// Where the two disagree the device rules, which is what is seen. The
// NV_DETW_* stay alive because other parts of the screen still use them.
//
// They live in detail.h and not in layout.h because layout.h is being touched
// by other agents in this same session.
#define NV_DETW2_X            96.0f   // content column (was 72, from the web)
// Base of the stack: the bottom edge of the rating badge falls at 1047/1048 in
// BOTH captures, with synopses of different sizes. It is the same value
// NV_DETW_BASE already had, and it is what anchors the whole stack.
#define NV_DETW2_BASE       1048.0f

// ACTIONS ROW. Pill at rest 321x94 (x=96..417, y=512..606 on the series),
// circles of 96 with a 24 gap between neighbors (centers at 488.5 and 608.5,
// step 120). The pill's width comes from the label: 54 + 28 + 21 + text + 54 =
// 319 for "Assistir T1:E1", against the 321 measured.
//
// REDUCED ON 19/09/2026, owner's request looking at the TV: "buttons too big
// next to the rest of the UI". The web's measurement (94/96) was made for a
// page where the button is the only big element; here it sits 40 px from a
// 22 px line and a 25 synopsis, and it weighed almost four times the text
// beside it. 72 is the height the home hero already uses for "Ver titulo" (68 +
// 4 of breathing room for the 25 px label), so both screens now have the same
// button. Padding, icon and gap go down in the same proportion (~0.75); the
// label stays at 25, which is this interface's reading floor. The focus stays
// by SCALE, with the same measured factors: 72 becomes 83 focused.
#define NV_DETW2_BTN_H        72.0f
#define NV_DETW2_BTN_PADX     38.0f
#define NV_DETW2_BTN_ICON_W  22.0f   // 22x24 triangle, vertically centered
#define NV_DETW2_BTN_ICON_H  24.0f
#define NV_DETW2_BTN_GAPI     16.0f   // end of the triangle -> ink of the label
#define NV_DETW2_CIRC         72.0f
#define NV_DETW2_BTN_GAP      18.0f
// Glyph inside the circular button: 32 in a 96 circle at rest and 36 in a 110
// focused one — 0.333 of the diameter in both. It was 0.45, which came from a
// loose capture by the owner and fattened the "+" until it almost touched the
// edge.
#define NV_DETW2_CIRC_GLYPH    0.333f
// FOCUS: the device draws NO ring. The focused item GROWS, with the center
// staying put, and the dark circular button still changes color (#222 ->
// #f5f5f5, white glyph -> #111). The white pill stays white in both states:
// it is the size that says focus.
//
// The two factors are measured and are NOT equal, which is surprising but
// repeats: the pill goes from 321x94 to 357.6x107.8 (1.114 in x, 1.147 in y)
// and the circle from 96 to 110 (1.146 on both axes). Writing a single factor
// would make the pill grow 10px more than the reference; both stay, as
// measured.
#define NV_DETW2_FOCUS_SX       1.114f
#define NV_DETW2_FOCUS_SY       1.147f

// TEXT STACK. The two captures give the same absolute coordinates for what is
// BELOW the synopsis (IMDb badge at y=938, rating badge at y=999) and the
// synopsis grows UPWARD — 5 lines on the series, 4 on the movie, and the LAST
// line lands on the same y in both. That is why the stack is built from the
// bottom up, and not from the logo down.
#define NV_DETW2_LD_SIN       40.0f   // step between synopsis lines (measured)
#define NV_DETW2_SIN_LINES       5   // the maximum seen in the reference
#define NV_DETW2_TEXT_W    1040.0f   // synopsis and support line (96..1136)
// Distance between BOX TOPS of neighboring lines, already discounting the
// font metric: between the ink, the reference gives 62 from the top of the "R"
// of "Roteirista" to the top of the "C" of the synopsis, and both lines use the
// same body size.
#define NV_DETW2_GAP_SUP      62.0f
// End of the synopsis box -> top of the IMDb badge. The ink of the last line
// ends at 890 and the badge starts at 938; the rest is the font's descent.
#define NV_DETW2_GAP_SIN      33.0f
// Base of the pill at rest (606) -> top of the support line's box. The ink of
// the "R" starts at 649, and the box starts ~6 above it at body size 26.
#define NV_DETW2_GAP_ACTIONS    37.0f

// META LINE 1: genres, date and the IMDb badge, all in rgb(179,179,179).
// The badge height comes from the single table in badges.h (28 px).
#define NV_DETW2_M1_H         30.0f
#define NV_DETW2_META_GAP     31.0f   // 999 - 968
// Separator dot. There are TWO different dots and the difference is only the
// color: between genres it is rgb(179,179,179) with 11 of slack on each side,
// and between GROUPS (genres | date | rating) it is rgb(128,128,128) with 30.
// Both measure 6x7.
#define NV_DETW2_POINT_D       6.0f
#define NV_DETW2_SEP          30.0f
#define NV_DETW2_BULLET_SEP   11.0f

// META LINE 2: an OUTLINE badge with rating and status together, then
// duration (movies only) and country. Box 49 tall at y=999, radius 8, 2px
// border rgb(107,107,107) — a true outline, with no painted fill.
#define NV_DETW2_BADGE_H       49.0f
#define NV_DETW2_BADGE_R        8.0f
#define NV_DETW2_BADGE_PADX    16.0f
#define NV_DETW2_BADGE_BORDER    2.0f
// Inner divider: a 2x24 bar in the same color as the border, with 18 of slack
// on each side. It is what separates "TV-MA" from "RENOVADA" inside the same
// badge.
#define NV_DETW2_DIV_W         2.0f
#define NV_DETW2_DIV_H        24.0f
#define NV_DETW2_DIV_PAD      18.0f

// --- MOVIE-type title page, below the fold ----------------------------------
//
// Movies do NOT reuse the series' absolute coordinates. Those were measured on
// a series page (seasons + episodes) and, on a movie, left a 600px hole. Here
// the sections STACK: each one knows its own height and the next starts where
// the previous ended.
//
// ORIGIN OF THESE MEASUREMENTS, worth writing down because there are TWO
// sources:
//
// SIZES (card, avatar, typography) — from the WEB app, measured with
// getBoundingClientRect at 1920x1080. It is the TV reference, made to be seen
// from afar, and that is why it rules here.
//
// STRUCTURE (stacked sections, each with its own header) — from the NATIVE MAC
// APP, /Applications/Nuvio.app, com.nuvio.media.desktop 1.1.22, built in
// Compose Multiplatform. The reference captures came from there, and the
// classes confirm the design: DetailCastSectionKt, DetailTrailersSectionKt,
// DetailAdditionalInfoSectionKt, DetailProductionSectionKt. The WEB app does
// not have this — there it is a row of tabs that swaps the content in place.
//
// The sizes of that app were NOT copied: it is a desktop app (breakpoints
// 600/840/1200dp) and at the largest of them the cast avatar measures 100dp
// against the TV's 140. Only the internal proportion of the details table came
// from there, since there was no other source — see the note at NV_DETF_DET_*.
//
// THE FOUR GAPS BELOW are still proportions taken from the captures, not
// measured: the Mac parametrizes the spacing per call
// (DetailSectionContainer(horizontalPadding, contentMaxWidth, bottomPadding)),
// so there is no single constant to read in the bytecode.
#define NV_DETF_HERO_END     1080.0f   // the hero takes 0..1080, same as the series
#define NV_DETF_CAB_H          46.0f   // header line (TXT_HEADLINE, 38)
#define NV_DETF_CAB_GAP        20.0f   // cabecalho -> conteudo
#define NV_DETF_SEC_GAP        64.0f   // end of a section -> header of the next
#define NV_DETF_PAD_END       130.0f   // padding-bottom do scroller (clamp(116,12vh,168))

// CAST. Card 220x193, step 270, avatar 140 aligned LEFT in the card.
// Measured on the web (.movie-cast-card / .movie-cast-track).
#define NV_DETF_EL_ALT        193.0f
#define NV_DETF_EL_MAX           18    // .slice(0, 18) do web
// HOW MANY FIT IN THE ROW, measured on the capture tests/detail_sections_shot.sh
// (/tmp/nuvio-detsec-10-filme-chamada.png): the row starts at the gutter
// NV_DETP_X=96, the step is NV_DETP_EL_STEP=270 and the card measures
// NV_DETP_EL_W=220, so avatar `c` ends at 96+270c+220. SIX whole ones fit
// within the 1920 (c=5 ends at 1666) and the seventh starts at 1716 and would
// end at 1936: it shows cut off by the edge. The capture confirms: six faces
// and the slice of the seventh.
//
// That is why this cap of 18 is NOT what decides what the owner sees: it is
// THREE screens of horizontal scroll. What limits it today is the data —
// CAT_CAST_MAX (12, catalog.h), and before it Cinemeta itself, which sends
// 3-5 names in `cast` and only grows to 12 when the TMDB integration is on
// (issue #94).
//
// THE IMAGE COST IS ALREADY CONTAINED and does not depend on this number: the
// column loop of drawSection clips in x (`if (x > NV_SCREEN_W || x + w < -w)
// continue;`) BEFORE calling drawCast, and the photo's tex_get_larg
// lives inside drawCast. A face off screen does not ask for a texture;
// the photo comes in when the column comes in. Raising the cap does not
// download more photos at once.

// TRAILERS. Card 520 wide, thumbnail 520x292 radius 24, step 582.
// The play badge is a 96 circle at rgba(0,0,0,.48) with a 44 triangle.
#define NV_DETF_TR_W          520.0f
#define NV_DETF_TR_STEP      582.0f
#define NV_DETF_TR_VIDEO_H    292.0f
#define NV_DETF_TR_RADIUS        24.0f
#define NV_DETF_TR_NAME_DY    302.0f   // topo do card -> nome (28/500 branco)
#define NV_DETF_TR_KIND_DY    344.6f   // topo do card -> subrotulo (24/400 cinza)
#define NV_DETF_TR_ALT        377.0f
#define NV_DETF_TR_PLAY_D      96.0f

// MOVIE DETAILS. Two-column table with a divider per row.
//
// THE STRUCTURE IS REAL, and was checked: the native Mac app (/Applications/
// Nuvio.app, com.nuvio.media.desktop 1.1.22, Compose Multiplatform) has the
// classes DetailCastSectionKt, DetailTrailersSectionKt and
// DetailAdditionalInfoSectionKt — that is, STACKED sections with their own
// header, and not the row of tabs of NuvioWeb-0.3.38-beta. The reference
// captures came from that app.
//
// THE SIZES ARE NOT COPIED FROM IT, and that is a decision. That is a desktop
// app, with breakpoints at 600/840/1200dp; at the largest of them the cast
// avatar measures 100dp, against the 140 measured in the TV web app. Copying
// the Mac's dp would shrink the screen for someone watching from afar. What is
// taken is the internal PROPORTION, which had no source before:
//
//   Mac DetailInfoRow: label column 176dp in a 720dp content = 24.4%
//
// The width comes from the TV measurement (the hero's text block, 1040), and
// the value column starts at the same 24.4% of it. The row step of 68 matches
// the Mac's arithmetic rescaled to this screen's body size of 25 (25*1.4 +
// 2*15.6 = 66).
//
// The key aligns left at NV_DETP_X; the value starts at a FIXED column, and
// not after the key's text — otherwise the second column goes jagged from row
// to row.
#define NV_DETF_DET_LINE      68.0f   // vertical step of a row
#define NV_DETF_DET_W        1040.0f   // width of the table and of the divider
#define NV_DETF_DET_KEY_W   254.0f   // 24.4% of NV_DETF_DET_W (Mac proportion)
#define NV_DETF_DET_MAXL          6    // Status, Lancamento, Duracao, Classif., Pais

void detail_event(const SDL_Event *e);
void detail_update(float dt, Uint32 now);
void detail_draw(Uint32 now);   // draw it AFTER the home: it covers

// The picture behind the open page when it is of this title, else NULL.
const char *detail_art(const char *imdb);
// The word "Source" of the open page, as it was drawn last. Zero before that.
GfxRect detail_sources_rect(void);
#endif
