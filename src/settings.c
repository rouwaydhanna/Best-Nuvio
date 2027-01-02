// Ajustes (Settings): a vertical list in sections, label on the left and value on the right.
//
// The rule that organises the whole screen: there are THREE kinds of row and they
// MUST look different. A choice row opens a list on OK; a
// NUMERIC row adds a fill bar under the value, because "28%" without a bar does not say where it sits in the
// range; a read-only row gets a dimmed highlight, without arrows. With the same
// drawing on all three, the user presses left and right on the app version
// expecting something to happen — that is why the distinction became a requirement.
//
// The keys and groupings follow the Layout screen of the web app
// (js/ui/screens/settings/settingsScreen.js), including the Portuguese labels
// read from the running screen.
#include "queue.h"
#include "settings.h"
#include "backup.h"
#include "devmode.h"
#include "film_out.h"
#include "app.h"
#include "screensaver.h"
#include "restriction.h"
#include "data.h"
#include "stalker.h"
#include "xtream.h"
#include "keyboard.h"
#include "discovery.h"
#include "extras.h"
#include "rows.h"
#include "lists.h"
#include "lang.h"
#include "langs.h"
#include "addons.h"
#include "plugins.h"
#include "seekr.h"
#include "phone_card.h"
#include "live_add.h"
#include "live_guide.h"
#include "truehd_card.h"
#include "dolby_card.h"
#include "nord.h"
#include "nord_card.h"
#include "trusted.h"
#include "net.h"
#include "qr_tex.h"
#include "field.h"
#include <ctype.h>
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "home.h"
#include "catalog.h"
#include "anim.h"
#include "layout.h"
#include "session.h"
#include "sync.h"
#include "profiles.h"
#include "trakt_auth.h"
#include "trakt.h"
#include "trakt_watched.h"
#include "simkl_auth.h"
#include "simkl.h"
#include "update.h"
#include "notices.h"
#include "js.h"
#include "hero_art.h"
#include "cloud.h"
#include "player.h"
#include "recommend.h"
#include "reveal.h"
#include "tracks.h"
#include "art_fallback.h"
#include "live_color.h"
#include "eyes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// App version: comes from the build (-DNV_VERSION, which tools/env.sh reads from
// appinfo.json). It used to be a literal here and stayed stuck at 1.0.44 for nine
// releases — the Ajustes screen lied about the version. "dev" only appears in a
// manual build, without env.sh.
#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif
#define AJ_VERSION       NV_VERSION

// TEXT OVER THE ACCENT COLOUR: dark over a light accent, white over the others.
// The measure lives in settings_accent_ink, which every module uses.
#define AJ_TEXT_DARK  (inkFocus())
#define AJ_TEXT_DARK2 (inkFocus() > 128 ? 232 : 50)   // valor, um degrau abaixo
static int inkFocus(void) { return settings_accent_ink(NULL, NULL, NULL) > 0.5f ? 255 : 20; }
static int focusDark(void) { return inkFocus() < 128; }   // is the focus surface light?
#define AJ_LINE_H       88.0f
#define AJ_LINE_GAP      8.0f
// Category header at the top of the list: title + subtitle, the web's
// `settings-content-header`. 38 for the headline + 12 + 22 for the caption, and the
// breathing room up to the first row.
#define AJ_SEC_HEADER    112.0f
// BLOCK label in the middle of the category (ROT in SCREEN), with no focus.
#define AJ_SUB_HEADER     50.0f
// Not a constant: it follows the rail, like all the rest of the content. With the
// bar collapsed the list also starts at 104 — leaving 248 hard-coded here made
// the Ajustes screen the only one misaligned with the others.
// Horizontal tabs inside a wide panel, as in Enhanced. Scrolling
// guarantees the last ones remain reachable on the remote, even with
// long names in another language.
#define AJ_IDX_X        settings_content_x()
#define AJ_IDX_H         72.0f
#define AJ_IDX_ICON     32.0f    // side of the icon inside the category row
// 1.6 LAYOUT (measured on Roro's TV recording of Better Nuvio 1.6.18): a frosted
// glass column on the left with a large "Settings" title and the categories one
// under the other, the options in a glass card in the middle and the help text in
// a plain column on the right, all over the blurred art of the title the home had
// in focus.
#define AJ_SIDE_X        56.0f
#define AJ_SIDE_Y       150.0f
#define AJ_SIDE_W       430.0f
#define AJ_SIDE_H       890.0f
#define AJ_SIDE_LINE    72.0f
#define AJ_LIST_X      640.0f
#define AJ_INFO_X      1480.0f
#define AJ_LIST_W       780.0f
#define AJ_PAD           34.0f    // row border to the text
#define AJ_TOP          176.0f   // top of the list; includes the section header
#define AJ_BASE         1010.0f
#define AJ_THEME_H        260.0f
// Row radius as a fraction of the shorter side (the shader's SDF is normalised):
// 12px over 88 of height.
#define AJ_RADIUS           0.14f

// Enum order = order in the key file and in the tables. Adding in the MIDDLE
// is safe: the file is per key, not positional (see settings_dir). It is NOT the
// order of the SCREEN: where each option appears is decided in SCREEN[], and the
// group comments below are those of the version in which the enum was the screen.
typedef enum {
  // Reproducao
  AJ_QUALITY, AJ_SUB_LANGUAGE, AJ_AUD_LANGUAGE,
  AJ_PAUSE_OVERLAY, AJ_SOURCE_MANUAL, AJ_SOURCE_AUTO, AJ_SOURCE_REFILL,
  // Home layout
  AJ_LANDSCAPE, AJ_HERO_FULL, AJ_HERO_BG, AJ_HERO_ART_DIF, AJ_HERO_TRAILER,
  // Home rows
  AJ_ROW_LIMIT, AJ_ROW_ORDER,
  // Home content
  AJ_RAIL, AJ_RAIL_MODERN, AJ_RAIL_BLUR, AJ_HERO,
  AJ_DISCOVER, AJ_LABELS, AJ_SUFFIX_KIND,
  AJ_HIDE_NLANC, AJ_RATINGS_HOME,
  // Continuar assistindo
  AJ_CW_ON, AJ_CW_OK, AJ_CW_SOURCE, AJ_CW_STYLE, AJ_CW_THUMB,
  AJ_CW_NOT_SHOWN, AJ_CW_ORDER,
  // Pagina de detalhe
  AJ_DET_BLUR_NOT_WATCHED, AJ_DET_DATA_FULL,
  AJ_DET_VEIL, AJ_DET_TRAILER_AUTO, AJ_TRAILER_WHICH, AJ_TRAILER_ASPECT,
  AJ_TRAILER_SOURCE,
  // Foco no poster
  AJ_EXPAND, AJ_EXPAND_DELAY, AJ_BORDER_FOCUS,
  // Profundidade
  AJ_PROF,
  // Tamanho do item
  AJ_WIDTH_DP, AJ_RADIUS_DP, AJ_QUALITY_IMG,
  // Interface
  AJ_LANG, AJ_ANIM, AJ_RESOLUTION, AJ_THEME, AJ_COLOR_LOGO, AJ_SOURCE_APP,
  // Conta
  AJ_PROFILE_ACTIVE, AJ_SYNC, AJ_ADDONS, AJ_PLUGINS,
  AJ_STALKER_PORTAL, AJ_STALKER_MAC, AJ_STALKER_CLEAR,
  AJ_XTREAM_SERVER, AJ_XTREAM_USER, AJ_XTREAM_PASSWORD, AJ_XTREAM_CLEAR,
  AJ_SAVED_DEST, AJ_TRAKT, AJ_SIMKL, AJ_QUIT,
  // Sobre
  AJ_VERSION_I, AJ_SEND_LOG, AJ_SEND_AUTO, AJ_TEX_MB,
  // Integracoes — TMDB (tmdb_settings of the account blob, see
  // the web's profileSettingsSyncService.js)
  AJ_TMDB_ON, AJ_TMDB_LANG, AJ_TMDB_ART, AJ_TMDB_BASIC,
  // Integracoes — MDBList (mdblist_settings do blob)
  AJ_MDB_ON, AJ_MDB_TRAKT, AJ_MDB_IMDB, AJ_MDB_TMDB,
  AJ_MDB_LETTER, AJ_MDB_TOMATOES, AJ_MDB_AUDIENCE, AJ_MDB_META,
  AJ_DIAGNOSTICS,
  // SPEED TEST SHORTCUT, right below the diagnostics (owner,
  // 25/09/2026): the same diagnostics screen, opened already on the test — the
  // "Teste de velocidade" button inside it required going through the goal choice
  // just to get there.
  AJ_SPEED,
  // Can this TV send Dolby TrueHD to the soundbar? (truehd_card.c)
  AJ_TRUEHD,
  // Does a player of our own show Dolby Vision on this TV? (dolby_card.c)
  AJ_DOLBY,
  AJ_SUB_FAVORITES,
  AJ_SEEKR_KEY,
  AJ_MENU_DISCOVER,
  // Age-rating limit of the ACTIVE PROFILE. Lives in restriction.c (one file per
  // profile); valor[] only mirrors it for this screen.
  AJ_RATING_MAX,
  // Watch queue of the ACTIVE PROFILE (queue.c): binge mode mirrors queue.c the
  // same way; "clear queue" is an action.
  AJ_BINGE,
  AJ_CLEAR_QUEUE,
  // 1.6: the trailer plays muted inside the expanded focused poster.
  AJ_TRAILER_POSTER,
  // Next episode starts by itself at the end of an episode (on by default).
  AJ_NEXT_AUTO,
  AJ_NEXT_CARD,              // when the next episode is offered (player_rule_card)
  AJ_OWN_PLAYER,             // Dolby Vision and TrueHD films by a player of our own (film_out.h)
  // Screensaver (screensaver.c), local to this TV.
  AJ_PROT_DELAY, AJ_PROT_SOURCE, AJ_PROT_SWAP, AJ_PROT_CLOCK, AJ_PROT_INFO,
  AJ_PROT_SEE,
  // Best resolution / "no sources" badge on Home cards (available.c).
  AJ_AVAILABLE,
  // Which per-episode rating feeds the title page's charts (1.5.67).
  AJ_RATINGS_CHART,
  // The Home spotlight moves to the next title by itself (on by default).
  // Off = it only changes with Left/Right (Roro, 2026-12-07).
  AJ_HERO_ROTATION,
  // 1.6 DESIGN (Roro, 2026-12-09). AJ_STYLE16 is a PRESET: choosing "1.6" or
  // "Classic" writes the rows below it (and the poster shape / Continue watching
  // style); each row stays adjustable on its own afterwards.
  AJ_STYLE16, AJ_SOURCE_TITLES, AJ_FOCUS_GLOW, AJ_FOCUS_DARKENS, AJ_BG_OLED,
  // 1.6.1: right-hand top bar cluster, slim episode cards.
  AJ_BAR_RIGHT, AJ_EP_THIN,
  // Trakt sync (trakt_watched.c): when it last ran, OK runs it now (Roro, 2026-12-09).
  AJ_TK_LAST,
  // What keeps the app, and what was set up in it, on this TV (devmode.h, backup.h).
  AJ_DEVMODE, AJ_SETUP_COPY,
  // 1.6.14: title page below the episodes as tabs (Details gathers the rest).
  AJ_PAGE_TABS,
  // 1.6.22: subtitles a step dimmer on HDR / Dolby Vision video (Nuvio-KE 1.1),
  // off by default (Roro, 2026-12-10: "maybe if it's a setting").
  AJ_SUB_HDR,
  // 1.6.24 (NuvioTV 1.1.0, Roro's picks 2026-12-11): player controls a step
  // dimmer on HDR / Dolby Vision video, on by default.
  AJ_CTRL_HDR,
  // 1.7 (Nuvio Arc, Nuvio KE and Vesper, 2026-12-21), all on by default:
  // backdrops that drift slowly, the Ready line beside Play, watched posters
  // dimmed, and poster badges that only take colour on the focused card.
  AJ_ART_DRIFT, AJ_READY_LINE, AJ_WATCHED_DIM, AJ_QUIET_BADGES,
  // 2.26 (Nuviofy): the big picture comes from the side that was pressed (art_stack.h).
  AJ_ART_SLIDE,
  // Focused episode written big above the episode row (Nuvio KE).
  AJ_EP_SPOTLIGHT,
  // 1.8: subtitles come on for the seconds you go back over (tracks.c).
  AJ_SUB_CATCH,
  // 2.14: subtitles that come in all caps, shown in normal letters (sub_case.c).
  AJ_SUB_CAPS,
  // Who the app talks to (trusted.h): the check itself, and the servers that failed it.
  AJ_SERVERS, AJ_SERVERS_BAD,
  // NordVPN (nord.h): the login with its test, and everything through it.
  AJ_NORD, AJ_NORD_ALL,
  // 2.0 (Roro, 2026-12-22). AJ_STYLE20 is the visible "Interface style" and the
  // preset; AJ_STYLE16 stays as the internal "modern look" flag that both 2.0
  // and 1.6 turn on. The rows after it are what 2.0 is made of, each on its own.
  AJ_STYLE20, AJ_COLOR, AJ_COLOR_FROM, AJ_ONE_ROW, AJ_TONIGHT, AJ_THREE_PLACES,
  AJ_CORNER,
  // 2.0: the Roroflix opening when the app starts (opening.c).
  AJ_OPENING,
  // 2.0.4 (Roro: "the cards are a bit small"): the cards of the one-row pages.
  AJ_CARD_SIZE,
  // Cinema recordings, almost unseeded sources and titles with hardly any source
  // are left out (source_filter.h). On by default (Roro, 2026-12-23).
  AJ_HIDE_BAD,
  // The eyes in daily use (eyes.c).
  AJ_EYES,
  // The player's controls: the film's light and six words (deck.c), or the row of
  // round buttons; and where the light takes its color from (film_light.c).
  AJ_PLAYER_LOOK, AJ_PLAYER_COLOR,
  AJ_SCENE_CAST,             // the pause screen names who is in the scene (scene_cast.c)
  AJ_RECAP,                  // "Where were we?", the card before an episode (recap.c)
  AJ_KNOWN_FROM,             // "Seen in ..." under an actor's name (known_from.c)
  // ONE ROW FOR ONE QUESTION (Roro's settings review, 2026-12-23). Each of these
  // shows, as one choice, options that are saved apart (see mergedRead), so the
  // files and the account keep the keys they always had.
  AJ_M_SIZE,       // AJ_CARD_SIZE, or AJ_WIDTH_DP with more than one row on screen
  AJ_M_CW_SHAPE,   // AJ_CW_STYLE: "Card" and "Wide" draw the same card
  AJ_M_BADGES,     // AJ_AVAILABLE + AJ_QUIET_BADGES
  AJ_M_ON_PLAY,    // AJ_SOURCE_AUTO + AJ_SOURCE_MANUAL
  AJ_M_HDR,        // AJ_SUB_HDR + AJ_CTRL_HDR
  AJ_M_TRAILERS,   // AJ_HERO_TRAILER + AJ_DET_TRAILER_AUTO
  // The subtitle style of the player (player.txt), without a film playing.
  AJ_SUB_STYLE,
  // 3.0: Live TV, a page of its own. The switch is off until somebody turns it on, and
  // while it is off nothing of Live TV runs. The sources are live_store.h's, the card that
  // adds them is live_add.h's; only the three choices live in ajustes.txt.
  AJ_LIVE, AJ_LIVE_SOURCES, AJ_LIVE_ADD, AJ_LIVE_SORT, AJ_LIVE_GUIDE, AJ_LIVE_START, AJ_LIVE_NUMBERS,
  AJ_N
} OptionId;

static const char *V_QUALITY[] = { "Automatic", "4K", "1080p", "720p" };
static const char *V_ON[]      = { "On", "Off" };
// "Fonte automatica" (issue #130). The INDEX is the saved one (fonteAutoLocal) and the
// FONTEAUTO_* of auto_source.h: 0 = the scoring rule, 1 = the first one in the
// addon's list, and only it — Nuvio's "Auto-play first source".
static const char *V_SOURCE_AUTO[] = { "Best source", "First in list" };
// How many OTHER sources the automatic mode tries when the chosen one does not open. The
// index is the number (fonteReporLocal); up to 1.4.3 it was 7, fixed, and each
// attempt is one more file on the person's debrid account.
static const char *V_SOURCE_REFILL[] = { "Off", "1 source", "2 sources", "3 sources" };
// Per-episode ratings on the title page's grid and Quality arc. IMDb first:
// Roro prefers IMDb (2026-12-07). Rotten Tomatoes has no per-episode scores.
static const char *V_RATINGS_CHART[] = { "IMDb", "Trakt" };
// Memory ceiling for images. The index becomes MB in settings_tex_mb; 0 is the
// automatic rule by RAM (tex_cache.c). Chosen per DEVICE: it stays in
// ajustes.txt and never goes to the account — the living-room TV and the bedroom one do not have
// the same RAM. Report #71: the "Memoria usada por imagens" row looked like
// a setting and was not; this one is.
// 400 and 512 only pass the lock on a TV with 3 GB or more (C1/C2/C3); the 2.2
// GB C9 stops at 300, which is the only value above the automatic one measured on a device.
static const char *V_TEX_MB[]    = { "Automatic", "96 MB", "160 MB", "240 MB", "300 MB", "400 MB", "512 MB" };
static const int   TEX_MB_OF[]   = { 0, 96, 160, 240, 300, 400, 512 };
// THREE IMAGE PRESETS. The name says what the person gains, not what the cache
// does: "Alta" (High) is more art pixels and more memory; "Baixa" (Low) is art that arrives
// sooner and fits on a TV with little RAM.
static const char *V_IMGQUAL[]   = { "Low", "Default", "High" };
static const char *V_TRAIL_QUAL[] = { "Maximum", "1080p", "720p", "480p" };
static const char *V_ASPTRAIL[]  = { "Cinema zoom", "Slight zoom", "Ultra zoom", "Original" };
// Trailer source (trailer_source.h). The index is the saved one and the module's
// TRF_*: 0 Automatico, 1 Apple, 2 IMDb, 3 YouTube — do not reorder. YouTube only
// plays on Samsung: on LG it is not offered, and a saved 3 falls back to Automatic.
static const char *V_TRAIL_SOURCE[] = { "Automatic", "Apple TV", "iTunes", "YouTube" };
#ifdef __EMSCRIPTEN__
#define AJ_N_TRAIL_SOURCES 4
#else
#define AJ_N_TRAIL_SOURCES 3
#endif
static const char *V_LANG[]    = { "Portuguese", "English" };
static const char *V_SOURCE_APP[] = { "Inter", "DM Sans", "Open Sans" };
static const char *V_ANIM[]      = { "Full", "Reduced" };
static const char *V_STYLE20[]  = { "2.0", "1.6", "Classic" };
static const char *V_COLOR[]    = { "Off", "Soft", "Rich" };
static const char *V_COLOR_FROM[] = { "The picture", "Accent color" };
static const char *V_CARD_SIZE[] = { "Small", "Medium", "Large" };
// The same three names for AJ_WIDTH_DP, in dp. 126 is the size of the web app.
static const int   WIDTH_DP_OF[] = { 108, 126, 150 };
// The merged rows. Their order is not saved anywhere (see mergedRead).
static const char *V_CW_SHAPE[]  = { "Wide", "Poster" };
static const char *V_BADGES[]    = { "Off", "Quiet", "Always in color" };
static const char *V_ON_PLAY[]   = { "Best source", "First in list", "Ask me" };
static const char *V_HDR[]       = { "Off", "Subtitles", "Controls", "Both" };
static const char *V_TRAILERS[]  = { "Off", "Browsing", "Title pages", "Both" };
static const char *V_STYLE16[]  = { "1.6", "Classic" };
static const char *V_SOURCE_TITLE[] = { "Same as interface", "Condensed" };
// Screensaver. The ORDER is what ajustes.txt saves: append, never insert.
static const char *V_PROT_DELAY[] = { "Off", "1 min", "2 min", "5 min", "10 min", "15 min", "30 min" };
static const int   PROT_MIN_OF[]   = { 0, 1, 2, 5, 10, 15, 30 };
static const char *V_PROT_SOURCE[]  = { "Mix", "Continue Watching", "My list",
                                       "Home rows", "Clock only", "Night clock" };
static const char *V_PROT_SWAP[]  = { "10 s", "20 s", "30 s", "1 min" };
static const int   PROT_SWAP_OF[] = { 10, 20, 30, 60 };
static const char *V_OPENING[]    = { "With sound", "Silent", "Off" };   // OPENING_*
static const char *V_PLAYER_LOOK[]  = { "Film light", "Round buttons" };
static const char *V_PLAYER_COLOR[] = { "The film", "The title's picture", "White" };   // PLAYER_COLOR_*
static const char *V_RECAP[]      = { "Off", "After a week", "After two weeks", "After a month" };   // RECAP_* (recap_rules.h)
// When the next episode card comes up; the second list is what the player gets.
static const char *V_NEXT_CARD[]  = { "At the credits", "1 min before the end", "30 s before the end", "10 s before the end" };
static const int   NEXT_CARD_OF[] = { 0, 60, 30, 10 };
static const char *V_LIVE_START[] = { "Play the last channel", "Wait for OK" };
static const char *V_EYES[]       = { "Everything", "With the menu", "Quiet moments", "Off" };   // EYES_*
static const char *V_PROT_CLOCK[] = { "Time and date", "Time only", "Off" };
// THE ORDER MATTERS: index 0 is the default (see the defaults list, which is
// positional), and the default must be 1080p. On a TV that does NOT grant the
// 4K surface the choice does nothing, and on one that does it quadruples the
// fill — not something to switch on by itself on any device.
static const char *V_RESOLUTION[] = { "1080p", "4K (slower)" };
// `collapseSidebar`: collapsed = the rail disappears and the content starts at 104.
static const char *V_RAIL[]      = { "Collapsed", "Pinned" };
// `continueWatchingCardStyle`, validado em layoutPreferences.js contra
// exatamente estes tres valores.
static const char *V_CW[]        = { "Card", "Wide", "P\xc3\xb4ster" };
// SOURCE of "Continuar assistindo" (Continue watching). Both already exist and are already merged in
// montarContinuar (discovery.c); this only chooses which ones come in.
//   Ambas  = account first, Trakt and Simkl filling in what is missing
//   Conta  = only the Nuvio account progress (sync_progress.c)
//   Trakt  = only Trakt's /sync/playback
//   Simkl  = only Simkl's /sync/playback and "watching" (simkl.c, #110)
// THE INDEX IS WHAT IS SAVED in ajustes.txt ("cwFonteLocal N"), so the
// order is a contract: "Simkl" came in AT THE END so that those who already had 1 or 2 keep
// reading Conta and Trakt. The numbers have names in settings.h (AJ_CWF_*), and
// tests/simkl_cw.sh checks the label per index. "Ambas" keeps the
// old name even though it is now three: it is the label that existing users know, Simkl only
// joins it once linked, and the row's help states the whole rule.
static const char *V_CW_SOURCE[]  = { "Both", "Nuvio account", "Trakt", "Simkl" };
// `continueWatchingSortMode`, normalizado em normalizeContinueWatchingSortMode.
static const char *V_CW_ORDER[]  = { "Default", "Streaming style", "Split upcoming" };
// What a short OK press does on a resume card (issue #93): opens the
// episode straight in the player, or opens the title page as it always did.
// Local, like cwFonteLocal — the official app has no such choice.
static const char *V_CW_OK[]     = { "Resume", "Open the title page" };
// `discoverLocation`, validado contra estes tres.
static const char *V_DISCOVER[] = { "Show in Search", "In the sidebar", "Off" }; // legado oculto
// `homeImdbRatingsVisibility` — normalizeHomeImdbRatingsVisibility only accepts
// SHOW_ALL and HIDE_ALL.
// Hero art source. The value 0 keeps the current behaviour, including the
// episode still when the row is Continuar assistindo. The other values
// ask for the art from that source FOR THE TITLE — the one that came with the item or, for TMDB
// and Trakt, the one fetched by IMDb id (virtual url, art_fallback.h); never a
// generic background. Applies to the highlight, detail and landscape card (hero_art.h).
// The index is saved in heroFundoLocalV2 and follows ARTEHERO_*.
// The old heroFundoLocal is converted when reading ajustes.txt.
static const char *V_HERO_SOURCE[] = {
  "Automatic", "Catalog / Cinemeta", "IMDb / Metahub", "TMDB", "Trakt",
  "Apple TV", "Anime (Kitsu / AniList)"
};
// WHERE THE "+" WRITES BESIDES THE LOCAL LIST.
//
// The local list (saved.c) is ALWAYS written, with both values, and that is not
// an oversight: before it the "+" saved nothing to disk, so anyone without
// Trakt linked lost everything on the first discovery cycle. See the opening note
// of saved.h. What this choice decides is whether the "+" ALSO publishes
// to the Trakt watchlist.
//
// Default "Watchlist do Trakt" = the behaviour the app already had. Changing the
// default to the local list would make the "+" of Trakt users stop publishing there
// after an update, with nobody having asked for it.
//
// "Plan to Watch do Simkl" (#110) came in AT THE END for the same reason as
// V_CW_SOURCE: the index is the saved one ("salvosDestino N"), and 1 has to
// stay Trakt. With it the "+" publishes to Plan to Watch, and Plan to Watch
// starts to come into Salvos (discovery.c). Names in settings.h (AJ_SALVOS_*).
static const char *V_SAVED[]    = { "Nuvio list", "Trakt watchlist",
                                     "Simkl Plan to Watch" };
// `tmdb_language` in the account blob stores only the BASE language ("pt", "en") —
// normalizeTmdbLanguageForAndroid cuts the region. The list here is short on
// purpose: the web's is generated from the whole AVAILABLE_LANGUAGES, and cycling through
// 40 languages with a control arrow is worse than covering those that make sense on
// this TV. "Da interface" preserves the previous behaviour: pt-BR when the
// interface is in Portuguese, en-US in English.
static const char *V_TMDB_LANG[] = {
  "Interface language", "Portuguese (Brazil)", "English", "Español", "Français",
  "Deutsch", "Italian", "Portuguese (Portugal)", "日本語", "한국어", "中文"
};
// Filled in labelsOfLang(), at startup: the names come from langs.c
// instead of being a second hand-written list here. LANG_MAX_OPC is slack: if
// langs.c grows, the excess simply does not appear — better than reading
// outside the array.
// 32: langs.c's list has 30 entries (2 actions + 28 languages). The previous
// value was 24 and silently TRUNCATED — the languages at the end of the list existed
// in langs.c and did not show on screen.
#define LANG_MAX_OPC 32
// THEME: the twelve fixed themes change only the accent colour. The local
// immersive option also follows the art in scene on the background and ambient light.
//
// The web app has twelve themes and each one changes eleven CSS variables, the
// background included. Of the fixed themes ONE comes in: `--focus-color`, the ring that marks where
// focus is. The reason is measured: the greys
// of this interface were calibrated one by one against the #0D0D0D background (see
// NV_COR_FUNDO in layout.h, and the 1.0:1 contrast defect it describes).
// Swapping the background for a fixed theme would invalidate that whole calibration. The immersive
// mode uses a dark base derived from the art that preserves contrast.
//
// The values are the `--focus-color` of the web app's themeColors.js, copied,
// not chosen — and so the TV shows the same colour the person saw there.
static const struct { float r, g, b; } THEME_ACCENT[] = {
  { 1.000f, 1.000f, 1.000f },   // WHITE        #ffffff
  { 1.000f, 0.322f, 0.322f },   // CRIMSON      #ff5252
  { 0.259f, 0.647f, 0.961f },   // OCEAN        #42a5f5
  { 0.671f, 0.278f, 0.737f },   // VIOLET       #ab47bc
  { 0.400f, 0.733f, 0.416f },   // EMERALD      #66bb6a
  { 1.000f, 0.655f, 0.149f },   // AMBER        #ffa726
  { 0.925f, 0.251f, 0.478f },   // ROSE         #ec407a
  { 1.000f, 0.831f, 0.361f },   // GOLD         #ffd45c
  { 0.482f, 0.941f, 0.553f },   // JADE         #7bf08d
  { 1.000f, 0.702f, 0.478f },   // ROSE_GOLD    #ffb37a
  { 0.302f, 0.890f, 1.000f },   // ARCTIC_BLUE  #4de3ff
  { 0.953f, 0.961f, 0.969f },   // GRAPHITE     #f3f5f7
};
#define AJ_N_THEMES (int)(sizeof THEME_ACCENT / sizeof *THEME_ACCENT)
// Indices 0..11 remain the same as the account's themes. The local dynamic
// option now uses immersive mode; the saved index is still 12.
// The old indices 12..15 are converted when reading ajustes.txt.
#define AJ_THEME_IMMERSIVE    AJ_N_THEMES
#define AJ_N_THEMES_OPC      (AJ_N_THEMES + 1)
// The gallery shows the dynamic one first without renumbering the persisted values
// or the twelve identifiers shared with the account.
static int themePos(int idx_) {
  return idx_ == AJ_THEME_IMMERSIVE ? 0 : idx_ + 1;
}
static int themeIndex(int pos2) {
  return pos2 == 0 ? AJ_THEME_IMMERSIVE : pos2 - 1;
}
static const char *V_THEME[] = {
  "White", "Crimson", "Ocean", "Violet", "Emerald", "Amber",
  "Rose", "Gold", "Jade", "Rose gold", "Arctic blue", "Graphite",
  "The picture"
};
_Static_assert(sizeof V_THEME / sizeof *V_THEME == AJ_N_THEMES_OPC,
               "V_TEMA: os doze temas da conta e o dinamico imersivo");
// SAME ORDER as THEME_ACCENT and V_THEME: it is the index that links the three.
//
// NO LITERAL FOR THE DYNAMIC ONE, on purpose: the web app does not have that theme, and
// this list is what decides what the account accepts and what goes up. A "DYNAMIC" here
// would let a future blob turn on the dynamic one without the person asking on this TV, and on
// upload it would write to the account a value the web does not know how to draw. The rule for
// the two directions is in settings_apply_blob and settings_merge_blob
// (themeDynamic).
static const char *W_THEME[] = {
  "WHITE", "CRIMSON", "OCEAN", "VIOLET", "EMERALD", "AMBER",
  "ROSE", "GOLD", "JADE", "ROSE_GOLD", "ARCTIC_BLUE", "GRAPHITE", NULL
};

static const char *V_LANGUAGE[LANG_MAX_OPC];
static int         nLanguage;
static void labelsOfLang(void) {
  int i, n = lang_option_n();
  if (n > LANG_MAX_OPC) n = LANG_MAX_OPC;
  for (i = 0; i < n; i++) {
    const char *c = lang_option_code(i);
    // "" = follow the account; "*" = show all. The first two are actions, not
    // languages, and so have their own label.
    // NO i18n() HERE ON PURPOSE: labelsOfLang() runs once per opening
    // of the screen (settings_start/settings_dir), not every frame. If it translated
    // here, switching "Idioma da interface" to English WITHIN the same Ajustes
    // session would leave the language list stuck in the old language until the screen
    // reopened. By keeping the raw name, whoever translates is drawLine->txt_line_cut
    // every frame (text.c applies i18n() to whatever is drawn, always with the
    // CURRENT language) — the same reason the other labels in this table
    // (V_QUALITY etc.) also stay in Portuguese here.
    V_LANGUAGE[i] = !c[0] ? "From account"
                : !strcmp(c, "*") ? "All"
                : !strcmp(c, "~") ? "Original title"
                : lang_name(c);
  }
  nLanguage = n;
}

// Nature of the row.
// OP_ACTION responds to OK, not to left/right. It is NOT read-only: a row
// that does something must have the same emphasis as one that changes a value, otherwise the
// user presses OK expecting nothing to happen.
typedef enum { OP_CHOICE, OP_NUMBER, OP_READ, OP_ACTION } OptionKind;

typedef struct {
  const char  *label2;
  OptionKind    kind;
  const char **values;   // OP_CHOICE
  int          n;         // OP_CHOICE: quantos valores
  int          min, max, step;   // OP_NUMBER
  const char  *suffix;            // OP_NUMBER: "%", "s", "dp"
} Option;

#define ESC(rot, vals, count) { rot, OP_CHOICE, vals, count, 0, 0, 0, NULL }
#define NUM(rot, lo, hi, st, suf) { rot, OP_NUMBER, NULL, 0, lo, hi, st, suf }
#define READ(rot)            { rot, OP_READ, NULL, 0, 0, 0, 0, NULL }
#define ACTION(rot)           { rot, OP_ACTION,    NULL, 0, 0, 0, 0, NULL }

// Which portal field is being typed: 0 = none, AJ_STALKER_PORTAL or
// AJ_STALKER_MAC. The modal is a single one; the destination of what comes out of it is this.
static int stField;
static Uint32 seekrKeyInvalidUntil;
// THE SEEKR KEY COMES FROM THE PHONE: 72 characters are no job for a remote, and what is
// pasted into LG's keyboard arrives cut at 31 (phone_link.h). Typing stays possible.
static int seekrSave(const char *text) { return text[0] && seekr_set_key(text); }
static void seekrType(void) {
  field_open("Personal Seekr key",
             "Type the whole key (sk_live_...) with the TV keyboard. Saving it empty removes the key.",
             FIELD_MAX, 1);
}
static int seekrPhone(const char *notice) {
  PhoneCard c = {
    .title = "Seekr key", .step2 = "Paste the key on the page that opens.",
    .saved = "Key saved", .savedMore = "Previews start with the next title you play.",
    .notice = notice, .remove = seekr_key_personal_configured() ? "Remove key" : NULL, .save = seekrSave,
    .page = { i18n("Seekr key for your TV"), i18n("Paste the key from seekr.tv. It goes straight to your TV and stays there."),
              "sk_live_…", i18n("Send to TV"),
              i18n("That isn't a whole Seekr key. It starts with sk_live_ and has 72 characters. Copy it again and paste it here."),
              i18n("Key saved"), i18n("It is on your TV. You can close this page."),
              i18n("This page is closed. Open the card on the TV again and scan its new code.") } };
  return phone_card_open(&c);
}

// A PROGRAM GUIDE OF ONE'S OWN for Live TV. Found by itself it needs nothing; this is for a
// service that gives its own link. It can carry a login: never into the log, and only its
// host on the screen. In a file per profile, next to the sources (live_store.c).
static char liveGuide[768];
static int liveGuideOf = -1;
static const char *liveGuideFile(void) {
  static char f[48];
  snprintf(f, sizeof f, "live-guide-p%d.txt", profiles_active());
  return f;
}
const char *settings_live_guide(void) {
  if (liveGuideOf != profiles_active()) {
    char *t = data_read(liveGuideFile());
    liveGuideOf = profiles_active();
    snprintf(liveGuide, sizeof liveGuide, "%.*s", t ? (int)strcspn(t, "\r\n") : 0, t ? t : "");
    free(t);
  }
  return liveGuide;
}
static int liveGuideSave(const char *text) {
  LivePaste p;
  if (text[0] && live_paste_read(text, &p) != LS_LINK) return 0;
  settings_live_guide();
  snprintf(liveGuide, sizeof liveGuide, "%s", text[0] ? p.url : "");
  if (liveGuide[0]) data_write(liveGuideFile(), liveGuide); else data_erase(liveGuideFile());
  live_guide_own(liveGuide);
  return 1;
}
static void liveGuideType(void) {
  field_open("Program guide", "The link to a guide. Saving it empty goes back to the one found by itself.", FIELD_MAX, 0);
}
static int liveGuidePhone(void) {
  PhoneCard c = {
    .title = "Program guide", .step2 = "Paste the link to the guide on the page that opens. It often ends in .xml or .gz.",
    .saved = "Guide saved", .savedMore = "Its programs show up in Live TV in a moment.",
    .remove = settings_live_guide()[0] ? "Use the automatic one" : NULL, .save = liveGuideSave,
    .page = { i18n("A program guide for your TV"), i18n("Paste the link to the guide. It goes straight to your TV and stays there."),
              "https://\xE2\x80\xA6", i18n("Send to TV"),
              i18n("That isn't a link. Copy all of it again and paste it here."),
              i18n("Guide saved"), i18n("It is on your TV. You can close this page."),
              i18n("This page is closed. Open the card on the TV again and scan its new code."), NULL } };
  return phone_card_open(&c);
}
// Whose text the phone card or the TV's keyboard is asking for: 0 = the Seekr key.
enum { ASK_GUIDE = 1, ASK_NORD };
static int askingGuide;

// THE LOGIN OF NORDVPN (nord.h). The test starts by itself once it is in.
static int nordSaved;
static int nordSave(const char *text) { return text[0] && nord_login(text) ? (nordSaved = 1) : 0; }
static int nordPhone(void) {
  PhoneCard c = {
    .title = "NordVPN", .step2 = "Paste your Nord service login on the page that opens. It says where to find it.",
    .saved = "Login saved", .savedMore = "Now let's see if it opens the BBC.",
    .remove = nord_ready() ? "Remove login" : NULL, .save = nordSave,
    .page = { "NordVPN for your TV", "Sign in to my.nordaccount.com in another tab. Choose NordVPN, then Set up NordVPN manually under Advanced Settings, then Service credentials, and verify your email. Copy the username and paste it here, then do the same with the password. They go straight to your TV.",
              "Username\nPassword", "Send to TV",
              "That isn't the service login. It is two rows of letters and digits, not the email and password you sign in with. Paste both here.",
              "Login saved", "It is on your TV, which tries it now. You can close this page.",
              "This page is closed. Open the card on the TV again and scan its new code.", NULL } };
  return phone_card_open(&c);
}
static void nordType(void) { field_open("NordVPN", "The service username, a space, and the service password.", FIELD_MAX, 1); }
static void nordAsk(void) { askingGuide = ASK_NORD; if (!nordPhone()) nordType(); }
// The page of Live TV in front: it shows what the store has.
static int livePage(void);
int settings_live_wants(void) { return settings_live_tv() && (live_add_is_open() || livePage()); }

// Modal alphabets. They differ because the fields differ: an address
// needs a dot, a colon and a hyphen; a MAC only hexadecimal and colon, and
// offering the rest would only give a chance to type an invalid MAC.
static const char *ST_ALPHA_PORTAL =
  "abcdefghijklmnopqrstuvwxyz0123456789.:-";
static const char *ST_ALPHA_MAC = "0123456789abcdef:";
// An Xtream username and password are whatever the provider generated: letters of both cases,
// digits and a few symbols. No space — no Xtream panel accepts it.
static const char *XT_ALPHA_ACCOUNT =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@!#$%&*+=";

static const Option OPTIONS[AJ_N] = {
  [AJ_QUALITY] = ESC("Maximum quality",           V_QUALITY, 4),
  // The real `n` is written by labelsOfLang(); 2 here only keeps the table
  // valid before startup.
  [AJ_SUB_LANGUAGE] = ESC("Subtitle language",          V_LANGUAGE, 2),
  [AJ_AUD_LANGUAGE] = ESC("Audio language",            V_LANGUAGE, 2),
  // `playback_pause_overlay` (settingsScreen.js:6320). Turns on the panel that
  // comes up five seconds after pausing; see pause_screen.h.
  [AJ_PAUSE_OVERLAY] = ESC("Details when paused", V_ON, 2),   // pauseOverlayEnabled
  [AJ_SOURCE_MANUAL] = ESC("Choose the source on Play", V_ON, 2), // local: ver settings_source_manual
  [AJ_SOURCE_AUTO] = ESC("Automatic source",           V_SOURCE_AUTO, 2),  // local: ver auto_source.h
  [AJ_SOURCE_REFILL] = ESC("If a source fails", V_SOURCE_REFILL, 4), // local: ver settings_source_refill

  [AJ_LANDSCAPE] = ESC("Landscape posters",       V_ON, 2),   // modernLandscapePostersEnabled
  [AJ_HERO_FULL] = ESC("Full-screen backdrop",        V_ON, 2),   // modernHeroFullScreenBackdropEnabled
  [AJ_HERO_BG] = ESC("Artwork from", V_HERO_SOURCE, 7), // local: real source of the art
  // Card and highlight with different photos (owner, 22/09: "there has to be a toggle
  // for having a different version from what shows on the card in the hero").
  // OFF by default: the same photo on both is the 19/09 request (see
  // hero_art_url in hero_art.c). The whole rule is in hero_art.h.
  [AJ_HERO_ART_DIF] = ESC("Different artwork on the card", V_ON, 2),   // local: heroDifferentFromCard
  // Muted trailer on the top highlight, a few seconds after focus stops on
  // it (owner, 20/09/2026: "make it play on the hero too", "in settings the one for
  // playing on the hero separately"). Separate from the title page one.
  [AJ_HERO_TRAILER] = ESC("Trailer on the hero",        V_ON, 2),

  // The limit has NO value of its own in valor[]: it lives in rows.c, which is
  // what writes fileirasui.txt and what discovery and home consult. The row
  // here is a MIRROR, synchronised in settings_dir/settings_start — two
  // copies of the same number diverge on the first path that forgets one.
  [AJ_ROW_LIMIT] = NUM("Row limit",         ROW_LIMIT_MIN, ROW_LIMIT_MAX, 1, NULL),
  [AJ_ROW_ORDER] = ACTION("Edit Home rows"),
  // LOCAL (#95): the home saves column/scroll in home-pos.txt. On = when
  // reopening, each row starts at the first tile (the issue's request).

  [AJ_RAIL] = ESC("Sidebar",              V_RAIL, 2),   // collapseSidebar
  [AJ_RAIL_MODERN] = ESC("Modern sidebar",      V_ON, 2),   // modernSidebar
  [AJ_RAIL_BLUR] = ESC("Modern sidebar blur",  V_ON, 2),   // modernSidebarBlur
  [AJ_HERO] = ESC("Show the spotlight", V_ON, 2),   // heroSectionEnabled
  [AJ_DISCOVER] = ESC("Discover location",         V_DISCOVER, 3), // discoverLocation
  [AJ_LABELS] = ESC("Titles under posters", V_ON, 2),   // posterLabelsEnabled
  [AJ_SUFFIX_KIND] = ESC("Movie or TV Show in row titles", V_ON, 2),   // catalogTypeSuffixEnabled
  [AJ_HIDE_NLANC] = ESC("Hide unreleased",       V_ON, 2),   // hideUnreleasedContent
  [AJ_RATINGS_HOME] = ESC("IMDb rating on the card", V_ON, 2),  // homeImdbRatingsVisibility

  [AJ_CW_ON] = ESC("Show \"Continue Watching\"", V_ON, 2), // continueWatchingEnabled
  [AJ_CW_OK] = ESC("OK on the card",                     V_CW_OK, 2),  // local, ver V_CW_OK
  [AJ_CW_SOURCE] = ESC("Source", V_CW_SOURCE, 4),   // local, ver V_CW_SOURCE
  [AJ_CW_STYLE] = ESC("\"Continue Watching\" style", V_CW, 3), // continueWatchingCardStyle
  [AJ_CW_THUMB] = ESC("Episode picture on the card", V_ON, 2),   // useEpisodeThumbnailsInCw
  [AJ_CW_NOT_SHOWN] = ESC("Show unaired episodes", V_ON, 2),// showUnairedNextUp
  [AJ_CW_ORDER] = ESC("Sort order",                  V_CW_ORDER, 3), // continueWatchingSortMode

  [AJ_DET_BLUR_NOT_WATCHED] = ESC("Blur unwatched episodes", V_ON, 2),   // blurUnwatchedEpisodes
  [AJ_DET_DATA_FULL] = ESC("Full release date", V_ON, 2),  // showFullReleaseDate
  // Strength of the dark vignette over the title background (owner, 20/09/2026: "tweak
  // the opacity of that dark layer, until removing it"). 100 = the vignette measured on
  // the web; 0 = clean art. Local, no key in the account blob.
  [AJ_DET_VEIL] = NUM("Backdrop dimming",     0, 100, 10, "%"),
  // Muted trailer in place of the art, after the page settles (owner,
  // 20/09/2026). Samsung: YouTube embed; LG: IMDb MP4 (trailer.h).
  [AJ_DET_TRAILER_AUTO] = ESC("Auto-play trailer",         V_ON, 2),
  // Definition of the IMDb MP4 (trailer_imdb.h): "Máxima" takes the highest IMDb
  // has (1080p today); the others are ceilings.
  [AJ_TRAILER_WHICH] = ESC("Trailer quality",       V_TRAIL_QUAL, 4),
  // Same zooms as the player (player.h): the IMDb trailer comes 16:9 with the
  // 2.39:1 bar baked in, and "Zoom cinema" (1,34) is what removes it.
  [AJ_TRAILER_ASPECT] = ESC("Trailer aspect",       V_ASPTRAIL, 4),
  // Where the trailer comes from (owner, 22/09/2026: "leave the toggle in settings
  // for which source the trailer uses"). Applies to the title page and the highlight;
  // the whole rule, with what each TV plays, is in trailer_source.h.
  [AJ_TRAILER_SOURCE] = ESC("Trailer source", V_TRAIL_SOURCE, AJ_N_TRAIL_SOURCES),

  [AJ_EXPAND] = ESC("Expand poster on focus",   V_ON, 2),   // focusedPosterBackdropExpandEnabled
  [AJ_EXPAND_DELAY] = NUM("Expansion delay",         0, 10, 1, " s"), // ...ExpandDelaySeconds
  [AJ_BORDER_FOCUS] = ESC("Focus border", V_ON, 2),   // local: ver bordaFocoCartaz

  [AJ_PROF] = ESC("Depth effect",     V_ON, 2),   // cardDepthEnabled

  [AJ_WIDTH_DP] = NUM("Item width",            72, 200, 2, " dp"), // posterCardWidthDp
  [AJ_RADIUS_DP] = NUM("Corner radius",             0, 40, 1, " dp"),   // posterCardCornerRadiusDp
  [AJ_QUALITY_IMG] = ESC("Image quality",        V_IMGQUAL, 3),

  [AJ_LANG] = ESC("Language",                     V_LANG, 2),
  [AJ_ANIM] = ESC("Animations",                  V_ANIM, 2),
  [AJ_RESOLUTION] = ESC("Interface resolution",     V_RESOLUTION, 2),
  [AJ_THEME] = ESC("Accent color",            V_THEME, AJ_N_THEMES_OPC),  // selected_theme (+1 local)
  // Only applies with a dynamic theme: the highlight comes from the title's LOGO instead of the
  // background art (owner, 25/09/2026: "matching color from the logo too as a
  // toggle"). ON by default: the logo is the colour the studio chose for the
  // title, and it was the lack of it that produced the skin-orange button on "Prenda-me".
  [AJ_COLOR_LOGO] = ESC("Logo color",                V_ON, 2),   // legado oculto: valor antigo preservado
  [AJ_SOURCE_APP] = ESC("App font",               V_SOURCE_APP, 3),

  [AJ_PROFILE_ACTIVE] = ACTION("Manage profiles"),
  [AJ_SYNC] = READ("Sync"),
  [AJ_ADDONS] = ACTION("Add-ons"),
  [AJ_PLUGINS] = ACTION("Plugins"),
  [AJ_STALKER_PORTAL] = ACTION("Stalker portal (MAC)"),
  [AJ_STALKER_MAC] = ACTION("Portal MAC"),
  [AJ_STALKER_CLEAR] = ACTION("Remove the Stalker portal"),
  [AJ_XTREAM_SERVER] = ACTION("Xtream server"),
  [AJ_XTREAM_USER] = ACTION("Xtream username"),
  [AJ_XTREAM_PASSWORD] = ACTION("Xtream password"),
  [AJ_XTREAM_CLEAR] = ACTION("Remove Xtream"),
  [AJ_SAVED_DEST] = ESC("+ saves to", V_SAVED, 3),
  [AJ_TRAKT] = ACTION("Trakt"),
  [AJ_SIMKL] = ACTION("Simkl"),
  [AJ_QUIT] = ACTION("Sign out"),
  // OK opens the card of a new version, when there is one. The card appears by
  // itself ONCE per version (the mark in atualizacao-vista.txt), and without this
  // way back "Later" would mean "never again in this version".
  [AJ_VERSION_I] = ACTION("Version"),
  // Sends THIS session's log to the recommendations service (owner, 20/09/2026):
  // until now only the crash card sent, and only the previous session's.
  [AJ_SEND_LOG] = ACTION("Send log"),
  // AUTOMATIC SENDING (owner, 20/09/2026: "we have to get all the logs to
  // fix Samsung"). Off by default; the first-time card on
  // Tizen asks (telemetry.c) and saves here. When on, notices.c sends the
  // previous session's record at startup and this one every minute.
  [AJ_SEND_AUTO] = ESC("Send logs automatically",   V_ON, 2),
  [AJ_TEX_MB] = ESC("Memory for images",       V_TEX_MB, 7),

  // Integracoes — TMDB. The labels follow the web's integration:tmdb page
  // (settingsScreen.js): a master + one toggle per feature that the enrichment
  // touches. ON by default for everything: unlike the web, where TMDB is opt-in, the
  // native app has always enriched through it — starting off would erase cast with
  // photos, the fact sheet and trailers for those who already use the app without ever having seen the setting.
  [AJ_TMDB_ON] = ESC("TMDB",                       V_ON, 2),   // tmdb_enabled
  [AJ_TMDB_LANG] = ESC("Metadata language",       V_TMDB_LANG, 11), // tmdb_language
  [AJ_TMDB_ART] = ESC("Localized artwork",            V_ON, 2),   // tmdb_use_artwork
  [AJ_TMDB_BASIC] = ESC("Title and overview",           V_ON, 2),   // tmdb_use_basic_info

  // Integracoes — MDBList. The master turns the lookup on/off; the others
  // choose which rating sources become a card on the title page.
  [AJ_MDB_ON] = ESC("MDBList",                    V_ON, 2),   // mdblist_enabled
  [AJ_MDB_TRAKT] = ESC("Trakt", V_ON, 2),   // mdblist_show_trakt
  [AJ_MDB_IMDB] = ESC("IMDb", V_ON, 2),   // mdblist_show_imdb
  [AJ_MDB_TMDB] = ESC("TMDB", V_ON, 2),   // mdblist_show_tmdb
  [AJ_MDB_LETTER] = ESC("Letterboxd", V_ON, 2),   // mdblist_show_letterboxd
  [AJ_MDB_TOMATOES] = ESC("Rotten Tomatoes", V_ON, 2),   // mdblist_show_tomatoes
  [AJ_MDB_AUDIENCE] = ESC("Audience score", V_ON, 2),   // mdblist_show_audience
  [AJ_MDB_META] = ESC("Metacritic", V_ON, 2),   // mdblist_show_metacritic
  [AJ_DIAGNOSTICS] = ACTION("Diagnostics and optimization"),
  [AJ_SPEED] = ACTION("Speed test"),
  [AJ_TRUEHD] = ACTION("TrueHD sound test"),
  [AJ_DOLBY] = ACTION("Dolby Vision test"),
  [AJ_SUB_FAVORITES] = ACTION("Subtitle languages to list"),
  [AJ_SEEKR_KEY] = ACTION("Previews on the seek bar"),
  [AJ_MENU_DISCOVER] = ESC("Discover in the menu", V_ON, 2),
  [AJ_RATING_MAX] = ESC("Age limit", RESTRICTION_LABELS, RESTRICTION_N),
  [AJ_BINGE] = ESC("Autoplay the watch queue", V_ON, 2),
  [AJ_CLEAR_QUEUE] = ACTION("Clear queue"),
  [AJ_TRAILER_POSTER] = ESC("Trailer in expanded poster", V_ON, 2),
  [AJ_NEXT_AUTO] = ESC("Autoplay next episode", V_ON, 2),
  [AJ_NEXT_CARD] = ESC("Offer the next episode", V_NEXT_CARD, 4),
  [AJ_OWN_PLAYER] = ESC("Dolby Vision and TrueHD in films", V_ON, 2),
  [AJ_PROT_DELAY] = ESC("Screensaver",           V_PROT_DELAY, 7),
  [AJ_PROT_SOURCE] = ESC("What to show",              V_PROT_SOURCE, 6),
  [AJ_PROT_SWAP] = ESC("Change picture every",     V_PROT_SWAP, 4),
  [AJ_PROT_CLOCK] = ESC("Clock",                    V_PROT_CLOCK, 3),
  [AJ_PROT_INFO] = ESC("Show the title", V_ON, 2),
  [AJ_PROT_SEE] = ACTION("Show screensaver now"),
  [AJ_AVAILABLE] = ESC("Stream availability on posters", V_ON, 2),
  [AJ_RATINGS_CHART] = ESC("Episode ratings from", V_RATINGS_CHART, 2), // local: ver settings_ratings_chart_imdb
  [AJ_HERO_ROTATION] = ESC("Auto-rotate spotlight", V_ON, 2),
  [AJ_STYLE16] = ESC("1.6 look",               V_STYLE16, 2),
  [AJ_SOURCE_TITLES] = ESC("Title font",          V_SOURCE_TITLE, 2),
  [AJ_FOCUS_GLOW] = ESC("Focus glow",             V_ON, 2),
  [AJ_FOCUS_DARKENS] = ESC("Dim what's not in focus", V_ON, 2),
  [AJ_BG_OLED] = ESC("True black background", V_ON, 2),
  [AJ_BAR_RIGHT] = ESC("Hide profile from the top bar", V_ON, 2),
  [AJ_EP_THIN] = ESC("Clean episode cards", V_ON, 2),
  [AJ_TK_LAST] = ACTION("Trakt sync"),
  [AJ_DEVMODE] = ACTION("Developer Mode"),
  [AJ_SETUP_COPY] = ACTION("Copy of your setup"),
  [AJ_PAGE_TABS] = ESC("Title page in tabs", V_ON, 2),
  [AJ_SUB_HDR] = ESC("Dimmer subtitles in HDR", V_ON, 2),
  [AJ_CTRL_HDR] = ESC("Dimmer controls in HDR", V_ON, 2),
  [AJ_ART_DRIFT] = ESC("Living artwork", V_ON, 2),
  [AJ_ART_SLIDE] = ESC("Artwork follows your press", V_ON, 2),
  [AJ_READY_LINE] = ESC("Best source beside Play", V_ON, 2),
  [AJ_WATCHED_DIM] = ESC("Dim watched titles", V_ON, 2),
  [AJ_QUIET_BADGES] = ESC("Quiet poster badges", V_ON, 2),
  [AJ_EP_SPOTLIGHT] = ESC("Big episode details", V_ON, 2),
  [AJ_SUB_CATCH] = ESC("Subtitles when you go back", V_ON, 2),
  [AJ_SUB_CAPS] = ESC("Fix all-caps subtitles", V_ON, 2),
  [AJ_SERVERS] = ESC("Check who servers are", V_ON, 2),
  [AJ_SERVERS_BAD] = ACTION("Blocked servers"),
  [AJ_STYLE20] = ESC("Interface style", V_STYLE20, 3),
  [AJ_COLOR] = ESC("Background color", V_COLOR, 3),
  [AJ_COLOR_FROM] = ESC("Background color from", V_COLOR_FROM, 2),
  [AJ_ONE_ROW] = ESC("One row at a time", V_ON, 2),
  [AJ_TONIGHT] = ESC("Tonight row", V_ON, 2),
  [AJ_THREE_PLACES] = ESC("Three places in the top bar", V_ON, 2),
  [AJ_CORNER] = ESC("Keep playing in a corner", V_ON, 2),
  [AJ_OPENING] = ESC("Opening animation", V_OPENING, 3),
  [AJ_CARD_SIZE] = ESC("Card size", V_CARD_SIZE, 3),
  [AJ_M_SIZE] = ESC("Card size", V_CARD_SIZE, 3),
  [AJ_M_CW_SHAPE] = ESC("Card shape", V_CW_SHAPE, 2),
  [AJ_M_BADGES] = ESC("Quality badges", V_BADGES, 3),
  [AJ_M_ON_PLAY] = ESC("When you press Play", V_ON_PLAY, 3),
  [AJ_M_HDR] = ESC("Softer white in HDR", V_HDR, 4),
  [AJ_M_TRAILERS] = ESC("Autoplay trailers", V_TRAILERS, 4),
  [AJ_SUB_STYLE] = ACTION("Subtitle style"),
  [AJ_HIDE_BAD] = ESC("Hide bad sources", V_ON, 2),
  [AJ_EYES] = ESC("Roroflix eyes", V_EYES, 4),
  [AJ_PLAYER_LOOK] = ESC("Player controls", V_PLAYER_LOOK, 2),
  [AJ_PLAYER_COLOR] = ESC("Player color from", V_PLAYER_COLOR, 3),
  [AJ_SCENE_CAST] = ESC("Who is in the scene", V_ON, 2),
  [AJ_RECAP] = ESC("Where were we?", V_RECAP, 4),
  [AJ_KNOWN_FROM] = ESC("Where you know actors from", V_ON, 2),
  [AJ_LIVE] = ESC("Live TV", V_ON, 2),
  [AJ_LIVE_SOURCES] = ACTION("My channels"),
  [AJ_LIVE_ADD] = ACTION("Add channels"),
  [AJ_LIVE_SORT] = ACTION("Favorite channels"),
  [AJ_LIVE_GUIDE] = ACTION("Program guide"),
  [AJ_NORD] = ACTION("NordVPN"), [AJ_NORD_ALL] = ESC("Everything through NordVPN", V_ON, 2),
  [AJ_LIVE_START] = ESC("When you open Live TV", V_LIVE_START, 2),
  [AJ_LIVE_NUMBERS] = ESC("Channel numbers", V_ON, 2),
};

// Name of each option in the file. The format used to be POSITIONAL — one line per
// option, in enum order — and so adding an option in the middle made the
// file of anyone who already had the app apply the wrong values, silently. With a
// key per line, a new option is born at its default and the old ones stay where
// they were. The names follow the web app's where there is a counterpart.
static const char *KEY[AJ_N] = {
  [AJ_QUALITY] = "qualidade",
  [AJ_SUB_LANGUAGE] = "legendaIdioma", [AJ_AUD_LANGUAGE] = "audioIdioma",
  [AJ_PAUSE_OVERLAY] = "pauseOverlayEnabled",
  // Without "-": saved to ajustes.txt like any other. It has no equivalent on the
  // account (the web app does not expose this choice), so the blob simply does not
  // carry the key and the local value stands.
  [AJ_SOURCE_MANUAL] = "escolherFonteManual",
  // LOCAL (#130), same reason: the web app does not have these choices.
  [AJ_SOURCE_AUTO] = "fonteAutoLocal", [AJ_SOURCE_REFILL] = "fonteReporLocal",
  [AJ_LANDSCAPE] = "modernLandscapePostersEnabled",
  [AJ_HERO_FULL] = "modernHeroFullScreenBackdropEnabled", [AJ_HERO_BG] = "heroFundoLocalV2",
  // LOCAL, and in English as requested: the web app does not have this choice (grep in
  // NuvioWeb 0.3.38 for hero/backdrop: only buildHeroBackdropSources, with no
  // preference), so there is no key of its own to reuse.
  [AJ_HERO_ART_DIF] = "heroDifferentFromCard", [AJ_HERO_TRAILER] = "trailerHero",
  // "-": local, does not come from the account and does not go to ajustes.txt. Both live in
  // fileirasui.txt (rows.c) and the account has no equivalent key — the
  // web's ceiling for this runtime is a CONSTANT (HOME_MAX_ROWS_LEGACY_TV), not a
  // preference, and the account's order must never be WRITTEN by the TV.
  [AJ_ROW_LIMIT] = "-limiteFileiras", [AJ_ROW_ORDER] = "-ordenarFileiras",
  [AJ_RAIL] = "collapseSidebar", [AJ_RAIL_MODERN] = "modernSidebar",
  [AJ_RAIL_BLUR] = "modernSidebarBlur",
  [AJ_HERO] = "heroSectionEnabled",
  [AJ_DISCOVER] = "discoverLocation", [AJ_LABELS] = "posterLabelsEnabled",
  [AJ_SUFFIX_KIND] = "catalogTypeSuffixEnabled", [AJ_HIDE_NLANC] = "hideUnreleasedContent",
  [AJ_RATINGS_HOME] = "homeImdbRatingsVisibility",
  [AJ_CW_ON] = "continueWatchingEnabled",
  // LOCAL, and not from the web: the official app does not have this choice, so there is no
  // field for it in the account blob. Own key so as not to collide with a name
  // that the server may create later.
  [AJ_CW_OK] = "cwOkLocal",
  // LOCAL, and not from the web: the official app does not have this choice, so there is no
  // field for it in the account blob. Own key so as not to collide with a name
  // that the server may create later.
  [AJ_CW_SOURCE] = "cwFonteLocal",
  [AJ_CW_STYLE] = "continueWatchingCardStyle",
  [AJ_CW_THUMB] = "useEpisodeThumbnailsInCw",
  [AJ_CW_NOT_SHOWN] = "showUnairedNextUp", [AJ_CW_ORDER] = "continueWatchingSortMode",
  [AJ_DET_BLUR_NOT_WATCHED] = "blurUnwatchedEpisodes",
  [AJ_DET_DATA_FULL] = "showFullReleaseDate", [AJ_DET_VEIL] = "detalheVeu",
  [AJ_DET_TRAILER_AUTO] = "trailerAuto", [AJ_TRAILER_WHICH] = "trailerQualidade",
  [AJ_TRAILER_ASPECT] = "trailerAspecto",
  // LOCAL: the web app does not have this choice (NuvioWeb 0.3.38: trailerSource is
  // internal state of the detail screen, no key in settings/), so the
  // name is our own and onlyOfThisDevice holds it here.
  [AJ_TRAILER_SOURCE] = "trailerFonteLocal",
  [AJ_EXPAND] = "focusedPosterBackdropExpandEnabled",
  [AJ_EXPAND_DELAY] = "focusedPosterBackdropExpandDelaySeconds",
  [AJ_BORDER_FOCUS] = "bordaFocoCartaz",
  [AJ_PROF] = "cardDepthEnabled",
  [AJ_WIDTH_DP] = "posterCardWidthDp", [AJ_RADIUS_DP] = "posterCardCornerRadiusDp",
  [AJ_QUALITY_IMG] = "qualidadeImagem",
  [AJ_LANG] = "idioma", [AJ_ANIM] = "animacoes", [AJ_RESOLUTION] = "resolucao_ui",
  // The account WAS ALREADY SENDING this key and the app was throwing it away: it comes inside
  // theme_settings in the settings blob (profileSettingsSyncService.js), and the
  // loop in settings_apply_blob only looks for the keys that are in this list.
  // Whoever chooses JADE in the web app gets the jade ring on the TV without configuring
  // again — and the reverse also holds.
  [AJ_THEME] = "selected_theme",
  // LOCAL, without the "-" so it survives closing: the web does not have this choice.
  [AJ_COLOR_LOGO] = "corDaLogoLocal",
  [AJ_SOURCE_APP] = "fonteAppLocal",
  // Account: these are local rows, they neither come from nor go to the cloud profile.
  // "salvosDestino" is LOCAL like cwFonteLocal, and therefore WITHOUT the "-": the
  // official app does not have this choice, so there is no field for it in the account blob —
  // but it has to survive closing, and write_out() skips every key
  // starting with "-".
  [AJ_PROFILE_ACTIVE] = "-perfil", [AJ_SYNC] = "-sync", [AJ_ADDONS] = "-addons",
  [AJ_PLUGINS] = "-plugins",
  // IPTV portal: the VALUES live in stalker-p<N>.txt, per profile, because one
  // of them is a credential (see stalker.h). Here they are only screen rows, and so
  // carry "-": none of them enters ajustes.txt or the account blob.
  [AJ_STALKER_PORTAL] = "-stalkerPortal", [AJ_STALKER_MAC] = "-stalkerMac",
  [AJ_STALKER_CLEAR] = "-stalkerLimpar",
  [AJ_XTREAM_SERVER] = "-xtreamServidor", [AJ_XTREAM_USER] = "-xtreamUsuario",
  [AJ_XTREAM_PASSWORD] = "-xtreamSenha", [AJ_XTREAM_CLEAR] = "-xtreamLimpar",
  [AJ_SAVED_DEST] = "salvosDestino", [AJ_TRAKT] = "-trakt", [AJ_SIMKL] = "-simkl", [AJ_QUIT] = "-sair",
  [AJ_VERSION_I] = "-versao", [AJ_SEND_LOG] = "-registro", [AJ_SEND_AUTO] = "envioAuto",
  [AJ_TEX_MB] = "texturasMB",
  // Integrations: the names are exactly those that profileSettingsSyncService.js
  // exports inside tmdb_settings / mdblist_settings — the account applies and the
  // TV respects the choice made in the web app, and vice versa.
  [AJ_TMDB_ON] = "tmdb_enabled", [AJ_TMDB_LANG] = "tmdb_language",
  [AJ_TMDB_ART] = "tmdb_use_artwork", [AJ_TMDB_BASIC] = "tmdb_use_basic_info",
  // The MDBList key itself arrives through the account CREDENTIALS (sync.c), not
  // through the settings blob: its row here only says whether there is one.
  [AJ_MDB_ON] = "mdblist_enabled",
  [AJ_MDB_TRAKT] = "mdblist_show_trakt", [AJ_MDB_IMDB] = "mdblist_show_imdb",
  [AJ_MDB_TMDB] = "mdblist_show_tmdb",
  [AJ_MDB_LETTER] = "mdblist_show_letterboxd", [AJ_MDB_TOMATOES] = "mdblist_show_tomatoes",
  [AJ_MDB_AUDIENCE] = "mdblist_show_audience",
  [AJ_MDB_META] = "mdblist_show_metacritic",
  [AJ_DIAGNOSTICS] = "-diagnostico",
  [AJ_SPEED] = "-velocidade",
  [AJ_TRUEHD] = "-truehd",
  [AJ_DOLBY] = "-dolby",
  [AJ_SUB_FAVORITES] = "-legendaFavoritos",
  [AJ_SEEKR_KEY] = "-seekrChave",
  [AJ_MENU_DISCOVER] = "menuDescobrirLocal",
  [AJ_RATING_MAX] = "-classificacaoMaxima",
  [AJ_BINGE] = "-modoMaratona", [AJ_CLEAR_QUEUE] = "-limparFila",
  // LOCAL, the name 1.6 uses: the web app has no such choice.
  [AJ_TRAILER_POSTER] = "trailerCartazLocal",
  [AJ_NEXT_AUTO] = "proximoEpisodioAutoLocal",
  [AJ_NEXT_CARD] = "nextEpisodeCardLocal",
  [AJ_OWN_PLAYER] = "ownFilmPlayerLocal",
  // LOCAL: the screensaver belongs to this TV.
  [AJ_PROT_DELAY] = "protetorAtrasoLocal", [AJ_PROT_SOURCE] = "protetorFonteLocal",
  [AJ_PROT_SWAP] = "protetorTrocaLocal",
  [AJ_PROT_CLOCK] = "protetorRelogioLocal", [AJ_PROT_INFO] = "protetorInfoLocal",
  [AJ_PROT_SEE] = "-protetorVer",
  [AJ_AVAILABLE] = "disponibilidadeCartazLocal",
  [AJ_RATINGS_CHART] = "notasGraficoLocal",
  [AJ_HERO_ROTATION] = "destaqueRotacaoLocal",
  // LOCAL: the 1.6 look belongs to this TV.
  [AJ_STYLE16] = "estilo16Local", [AJ_SOURCE_TITLES] = "fonteTitulosLocal",
  [AJ_FOCUS_GLOW] = "focoBrilhoLocal", [AJ_FOCUS_DARKENS] = "focoEscureceLocal",
  [AJ_BG_OLED] = "fundoOledLocal",
  [AJ_BAR_RIGHT] = "barraDireitaLocal", [AJ_EP_THIN] = "epFinosLocal",
  [AJ_TK_LAST] = "-traktUltima",
  [AJ_DEVMODE] = "-devmode", [AJ_SETUP_COPY] = "-setupCopy",
  [AJ_PAGE_TABS] = "paginaAbasLocal",
  [AJ_SUB_HDR] = "legendaHdrLocal",
  [AJ_CTRL_HDR] = "controlesHdrLocal",
  [AJ_ART_DRIFT] = "artDriftLocal", [AJ_ART_SLIDE] = "artSlideLocal", [AJ_READY_LINE] = "readyLineLocal",
  [AJ_WATCHED_DIM] = "watchedDimLocal", [AJ_QUIET_BADGES] = "quietBadgesLocal",
  [AJ_EP_SPOTLIGHT] = "epSpotlightLocal",
  [AJ_SUB_CATCH] = "legendaVoltarLocal",
  [AJ_SUB_CAPS] = "subCapsLocal",
  [AJ_SERVERS] = "serverCheckLocal", [AJ_SERVERS_BAD] = "-servers",
  // LOCAL: the 2.0 look and the corner belong to this TV.
  [AJ_STYLE20] = "style20Local", [AJ_COLOR] = "colorLocal", [AJ_COLOR_FROM] = "colorFromLocal",
  [AJ_ONE_ROW] = "oneRowLocal", [AJ_TONIGHT] = "tonightLocal",
  [AJ_THREE_PLACES] = "threePlacesLocal", [AJ_CORNER] = "cornerLocal",
  [AJ_OPENING] = "openingLocal",
  [AJ_CARD_SIZE] = "cardSizeLocal", [AJ_HIDE_BAD] = "hideBadSourcesLocal",
  [AJ_EYES] = "eyesLocal",
  [AJ_PLAYER_LOOK] = "playerLookLocal", [AJ_PLAYER_COLOR] = "playerColorLocal",
  [AJ_SCENE_CAST] = "sceneCastLocal", [AJ_RECAP] = "recapLocal", [AJ_KNOWN_FROM] = "knownFromLocal",
  // "-": nothing of their own to save, only the options they show together.
  [AJ_M_SIZE] = "-size", [AJ_M_CW_SHAPE] = "-cwShape", [AJ_M_BADGES] = "-badges",
  [AJ_M_ON_PLAY] = "-onPlay", [AJ_M_HDR] = "-hdr", [AJ_M_TRAILERS] = "-trailers",
  [AJ_SUB_STYLE] = "-subStyle",
  // LOCAL: the channels are on this TV (live_store.h), and so is what to do with them.
  [AJ_LIVE] = "liveTvLocal", [AJ_LIVE_START] = "liveTvWaitLocal", [AJ_LIVE_NUMBERS] = "liveTvNumbersLocal",
  [AJ_LIVE_SOURCES] = "-liveSources", [AJ_LIVE_ADD] = "-liveAdd", [AJ_LIVE_SORT] = "-liveSort",
  [AJ_LIVE_GUIDE] = "-liveGuide", [AJ_NORD] = "-nord", [AJ_NORD_ALL] = "nordAllLocal",
};
// OPTIONS, KEY and value are three arrays over the same enum, each entry written
// with its name ([AJ_X] = ...). They used to be positional, and an option added in
// the middle shifted every key after it: one setting was saved under the key of
// another. What the compiler cannot see is an option with NO key or label, so
// checkScreen says so at startup and tests/settings_sections.sh in the suite.

// THE SCREEN, IN READING ORDER — separate from the enum on purpose: the enum says
// which options exist, and this table WHERE each one appears.
//
// NINE PAGES, EACH ONE LIST UNDER SMALL HEADINGS (Roro's settings review,
// 2026-12-23; 153 rows before it; Live TV came with 3.0). Four rules keep it clear as the app grows:
//   1. A row that cannot do anything right now is not there (hiddenNow), instead
//      of dimmed. What only the older layouts have sits under "Older layout".
//   2. One name per thing: the big picture and its title are the "spotlight".
//   3. One choice is one row with options, not two switches (mergedRead).
//   4. Every option says what it does in helpOption, shown in full.
//
// Three kinds of item:
//   SEC  category header: name in the left column, title + subtitle
//        at the top of the list (the web's `settings-content-header`);
//   ROT  fixed block label, with no focus, gone when nothing under it shows;
//   OPC  one option of the enum.
// Every option appears here once. The ones that are saved but have no row of their
// own (hidden legacy, and what a merged row shows) are listed in noRow().
typedef enum { IT_SEC, IT_ROT, IT_OPC } ItemKind;
typedef struct {
  ItemKind    kind;
  int         op;               // IT_OPC
  const char *title_text, *sub;     // SEC/ROT; `sub` is the subtitle (SEC)
  const char *icon;            // SEC: basename in art/icones (aj_* from Lucide)
} Item;
#define SEC(t, s, ic) { IT_SEC, -1, t, s, ic }
#define ROT(t)        { IT_ROT, -1, t, NULL, NULL }
#define OPC(o)        { IT_OPC, o, NULL, NULL, NULL }

// ICONS ONLY ON THE CATEGORIES, all Lucide (aj_*, ISC, rasterised by
// tools/lucide-icons.sh — never a hand-drawn shape, see gfx_icon). The rows have
// none: with one drawing per row the list became a column of little stickers that
// the eye had to skip to read the label.
static const Item SCREEN[] = {
  SEC("Look", "Style, color, motion, text and screensaver", "aj_palette"),
    OPC(AJ_STYLE20), OPC(AJ_ONE_ROW), OPC(AJ_THREE_PLACES),
    ROT("Color"),
      OPC(AJ_THEME), OPC(AJ_COLOR), OPC(AJ_COLOR_FROM), OPC(AJ_BG_OLED),
    ROT("Focus"),
      OPC(AJ_BORDER_FOCUS), OPC(AJ_FOCUS_GLOW), OPC(AJ_FOCUS_DARKENS),
    ROT("Motion"),
      OPC(AJ_ANIM), OPC(AJ_ART_SLIDE), OPC(AJ_ART_DRIFT), OPC(AJ_OPENING), OPC(AJ_EYES),
    ROT("Artwork"),
      OPC(AJ_HERO_BG), OPC(AJ_HERO_ART_DIF),
    ROT("Text"),
      OPC(AJ_LANG), OPC(AJ_SOURCE_APP), OPC(AJ_SOURCE_TITLES),
    ROT("Screensaver"),
      OPC(AJ_PROT_DELAY), OPC(AJ_PROT_SOURCE), OPC(AJ_PROT_SWAP),
      OPC(AJ_PROT_CLOCK), OPC(AJ_PROT_INFO), OPC(AJ_PROT_SEE),
    ROT("Older layout"),
      OPC(AJ_BAR_RIGHT), OPC(AJ_MENU_DISCOVER),
      OPC(AJ_HERO), OPC(AJ_HERO_FULL), OPC(AJ_HERO_ROTATION),
      OPC(AJ_EXPAND), OPC(AJ_EXPAND_DELAY), OPC(AJ_TRAILER_POSTER),
      OPC(AJ_EP_THIN), OPC(AJ_PAGE_TABS),

  SEC("Home", "Rows, Continue Watching and posters", "aj_house"),
    ROT("Rows"),
      OPC(AJ_ROW_ORDER), OPC(AJ_ROW_LIMIT), OPC(AJ_TONIGHT), OPC(AJ_SUFFIX_KIND),
    ROT("Continue Watching"),
      OPC(AJ_CW_OK), OPC(AJ_CW_SOURCE), OPC(AJ_CW_ORDER), OPC(AJ_CW_NOT_SHOWN),
      OPC(AJ_M_CW_SHAPE), OPC(AJ_CW_THUMB), OPC(AJ_RATINGS_HOME),
    ROT("Posters"),
      OPC(AJ_M_SIZE), OPC(AJ_LANDSCAPE), OPC(AJ_RADIUS_DP), OPC(AJ_LABELS),
      OPC(AJ_M_BADGES), OPC(AJ_WATCHED_DIM), OPC(AJ_PROF),

  SEC("Title page", "Episodes, sources and the picture behind", "aj_file-text"),
    OPC(AJ_EP_SPOTLIGHT), OPC(AJ_READY_LINE), OPC(AJ_DET_BLUR_NOT_WATCHED),
    OPC(AJ_DET_DATA_FULL), OPC(AJ_DET_VEIL), OPC(AJ_KNOWN_FROM),

  SEC("Playback", "Player, sources, subtitles and trailers", "aj_circle-play"),
    ROT("Player"),
      OPC(AJ_PLAYER_LOOK), OPC(AJ_PLAYER_COLOR),
      OPC(AJ_RECAP), OPC(AJ_NEXT_CARD), OPC(AJ_NEXT_AUTO), OPC(AJ_CORNER), OPC(AJ_PAUSE_OVERLAY),
      OPC(AJ_SEEKR_KEY), OPC(AJ_SCENE_CAST), OPC(AJ_M_HDR), OPC(AJ_OWN_PLAYER),
    ROT("Sources"),
      OPC(AJ_M_ON_PLAY), OPC(AJ_HIDE_BAD), OPC(AJ_SOURCE_REFILL), OPC(AJ_QUALITY),
    ROT("Audio and subtitles"),
      OPC(AJ_AUD_LANGUAGE), OPC(AJ_SUB_LANGUAGE), OPC(AJ_SUB_FAVORITES),
      OPC(AJ_SUB_STYLE), OPC(AJ_SUB_CAPS), OPC(AJ_SUB_CATCH),
    ROT("Trailers"),
      OPC(AJ_M_TRAILERS), OPC(AJ_TRAILER_WHICH), OPC(AJ_TRAILER_ASPECT),
      OPC(AJ_TRAILER_SOURCE),
    ROT("Watch queue"),
      OPC(AJ_BINGE), OPC(AJ_CLEAR_QUEUE),

  // Off, this page is one switch.
  SEC("Live TV", "Channels, guide and how it starts", "aj_tv"),
    OPC(AJ_LIVE),
    ROT("Channels"),
      OPC(AJ_LIVE_SOURCES), OPC(AJ_LIVE_ADD), OPC(AJ_LIVE_SORT), OPC(AJ_LIVE_GUIDE),
    ROT("Watching"),
      OPC(AJ_LIVE_START), OPC(AJ_LIVE_NUMBERS),

  // The mdblist_show_* toggles rule every rating badge in the app (badges.c,
  // detail.c, home.c, pause_screen.c).
  SEC("Ratings", "Which ratings show, and where they come from", "aj_star"),
    OPC(AJ_RATINGS_CHART),
    ROT("Show ratings from"),
      OPC(AJ_MDB_IMDB), OPC(AJ_MDB_TRAKT), OPC(AJ_MDB_TMDB),
      OPC(AJ_MDB_TOMATOES), OPC(AJ_MDB_META), OPC(AJ_MDB_AUDIENCE),
      OPC(AJ_MDB_LETTER),
    ROT("Service"),
      OPC(AJ_MDB_ON),

  SEC("Accounts", "Profile, Trakt, TMDB and sign out", "aj_user-round"),
    OPC(AJ_PROFILE_ACTIVE), OPC(AJ_RATING_MAX), OPC(AJ_SYNC), OPC(AJ_QUIT),
    ROT("History and lists"),
      OPC(AJ_TRAKT), OPC(AJ_TK_LAST), OPC(AJ_SIMKL), OPC(AJ_SAVED_DEST),
    ROT("Titles and artwork"),
      OPC(AJ_TMDB_ON), OPC(AJ_TMDB_LANG), OPC(AJ_TMDB_ART), OPC(AJ_TMDB_BASIC),

  SEC("Add-ons", "Where titles and sources come from", "aj_puzzle"),
    OPC(AJ_ADDONS),
#ifndef __EMSCRIPTEN__
    OPC(AJ_PLUGINS),
#endif

  // All of it describes THIS TV, not the person's taste.
  SEC("This TV", "Version, picture quality, memory and logs", "aj_monitor-cog"),
    OPC(AJ_VERSION_I),
    ROT("Staying installed"),
      OPC(AJ_DEVMODE), OPC(AJ_SETUP_COPY),
    ROT("Privacy and security"),
      OPC(AJ_NORD), OPC(AJ_NORD_ALL), OPC(AJ_SERVERS), OPC(AJ_SERVERS_BAD),
    ROT("Picture"),
      OPC(AJ_RESOLUTION), OPC(AJ_QUALITY_IMG), OPC(AJ_TEX_MB),
    ROT("Help"),
      OPC(AJ_DIAGNOSTICS), OPC(AJ_SPEED), OPC(AJ_TRUEHD), OPC(AJ_DOLBY), OPC(AJ_SEND_LOG), OPC(AJ_SEND_AUTO),
};
#define AJ_N_SCREEN (int)(sizeof SCREEN / sizeof *SCREEN)
#define AJ_MAX_SECTIONS 16

// Derived from SCREEN once, at startup (buildScreen). They are only indices: nothing
// here is user state.
static int nSections;
static int secIni[AJ_MAX_SECTIONS];      // index in SCREEN of each category's SEC
static int secOfItem[AJ_N_SCREEN];       // category of each item
static int screenBuilt;

static void buildScreen(void) {
  int i, s = -1;
  if (screenBuilt) return;
  for (i = 0; i < AJ_N_SCREEN; i++) {
    if (SCREEN[i].kind == IT_SEC && s + 1 < AJ_MAX_SECTIONS) secIni[++s] = i;
    secOfItem[i] = s < 0 ? 0 : s;
  }
  nSections = s + 1;
  screenBuilt = 1;
}
static int secEnd(int s) { return s + 1 < nSections ? secIni[s + 1] : AJ_N_SCREEN; }

// Defined further below, next to the row drawing; declared here because
// reading the file and key handling come earlier in the file.
static int  nValues(int op);
// Defined next to the file reading, well below; declared here because
// the "where the + saves" setter writes immediately and comes before it.
static void write_out(void);
static void applyLang(int op);
// Seconds remaining before the subtitle search is redone. Declared here, and
// not next to applyLang, because settings_update reads it and comes BEFORE it in the
// file. See the comment in applyLang.
static float subtitleWait;

// Value of each option. For OP_CHOICE it is the index; for OP_NUMBER it is the number
// itself. Every option not named here is born at 0: the first value of its list, which for
// a switch is ON.
static int value[AJ_N] = {
  // AUDIO IN THE ORIGINAL BY DEFAULT (LANG_OPC_ORIGINAL, the LAST item of
  // OPTIONS_COD in langs.c — it sits at the end because this file saves the
  // option INDEX, and inserting in the middle reinterprets an already saved ajustes.txt).
  // Owner's request: "what I want as default is to play the audio in the
  // original language". Before it was 0 = "Da conta", and an account with "Portugues"
  // saved made the app jump to the dub with nobody having asked for it on that
  // film. ONLY APPLIES TO A NEW INSTALL: the file beats the default.
  [AJ_AUD_LANGUAGE] = LANG_OPC_ORIGINAL,
  [AJ_SOURCE_MANUAL] = 1,       /* choose the source when playing: off */
  [AJ_SOURCE_REFILL] = 2,       /* other sources if it fails: up to 2 (it was 7 until 1.4.3) */
  [AJ_HERO_ART_DIF] = 1,        /* different artwork: off (same photo as the card, 19/09) */
  [AJ_ROW_LIMIT] = ROW_LIMIT_DEFAULT,   /* 7, the owner's request (mirror of rows.c) */
  [AJ_RAIL_MODERN] = 1,
  // OFF by default: the poster already carries the title printed in the art, and repeating
  // the name right below is the same information twice taking up row height.
  [AJ_LABELS] = 1,
  [AJ_HIDE_NLANC] = 1,
  [AJ_DET_BLUR_NOT_WATCHED] = 1,
  [AJ_DET_VEIL] = 100,          /* title background dimming: full vignette */
  [AJ_EXPAND_DELAY] = 3,
  [AJ_PROF] = 1,                /* depth effect: off, the most expensive one to draw */
  [AJ_WIDTH_DP] = 126,          /* the web app's size */
  [AJ_RADIUS_DP] = 12,
  [AJ_QUALITY_IMG] = 1,         /* 0 Low, 1 Default, 2 High */
  // 1 = English. The default is NOT the package owner's: whoever installs comes from
  // the public release, and an interface in Portuguese without having chosen it is
  // worse than one in English without having chosen it.
  [AJ_LANG] = 1,
  [AJ_SAVED_DEST] = 1,          /* where the + saves: Trakt watchlist (see V_SAVED) */
  [AJ_SEND_AUTO] = 1,           /* automatic log sending: off */
  // TMDB and MDBList are ON from the factory: enrichment has always run here, and
  // being born off would remove data the person already sees. The account's choice
  // still rules when the key arrives in the blob.
  [AJ_PROT_DELAY] = 3,          /* screensaver: after 5 min */
  [AJ_PROT_SWAP] = 1,           /* change picture every 20 s */
  [AJ_CARD_SIZE] = 1,           /* medium */
  [AJ_RECAP] = 2,               /* after two weeks */
  [AJ_SUB_HDR] = 1,             /* dimmer subtitles on HDR: off */
  [AJ_LIVE] = 1,                /* Live TV: off (Roro, 2027-01-01) */
  [AJ_NORD_ALL] = 1,            /* everything through NordVPN: off until somebody asks for it */
};

// Request to open the addon list, read and zeroed by app.c. The screen is not
// opened from here because it is app.c that switches screens — settings.c does not know the
// other screens, and gaining that dependency now would be the start of a knot.
static int askedAddons;
int settings_asked_addons(void) { int v = askedAddons; askedAddons = 0; return v; }
static int askedPlugins;
int settings_asked_plugins(void) { int v = askedPlugins; askedPlugins = 0; return v; }
static int askedSwapProfile;
int settings_asked_swap_profile(void) {
  int v = askedSwapProfile; askedSwapProfile = 0; return v;
}
static int askedDiagnostics;
int settings_asked_diagnostics(void) { int v = askedDiagnostics; askedDiagnostics = 0; return v; }
static int askedSpeed;
int settings_asked_speed(void) { int v = askedSpeed; askedSpeed = 0; return v; }

// FOCUS IS A SCREEN[] ITEM. `focusOp` is the option in it, which is what the rest of
// the file reads (help, effect, preview, actions). Only focus_on() writes them, and so
// the two never disagree.
static int focusItem = 0;
static int focusOp = -1;
// Request from the news card ("Experimentar a cor viva"): the next
// opening lands on the colour row, inside Aparencia (see settings_start).
static int openInColor;
void settings_open_in_color(void) { openInColor = 1; }
int  settings_option_em_focus(void) { return focusOp; }
static int secCurrent;
static int livePage(void) { return SCREEN[secIni[secCurrent]].icon && !strcmp(SCREEN[secIni[secCurrent]].icon, "aj_tv"); }
// Category shown in the list. With focus on the index it is the category focused
// there; with focus on the list, the item's.
static int secCurrent = 0;
// 1 = focus is on the category tabs above the content.
static int focusIndex = 1;
int settings_focus_no_index(void) { return focusIndex; }
// ACTIONS THAT ERASE require OK TWICE: the first arms, any other
// key disarms. "Sair da conta" erases the session, addons and progress of this TV (one
// wrong OK cost a new QR login); removing the Stalker portal or
// Xtream erases a credential that was typed letter by letter on the D-pad.
// `quitArmed` stores WHICH row is armed (0 = none; none of the three
// is option 0 of the enum).
static int quitArmed;
static int asksConfirmation(int op) {
  return op == AJ_QUIT || op == AJ_STALKER_CLEAR || op == AJ_XTREAM_CLEAR;
}

// --- "Ordenar e ativar fileiras" (Order and enable rows) sheet --------------------------
// A modal inside this screen, and not a new screen: it is app.c that switches screens and
// settings.c does not know the other screens (the same reason recorded in
// settings_asked_addons). A sheet here asks nothing of app.c.
#define AJ_ROW_FIELDS 4          // nome/mover, estado, card, tamanho
static int rowIsOpen;
static int rowFocus;
static int rowField;
// 0 = nothing in hand, 1 = row in hand, 2 = addon BLOCK in hand.
// The block is the set of contiguous rows of the same addon — moving the whole
// block is the "move all at once" the person asks for when there are 60 rows from 5
// addons and they want to raise "o Xperience" without raising each of its catalogues.
static int rowTook;
static int rowTookOf;           // where it came from, so Back can cancel
// Numbers and the colour gallery keep arrow adjustment after the OK.
// Other choices open a modal list; switches toggle on OK.
static int emEdition;
static int choiceIsOpen, choiceOp, choiceFocus, choiceTop;
static int favoritesIsOpen, favoritesFocus, favoritesTop, favoritesTemp;
static int styleIsOpen, styleFocus;   // SUBTITLE STYLE sheet
static int sheetOn;                   // the sheet on screen, also while it leaves (sheetDraw); 0 = none
static float sheetA;
// SETTINGS SEARCH (1.6.22, Nuvio Legacy 2.0's "Settings search", Roro 10/12).
// A magnifier at the top of the categories column; OK opens the TV's own
// keyboard (field.c, so LG voice typing works too) and the results sheet
// lists every option whose name, help sentence or category has all the typed
// words, in Portuguese or English. OK on a result jumps to that row.
static int focusSearch, fieldSearch, searchIsOpen, searchFocus, searchTop, searchN;
static int searchOps[512];
static char searchTxt[FIELD_MAX + 1];
static int rowTop;              // first drawn line (scroll)
// A ONE-column list does not need focus.h: the column memory it exists to
// solve has nothing to remember here, and the raw index makes
// "skip the section header" a sum instead of a map of rows.
static float animItem[AJ_N_SCREEN];
static float scrollY = 0.0f;
// A row leaving through the top fades before it meets the clip.
static float topFade(float y) {
  return anim_clamp((y - (AJ_TOP - 70.0f)) / 60.0f, 0.0f, 1.0f);
}
// Speed of the scroll's 2nd-order spring (anim_spring2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f;
static float pageA = 1.0f;   // category page entrance (0..1)
// WHOLE PAGES, NOT ROWS FILLING IN (Roro, 1.5.35: "you can tell by how the rows
// get generated instead of being there"). Text is rasterized at most a few
// lines per frame (text.c), so a new category, or the info column for a newly
// focused option, used to fill in line by line. Now a new page or info block
// is drawn INVISIBLY (group opacity 0, with a raster boost) until a frame in
// which none of its lines was refused, and only then fades in. If the text was
// already cached it is ready on the first frame and nothing waits.
static int pageReady = 1;
static Uint32 pageSince;
static int infoKey = -999999, infoReady = 1;
static Uint32 infoSince, infoReadyEm;
#define AJ_WARMS_MAX_MS 300u
static int quit = 0;

static int is_on(int op)  { return value[op] == 0; }

int settings_animations_reduced(void) { return value[AJ_ANIM] == 1; }
// Read ONCE, at window creation, before any drawing: changing this
// with the app open does not resize the surface. See main.c.
int settings_4k(void)                  { return value[AJ_RESOLUTION] == 1; }
int settings_pause_overlay(void)       { return is_on(AJ_PAUSE_OVERLAY); }
int settings_source_manual(void)        { return is_on(AJ_SOURCE_MANUAL); }
int settings_source_first(void)      { return value[AJ_SOURCE_AUTO] == 1; }
int settings_hide_bad_sources(void)  { return is_on(AJ_HIDE_BAD); }
int settings_source_refill(void) {
  int v = value[AJ_SOURCE_REFILL];
  return v < 0 ? 0 : v > 3 ? 3 : v;     // hand-edited file: inside the table
}
int settings_lang_english(void)       { return value[AJ_LANG] == 1; }
int settings_source_app(void)           { return value[AJ_SOURCE_APP]; }
// 1.6 design rows. V_ON: 0 = Ligado. V_STYLE16: 0 = "1.6".
int settings_style16(void)          { return value[AJ_STYLE16] == 0; }
int settings_titles_condensed(void) { return value[AJ_SOURCE_TITLES] == 1; }
int settings_focus_glow(void)       { return value[AJ_FOCUS_GLOW] == 0; }
int settings_focus_darkens(void)     { return value[AJ_FOCUS_DARKENS] == 0; }
int settings_bg_oled(void)        { return value[AJ_BG_OLED] == 0; }
int settings_bar_right(void)     { return value[AJ_BAR_RIGHT] == 0; }
// With one row at a time these two are part of the layout: their rows are only
// there in the older ones, and an "Off" from then would have no way back.
int settings_ep_thin(void)          { return value[AJ_EP_THIN] == 0 || settings_one_row(); }
int settings_page_tabs(void)       { return value[AJ_PAGE_TABS] == 0 || settings_one_row(); }
int settings_subtitle_hdr_smooth(void) { return value[AJ_SUB_HDR] == 0; }
int settings_subtitle_catch_up(void) { return value[AJ_SUB_CATCH] == 0; }
int settings_server_check(void)     { return is_on(AJ_SERVERS); }
int settings_nord_all(void)         { return is_on(AJ_NORD_ALL); }
int settings_subtitle_normal_case(void) { return value[AJ_SUB_CAPS] == 0; }
int settings_controls_hdr(void)     { return value[AJ_CTRL_HDR] == 0; }
int settings_art_slides(void)       { return value[AJ_ART_SLIDE] == 0 && !settings_animations_reduced(); }
int settings_art_drift(void)        { return value[AJ_ART_DRIFT] == 0 && !settings_animations_reduced(); }
int settings_ready_line(void)       { return value[AJ_READY_LINE] == 0; }
int settings_watched_dim(void)      { return value[AJ_WATCHED_DIM] == 0; }
int settings_quiet_badges(void)     { return value[AJ_QUIET_BADGES] == 0; }
int settings_ep_spotlight(void)     { return value[AJ_EP_SPOTLIGHT] == 0; }
// 2.0. The layout ones only make sense on top of the modern look.
int settings_one_row(void)      { return value[AJ_ONE_ROW] == 0 && settings_style16(); }
// How much taller than 2.0.0's 276 px its cards are.
float settings_one_lift(void) {
  static const float L[] = { 0.0f, 54.0f, 100.0f };
  int i = value[AJ_CARD_SIZE];
  return L[i >= 0 && i < 3 ? i : 1];
}
int settings_tonight(void)      { return value[AJ_TONIGHT] == 0; }
int settings_three_places(void) { return value[AJ_THREE_PLACES] == 0; }
int settings_corner(void)       { return value[AJ_CORNER] == 0; }
int settings_opening(void)          { return value[AJ_OPENING]; }
int settings_eyes(void)             { return value[AJ_EYES]; }
int settings_player_light(void)     { return value[AJ_PLAYER_LOOK] == 0; }
int settings_player_color(void)     { return value[AJ_PLAYER_COLOR]; }
int settings_scene_cast(void)       { return is_on(AJ_SCENE_CAST); }
int settings_recap(void)            { return value[AJ_RECAP]; }
int settings_known_from(void)       { return is_on(AJ_KNOWN_FROM); }
int settings_live_tv(void)          { return is_on(AJ_LIVE); }
int settings_live_wait(void)        { return value[AJ_LIVE_START] == 1; }
int settings_live_numbers(void)     { return is_on(AJ_LIVE_NUMBERS); }

// THE PRESET behind "Estilo da interface". It writes the rows that make the
// 1.6 look (or bring back the old one) in one go; every row stays editable
// afterwards. Poster shape and the Continue watching card are part of it
// because they are most of what the Home "looks like".
static void applyPreset16(int classic) {
  value[AJ_STYLE16]      = classic ? 1 : 0;
  value[AJ_SOURCE_TITLES] = classic ? 1 : 0;
  value[AJ_FOCUS_GLOW]   = classic ? 1 : 0;
  value[AJ_FOCUS_DARKENS] = classic ? 1 : 0;
  value[AJ_BG_OLED]    = classic ? 1 : 0;
  value[AJ_BAR_RIGHT] = classic ? 1 : 0;
  value[AJ_EP_THIN]      = classic ? 1 : 0;
  value[AJ_PAGE_TABS]   = classic ? 1 : 0;
  value[AJ_LANDSCAPE]     = classic ? 0 : 1;   /* 0 = landscape posters */
  value[AJ_CW_STYLE]     = classic ? 0 : 1;   /* 1 = wide card */
  txt_set_editorial(classic);
  live_color_bg_oled(!classic);
}

// "Interface style": 2.0 is the 1.6 look plus its own layout and color. The other
// two take the 2.0 rows off again. White was the accent nobody chose, so on 2.0
// it follows the picture; a color someone picked stays.
static void applyPreset20(int style) {
  int on = style == 0;
  applyPreset16(style == 2);
  value[AJ_STYLE20]      = style;
  value[AJ_COLOR]        = on ? 1 : 0;
  value[AJ_COLOR_FROM]   = 0;
  value[AJ_ONE_ROW]      = on ? 0 : 1;
  value[AJ_TONIGHT]      = on ? 0 : 1;
  value[AJ_THREE_PLACES] = on ? 0 : 1;
  value[AJ_EYES]         = on ? EYES_ALL : EYES_OFF;
  value[AJ_PLAYER_LOOK]  = on ? 0 : 1;
  if (on && value[AJ_THEME] == 0) value[AJ_THEME] = AJ_THEME_IMMERSIVE;
}

// 1 = the chosen theme is the immersive dynamic one, which only exists on this TV.
static int themeDynamic(void) {
  return value[AJ_THEME] == AJ_THEME_IMMERSIVE;
}
int settings_color_live(void) {
  int i = value[AJ_THEME], fixed;
  if (value[AJ_COLOR] <= 0) return themeDynamic() ? LIVE_COLOR_SIMPLE : LIVE_COLOR_OFF;
  fixed = value[AJ_COLOR_FROM] == 1 && !themeDynamic() && i >= 0 && i < AJ_N_THEMES;
  { float c[3] = { 1, 1, 1 };
    if (fixed) { c[0] = THEME_ACCENT[i].r; c[1] = THEME_ACCENT[i].g; c[2] = THEME_ACCENT[i].b; }
    live_color_tint(value[AJ_COLOR] == 1 ? 0.5f : 1.0f, fixed ? c : NULL); }
  return LIVE_COLOR_IMMERSIVE;
}
int settings_color_logo(void) { return themeDynamic(); }

// FOCUS RING colour. See THEME_ACCENT: a theme here is only this.
//
// With the dynamic theme, the colour is the one live_color_frame already computed for THIS
// frame (the main loop animates once; here it is only copied). ~43 files
// call this function, several times per frame: no computation lives here.
void settings_accent(float *r, float *g, float *b) {
  int i = value[AJ_THEME];
  if (themeDynamic()) { live_color_accent(r, g, b); return; }
  if (i < 0 || i >= AJ_N_THEMES) i = 0;   // file from another version: blank
  if (r) *r = THEME_ACCENT[i].r;
  if (g) *g = THEME_ACCENT[i].g;
  if (b) *b = THEME_ACCENT[i].b;
}

#define ACCENT_LIGHT 0.62f
float settings_accent_ink(float *r, float *g, float *b) {
  float cr, cg, cb, lum;
  settings_accent(&cr, &cg, &cb);
  if (r) *r = cr;
  if (g) *g = cg;
  if (b) *b = cb;
  lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
  // LIGHT accents take dark ink: white, graphite, gold, jade, arctic blue, rose
  // gold, amber, emerald. White text on them has 1.1 to 2.4:1 of contrast (WCAG
  // asks 3:1 of large text) and dark has 7.8:1 or more. Crimson, ocean, violet
  // and rose keep white. It was "white over any colour" (cutoff 0.88), and the
  // text on a yellow row could not be read (Roro's TV, 2026-12-22).
  // The immersive accent is capped for white ink (live_color.c), so it always
  // falls on the white side.
  return lum > ACCENT_LIGHT ? 0.067f : 1.0f;
}
// THE ACCENT AS TEXT over the dark art: lifted until it can be read, and only
// swapped once the live color has settled — the text cache is keyed by color, and
// a color that moves every frame would raster the same line every frame.
void settings_accent_text(int *r, int *g, int *b) {
  static float before[3] = { -1, -1, -1 };
  static int ink[3] = { 255, 255, 255 };
  float c[3], lum, k;
  int i, still;
  settings_accent(&c[0], &c[1], &c[2]);
  still = fabsf(c[0] - before[0]) + fabsf(c[1] - before[1]) + fabsf(c[2] - before[2]) < 0.004f;
  if (still || before[0] < 0.0f) {
    lum = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    k = lum < 0.60f ? (0.60f - lum) / (1.0f - lum) : 0.0f;
    for (i = 0; i < 3; i++) ink[i] = (int)((c[i] + (1.0f - c[i]) * k) * 255.0f + 0.5f);
  }
  for (i = 0; i < 3; i++) before[i] = c[i];
  *r = ink[0]; *g = ink[1]; *b = ink[2];
}
// The ink over an accent that was DIMMED (a chosen tab without the focus): gold
// at 60% is already a dark mustard, and dark text over it disappears.
int settings_ink_on(float r, float g, float b) {
  return 0.2126f * r + 0.7152f * g + 0.0722f * b > 0.52f ? 20 : 255;
}
int settings_ink_focus(void)  { return settings_accent_ink(NULL, NULL, NULL) > 0.5f ? 255 : 20; }
// Secondary over a coloured accent: 238, not 225 — at 3 m, over pink, 225
// already read as grey (owner, 21/09/2026).
int settings_ink_focus2(void) { return settings_accent_ink(NULL, NULL, NULL) > 0.5f ? 238 : 60; }

// `collapseSidebar: modernSidebar ? false : Boolean(collapseSidebar)` — the modern
// bar TURNS OFF collapsing, and not the other way round. Copied from
// normalizeLayoutPreferences so as not to invent precedence.
int settings_rail_modern(void)        { return is_on(AJ_RAIL_MODERN); }
int settings_rail_collapsed(void)      { return settings_rail_modern() ? 0 : is_on(AJ_RAIL); }
int settings_rail_modern_blur(void)   { return is_on(AJ_RAIL_BLUR); }
// One row at a time IS the spotlight's picture with a row under it: with the
// spotlight off, half of that Home was black (Roro's settings review).
int settings_hero_on(void)         { return is_on(AJ_HERO) || settings_one_row(); }
int settings_hero_full(void)          { return is_on(AJ_HERO_FULL); }
int settings_hero_art_different(void) { return is_on(AJ_HERO_ART_DIF); }
int settings_hero_source(void) {
  int v = value[AJ_HERO_BG];
  return v >= 0 && v < (int)(sizeof V_HERO_SOURCE / sizeof *V_HERO_SOURCE) ? v : 0;
}
int settings_tex_mb(void) {
  int i = value[AJ_TEX_MB];
  return (i >= 0 && i < 7) ? TEX_MB_OF[i] : 0;
}
int settings_posters_landscape(void)   { return is_on(AJ_LANDSCAPE); }


int settings_labels_poster(void)      { return is_on(AJ_LABELS); }
int settings_suffix_kind(void)         { return is_on(AJ_SUFFIX_KIND); }
int settings_hide_not_released(void){ return is_on(AJ_HIDE_NLANC); }
// The catalogue order blob (platform home_catalog_shared) carries this same
// option, separate from the profile's settings blob. Own setter because it only applies
// when the key EXISTS there: absent is not `false`, it is "keep what is on the TV".
void settings_set_hide_not_released(int on) {
  value[AJ_HIDE_NLANC] = on ? 0 : 1;
}
// 1 = the "+" also publishes to the Trakt watchlist. The LOCAL list is written in
// both cases; see the note of V_SAVED and the opening note of saved.h.
int settings_saved_no_trakt(void)     { return value[AJ_SAVED_DEST] == AJ_SAVED_TRAKT; }
int settings_saved_no_simkl(void)     { return value[AJ_SAVED_DEST] == AJ_SAVED_SIMKL; }
// Setter for the first-time explainer (saved_intro.c), which asks this
// question before the person reaches Ajustes. Saves immediately: whoever answered and
// turned off the TV must not be asked again.
void settings_set_saved_no_trakt(int noTrakt) {
  value[AJ_SAVED_DEST] = noTrakt ? 1 : 0;
  write_out();
}
int settings_data_complete(void)       { return is_on(AJ_DET_DATA_FULL); }
float settings_detail_veil(void)       { int v = value[AJ_DET_VEIL]; return (v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f; }
int   settings_trailer_auto(void)      { return is_on(AJ_DET_TRAILER_AUTO); }
int   settings_trailer_hero(void)      { return is_on(AJ_HERO_TRAILER); }
float settings_trailer_zoom(void)      { static const float z[] = { 1.34f, 1.15f, 1.55f, 1.0f }; int v = value[AJ_TRAILER_ASPECT]; return (v >= 0 && v < 4) ? z[v] : 1.34f; }
// Trailer definition ceiling: 0 = the highest available.
int   settings_trailer_quality(void) { static const int t[] = { 0, 1080, 720, 480 }; int v = value[AJ_TRAILER_WHICH]; return (v >= 0 && v < 4) ? t[v] : 0; }
// Trailer source: the TRF_* of trailer_source.h. Outside the list it reads Automatico.
int   settings_trailer_source(void)     { int v = value[AJ_TRAILER_SOURCE]; return (v >= 0 && v < AJ_N_TRAIL_SOURCES) ? v : 0; }
int  settings_send_auto(void)         { return is_on(AJ_SEND_AUTO); }
void settings_sync_rating(void) {
  value[AJ_RATING_MAX] = restriction_limit();
  value[AJ_BINGE] = queue_binge() ? 0 : 1;
}
void settings_set_send_auto(int on) { value[AJ_SEND_AUTO] = on ? 0 : 1; write_out(); }
// HIGHLIGHT ART CHOSEN BY THE DIAGNOSTICS, and only after the person sees the
// proposal on screen and presses OK on the button (diagnostics.c): never on its own. Both
// settings are local (see onlyOfThisDevice), so there is no account blob to
// notify. `fonte` is the ARTEHERO_* index of V_HERO_SOURCE; out of range it stays.
void settings_set_highlight(int source2, int different) {
  if (source2 >= 0 && source2 < (int)(sizeof V_HERO_SOURCE / sizeof *V_HERO_SOURCE))
    value[AJ_HERO_BG] = source2;
  value[AJ_HERO_ART_DIF] = different ? 0 : 1;
  write_out();
}
int settings_ratings_home(void)          { return value[AJ_RATINGS_HOME] == 0; }
int settings_local_discover(void)     { return value[AJ_DISCOVER]; }
int settings_discover_in_search(void)  { return value[AJ_DISCOVER] == 0; }
int settings_menu_discover(void)      { return is_on(AJ_MENU_DISCOVER); }

// "Show Continue Watching" was a switch until the settings review, beside the same
// choice in Edit Home rows. Who had it off keeps the row off: true once, for home.c to
// hide the row there (row_hide).
int settings_cw_was_off(void) {
  if (is_on(AJ_CW_ON)) return 0;
  value[AJ_CW_ON] = 0;
  write_out();
  return 1;
}
int settings_cw_ok_plays(void)          { return value[AJ_CW_OK] == 0; }
int settings_cw_style(void)           { return value[AJ_CW_STYLE]; }
int settings_cw_source(void)            { return value[AJ_CW_SOURCE]; }
int settings_cw_thumb_episode(void)   { return is_on(AJ_CW_THUMB); }
int settings_cw_show_not_shown(void)  { return is_on(AJ_CW_NOT_SHOWN); }
int settings_cw_order(void)            { return value[AJ_CW_ORDER]; }

int settings_blur_not_watched(void) { return is_on(AJ_DET_BLUR_NOT_WATCHED); }

int   settings_expand_poster(void)   { return is_on(AJ_EXPAND); }
float settings_expand_poster_delay(void) { return (float)value[AJ_EXPAND_DELAY]; }
int   settings_trailer_poster(void)    { return is_on(AJ_TRAILER_POSTER) && is_on(AJ_EXPAND); }
void  settings_set_trailer_poster(int on) { value[AJ_TRAILER_POSTER] = on ? 0 : 1; write_out(); }
int   settings_next_auto(void)      { return is_on(AJ_NEXT_AUTO); }
int   settings_next_card(void)      { return NEXT_CARD_OF[value[AJ_NEXT_CARD] & 3]; }
int   settings_own_player(void) {
  // It ended the app twice while a film was starting: off, and the row says why.
  if (is_on(AJ_OWN_PLAYER) && film_cut_short()) { value[AJ_OWN_PLAYER] = 1; write_out(); }
  return is_on(AJ_OWN_PLAYER);
}
int   settings_screensaver_minutes(void) {
  int v = value[AJ_PROT_DELAY];
  return v >= 0 && v < 7 ? PROT_MIN_OF[v] : 5;
}
int   settings_screensaver_source(void)    { return value[AJ_PROT_SOURCE]; }
int   settings_screensaver_swap_s(void) {
  int v = value[AJ_PROT_SWAP];
  return v >= 0 && v < 4 ? PROT_SWAP_OF[v] : 20;
}
int   settings_screensaver_clock(void)  { return value[AJ_PROT_CLOCK]; }
int   settings_screensaver_info(void)     { return is_on(AJ_PROT_INFO); }
int   settings_availability(void)   { return is_on(AJ_AVAILABLE); }
int   settings_ratings_chart_imdb(void) { return value[AJ_RATINGS_CHART] == 0; }
int   settings_hero_rotation(void) { return is_on(AJ_HERO_ROTATION); }
int   settings_border_focus(void) { return is_on(AJ_BORDER_FOCUS); }

int   settings_depth(void)      { return is_on(AJ_PROF); }

int   settings_width_poster_dp(void) { return value[AJ_WIDTH_DP]; }
int   settings_radius_poster_dp(void)    { return value[AJ_RADIUS_DP]; }
// 0 low, 1 default, 2 high. The consumers are tex_cache (decoding ceiling)
// and artehero (which url to ask for the full-screen art).
int   settings_quality_image(void)  { return value[AJ_QUALITY_IMG]; }
// dpToPx = 2 in buildModernHomeSizingStyle. 12dp -> 24px, which is the measured radius.
float settings_radius_poster_px(void)    { return (float)value[AJ_RADIUS_DP] * 2.0f; }

// The content keeps a 104 px inset; the top navigation floats over it.
float settings_content_x(void) {
  return settings_rail_width_pinned() + NV_CONTENT_PAD;
}
float settings_rail_width_pinned(void) {
  return 0.0f;
}
void settings_area_content(float padLeft, float padDir, float *x, float *w) {
  float x0 = settings_rail_width_pinned() + padLeft;
  if (x) *x = x0;
  if (w) *w = NV_SCREEN_W - padDir - x0;
}
const char *settings_quality(void)   { return V_QUALITY[value[AJ_QUALITY]]; }

// --- Integracoes ------------------------------------------------------------
//
// TMDB: each option holds on its own, but the CONSUMER should only read
// `ajustes_tmdb_*` AFTER the gate — `desc_key_tmdb()` returns "" when
// settings_tmdb_on() is 0, and without a key no request to TMDB goes out. Even
// so the accessors already return 0 with the master off, so whoever uses them
// does not have to remember the second question.
int settings_tmdb_on(void)         { return is_on(AJ_TMDB_ON); }
// Code in the TMDB API format ("pt-BR", "en-US"). "Da interface" (0)
// follows the app's language, which is the behaviour desc_tmdb_lang() has
// always had.
const char *settings_tmdb_lang(void) {
  static const char *L[] = {
    NULL, "pt-BR", "en-US", "es-ES", "fr-FR", "de-DE", "it-IT", "pt-PT",
    "ja-JP", "ko-KR", "zh-CN"
  };
  int v = value[AJ_TMDB_LANG];
  if (v < 0 || v >= (int)(sizeof L / sizeof *L)) v = 0;
  // "Da interface" resolves HERE, at query time, and not at save time:
  // switching the app's language must be reflected without touching this setting.
  if (!L[v]) return settings_lang_english() ? "en-US" : "pt-BR";
  return L[v];
}
#define TMDB_USES(op) (is_on(AJ_TMDB_ON) && is_on(op))
int settings_tmdb_art(void)           { return TMDB_USES(AJ_TMDB_ART); }
int settings_tmdb_basic(void)         { return TMDB_USES(AJ_TMDB_BASIC); }

int settings_mdblist_on(void)      { return is_on(AJ_MDB_ON); }
// `fonte` is an ExSource from extras.h (its order, not the order of the rows here).
// It does NOT combine with the master on purpose: the master cuts the QUERY to mdbList,
// and the Trakt/IMDb ratings the app has of its own accord (with no key at all)
// are not mdbList data — hiding them along with it would punish the user for what
// another service does. Each show_* still holds over its own source.
int settings_mdblist_source(int source2) {
  static const int OP[] = {
    AJ_MDB_TRAKT, AJ_MDB_IMDB, AJ_MDB_TMDB, AJ_MDB_TOMATOES,
    AJ_MDB_AUDIENCE, AJ_MDB_META, AJ_MDB_LETTER
  };
  if (source2 < 0 || source2 >= (int)(sizeof OP / sizeof *OP)) return 0;
  return is_on(OP[source2]);
}

// Where the settings live. Up to the previous version nothing was saved: changing an
// option only held while the app was open, and coming back later showed everything
// at default — which makes the whole screen look decorative.
static char dirSettings[512];


// LITERAL values that the web app writes in the options that are not boolean. The
// order matches, one by one, that of the corresponding labels vector — and that
// correspondence is the contract: touching one vector without the other silently swaps
// the person's setting. All checked in the web app's code.
static const char *W_DISCOVER[] = { "in_search", "in_sidebar", "off", NULL };
static const char *W_RATINGS[]     = { "SHOW_ALL", "HIDE_ALL", NULL };
static const char *W_CW[]        = { "card", "wide", "poster", NULL };
static const char *W_CW_ORDER[]  = { "default", "streaming_style", "split_upcoming", NULL };
// `tmdb_language` arrives from the account already cut to the BASE ("pt", "en" — see
// normalizeTmdbLanguageForAndroid on the web). Positional with V_TMDB_LANG: "pt"
// becomes Portugues (Brasil), and pt-PT is unreachable through the blob — it stays as a
// local choice only. Index 0 is a sentinel: the account always sends a
// real language, and a language the list does not have (say "nl") keeps the current
// value instead of inventing one.
static const char *W_TMDB_LANG[] = {
  "interface", "pt", "en", "es", "fr", "de", "it", "pt-pt", "ja", "ko", "zh",
  NULL
};

// `heroSectionEnabled` -> `hero_section_enabled`. A sequence of capitals
// counts as a single word (`homeImdbRatingsVisibility` ->
// `home_imdb_ratings_visibility`, and not `home_i_m_d_b_...`).
static void camelToSnake(const char *src, char *dst, size_t size) {
  size_t w = 0;
  int i;
  for (i = 0; src[i] && w + 2 < size; i++) {
    int high = src[i] >= 'A' && src[i] <= 'Z';
    if (high && w > 0) {
      int prevLow = src[i - 1] >= 'a' && src[i - 1] <= 'z';
      int prevDigit = src[i - 1] >= '0' && src[i - 1] <= '9';
      int nextLow = src[i + 1] >= 'a' && src[i + 1] <= 'z';
      if (prevLow || prevDigit || nextLow) dst[w++] = '_';
    }
    dst[w++] = high ? (char)(src[i] - 'A' + 'a') : src[i];
  }
  dst[w] = 0;
}

static int sameNoBox(const char *a, const char *b) {
  for (; *a && *b; a++, b++) {
    char x = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
    char y = (*b >= 'A' && *b <= 'Z') ? (char)(*b - 'A' + 'a') : *b;
    if (x != y) return 1;
  }
  return *a || *b;   // 0 when equal, like strcmp
}

static const char *const *literalsOf(int op) {
  switch (op) {
    case AJ_DISCOVER:  return W_DISCOVER;
    case AJ_RATINGS_HOME: return W_RATINGS;
    // AJ_CW_SOURCE HAS NO WEB LITERALS, and used to return W_CW ("card", "wide",
    // "poster") — a copy of the line below. It did not bite because the key is local
    // (cwFonteLocal is never in the blob) and onlyOfThisDevice blocks it on
    // upload; but with "Simkl" at index 3 a blob with "cw_fonte_local":
    // "poster" would become Simkl. With no literals, unknown text is "kept".
    case AJ_CW_STYLE:  return W_CW;
    case AJ_CW_ORDER:   return W_CW_ORDER;
    case AJ_TMDB_LANG: return W_TMDB_LANG;
    case AJ_THEME:       return W_THEME;
    default:            return NULL;
  }
}

static int limits2(int op, int v) {
  const Option *o = &OPTIONS[op];
  if (o->kind == OP_CHOICE) return (v >= 0 && v < nValues(op)) ? v : value[op];
  if (o->kind == OP_NUMBER)  return v < o->min ? o->min : (v > o->max ? o->max : v);
  return value[op];
}

void settings_dir(const char *dir) {
  FILE *f;
  char path_str[600], line[96];
  if (!dir || !*dir) return;
  snprintf(dirSettings, sizeof dirSettings, "%s", dir);
  // BEFORE THE LOOP, and not only at the end (#129): limits2() checks the two language
  // rows against nValues() -> nLanguage, and what fills nLanguage is this
  // call. At startup it had not run yet: the list had "1 value",
  // "legendaIdioma 3" was refused as out of range and the subtitle went back to
  // "Da conta". What saved it was main.c's SECOND read — and the Tizen
  // migration right below writes in the middle of the first, taking the default to disk.
  labelsOfLang();
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dirSettings);
  lang_favorites_set(-1);
  f = fopen(path_str, "r");
  // FIRST START ON 1.6: a fresh install, or an ajustes.txt written before 1.6
  // (no "estilo16Local"), gets the 1.6 preset once. After that the file rules.
  if (!f) { applyPreset20(0); return; }
  int sawStyle16 = 0, saw161 = 0, sawTabs = 0, saw20 = 0, sawEyes = 0, sawPlayer = 0;
  while (fgets(line, sizeof line, f)) {
    char key2[64]; int v, i;
    if (sscanf(line, "%63s %d", key2, &v) != 2) continue;
    if (!strcmp(key2, "estilo16Local")) sawStyle16 = 1;
    if (!strcmp(key2, "barraDireitaLocal")) saw161 = 1;
    if (!strcmp(key2, "paginaAbasLocal")) sawTabs = 1;
    if (!strcmp(key2, "style20Local")) saw20 = 1;
    if (!strcmp(key2, "eyesLocal")) sawEyes = 1;
    if (!strcmp(key2, "playerLookLocal")) sawPlayer = 1;
    if (!strcmp(key2, "legendaFavoritos")) {
      lang_favorites_set(v);
      continue;
    }
    // Migration of the old list: 6 was fanart.tv, 7 was Anime. The new key
    // avoids reconverting Anime on later reads.
    if (!strcmp(key2, "heroFundoLocal")) {
      value[AJ_HERO_BG] = v == 7 ? HERO_ART_ANIME :
                              v == 6 ? HERO_ART_AUTO : limits2(AJ_HERO_BG, v);
      continue;
    }
    for (i = 0; i < AJ_N; i++) {
      if (!KEY[i] || strcmp(KEY[i], key2)) continue;
      if (OPTIONS[i].kind == OP_READ || OPTIONS[i].kind == OP_ACTION) continue;
      // A value out of range (file from another version, or hand-edited) falls to the
      // default instead of indexing outside the vector.
      // Earlier versions had four dynamic options (12..15). All
      // move to the single current dynamic option, without falling to White.
      if (i == AJ_THEME && v >= AJ_N_THEMES && v <= AJ_N_THEMES + 3)
        v = AJ_THEME_IMMERSIVE;
      value[i] = limits2(i, v);
      break;
    }
  }
  fclose(f);
  if (!sawStyle16) {
    applyPreset16(0);
    write_out();
    sync_protect_settings_local();
  } else {
    // 1.6.1 rows follow the style the TV already uses (Classic stays Classic).
    if (!saw161) {
      value[AJ_BAR_RIGHT] = value[AJ_EP_THIN] = value[AJ_STYLE16] ? 1 : 0;
      write_out();
    }
    if (!sawTabs) { value[AJ_PAGE_TABS] = value[AJ_STYLE16] ? 1 : 0; write_out(); }
    txt_set_editorial(value[AJ_SOURCE_TITLES] == 1);
    live_color_bg_oled(value[AJ_BG_OLED] == 0);
  }
  // First start of 2.0 on a TV that already had the app: the new layout and color
  // come on, and everything the person had set by hand stays. Someone who had
  // gone back to Classic stays there.
  if (!saw20) {
    int classic = value[AJ_STYLE16] == 1;
    value[AJ_STYLE20] = classic ? 2 : 0;
    value[AJ_COLOR] = classic ? 0 : themeDynamic() ? 2 : 1;
    value[AJ_COLOR_FROM] = 0;
    value[AJ_ONE_ROW] = value[AJ_TONIGHT] = value[AJ_THREE_PLACES] = classic ? 1 : 0;
    if (!classic && value[AJ_THEME] == 0) value[AJ_THEME] = AJ_THEME_IMMERSIVE;
    write_out();
    sync_protect_settings_local();
  }
  // The eyes came with 2.1: they are part of the 2.0 look, and someone who chose an
  // older one is not given them.
  if (!sawEyes && value[AJ_STYLE20] != 0) value[AJ_EYES] = EYES_OFF;
  if (!sawPlayer && value[AJ_STYLE20] != 0) value[AJ_PLAYER_LOOK] = 1;   // so did the player's light
#if defined(__EMSCRIPTEN__) && !defined(NV_TRAILER_AUTO_TIZEN)
  // ONE-TIME MIGRATION (1.3.10): the 1.3.9 .wgt came out of a build with
  // NV_TRAILER_AUTO_TIZEN (the one with the rating photos), so on Samsung the
  // trailer autoplay was born ON — and any settings save
  // in that version wrote "trailerAuto 0" to the file, which the new default
  // above does not reach. Once, marked on disk, both go back to
  // off; whoever wants it turns it on again and the choice sticks.
  { char *m = data_read("trailer-1310.txt");
    if (m) free(m);
    else {
      // V_ON is { Ligado, Desligado }: 1 is OFF (see is_on()).
      value[AJ_DET_TRAILER_AUTO] = 1;
      value[AJ_HERO_TRAILER] = 1;
      data_write("trailer-1310.txt", "1\n");
      write_out();
    } }
#endif
  // The limit lives in rows.c; this row is only its mirror. Reading from there
  // instead of saving avoids divergence: the settings file does not store the
  // number, so there is no way for the two to disagree.
  value[AJ_ROW_LIMIT] = row_limit();
  // The choice read from disk only really exists when it reaches langs.c.
  labelsOfLang();
  applyLang(AJ_SUB_LANGUAGE);
  applyLang(AJ_AUD_LANGUAGE);
  // The chosen image ceiling applies from startup, not only when the Ajustes
  // screen is opened. tex_start has already run (main.c); this only corrects it.
  if (value[AJ_TEX_MB] > 0) tex_set_budget_mb(settings_tex_mb());
}

static void write_out(void) {
  char path_str[600], tmp[600];
  FILE *f;
  int i;
  if (!dirSettings[0]) return;
  snprintf(path_str, sizeof path_str, "%s/ajustes.txt", dirSettings);
  snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dirSettings);
  f = fopen(tmp, "w");
  if (!f) return;
  for (i = 0; i < AJ_N; i++) {
    // "-" marks a local row (version, space, account): it has no value to
    // store. Neither does an action. And an absent key NEVER goes to the file — it was
    // a "(null) 0" saved this way that brought the app down on the next read.
    if (!KEY[i] || KEY[i][0] == '-') continue;
    if (OPTIONS[i].kind == OP_READ || OPTIONS[i].kind == OP_ACTION) continue;
    fprintf(f, "%s %d\n", KEY[i], value[i]);
  }
  fprintf(f, "legendaFavoritos %d\n", lang_favorites_mask());
  fclose(f);
  rename(tmp, path_str);
  // SAMSUNG (#85, 21/09/2026): the file lives in IDBFS, and IDBFS only goes to
  // IndexedDB when someone marks the filesystem as dirty. This
  // writer writes outside data_write and never marked it: any
  // local setting (poster border, poster size, depth, accent
  // colour, source when playing) survived only until the next flush that
  // ANOTHER module asked for — and in an app that only browsed, until the next startup,
  // where it went back to default. On LG the disk is real and none of this happened.
  data_mark_dirty(0);
}


// Audio and subtitle languages of the blob. They do NOT go through the options loop below
// because their value is not an enum index, it is an ISO code ("en", "pt") —
// and because the web's sentinels ("DEVICE", "none", "off") need to become
// "no filter" instead of becoming an invented language. See langs.h.
//
// MEASURED in the web app (profileSettingsSyncService.js:1066): the four keys
// live under `player_settings`, already in snake_case, like the rest of the blob.
static void langsOfBlob(const char *json, const char *end_pos) {
  static const struct { const char *key2; void (*applies)(const char *); } M[] = {
    { "subtitle_preferred_language",         lang_account_subtitle  },
    { "subtitle_secondary_language",         lang_account_subtitle2 },
    { "preferred_audio_language",            lang_account_audio    },
  };
  size_t k;
  for (k = 0; k < sizeof M / sizeof *M; k++) {
    char raw[80], text[80];
    size_t n;
    if (!js_raw(json, end_pos, M[k].key2, raw, sizeof raw)) continue;
    if (raw[0] == '{' &&
        !js_raw(raw, raw + strlen(raw), "value", text, sizeof text))
      continue;
    if (raw[0] != '{') snprintf(text, sizeof text, "%s", raw);
    n = strlen(text);
    if (n >= 2 && text[0] == '"') { memmove(text, text + 1, n - 2); text[n - 2] = 0; }
    else if (!strcmp(text, "null")) text[0] = 0;
    M[k].applies(text);
  }
  printf("[settings] account languages: subtitle=\"%s\" audio=\"%s\"\n",
         lang_subtitle(), lang_audio());
  fflush(stdout);
}

int settings_apply_blob(const char *json) {
  const char *end_pos;
  int i, changed = 0, recognized = 0;
  if (!json || !*json) return 0;
  end_pos = json + strlen(json);
  langsOfBlob(json, end_pos);

  for (i = 0; i < AJ_N; i++) {
    char snake[80], wrapper[400], raw[160];
    int new_one;
    // A read/action row has no value; a key with "-" is a local marker
    // (heroCatalogKeys, version, space) and does not come from the blob.
    if (OPTIONS[i].kind == OP_READ || OPTIONS[i].kind == OP_ACTION) continue;
    if (!KEY[i] || KEY[i][0] == '-') continue;
    // The Continue Watching row is turned off in Edit Home rows, on this TV
    // (settings_cw_was_off). The account's switch would turn it off here again.
    if (i == AJ_CW_ON) continue;
    // MEASURED on the TV, with a real account: the blob is NOT a flat map of
    // camelCase. It is
    //   {"version":1,"features":{"layout_settings":{
    //      "hero_section_enabled":{"type":"boolean","value":true}, ...}}}
    // — key in snake_case, nested by "feature", and the value WRAPPED in an
    // object with a type. Searching for `heroSectionEnabled` the app found zero
    // keys in 12 KB of settings and applied nothing, with no error at all.
    //
    // The search by name ignores the nesting on purpose: js_raw scans the
    // whole text, and the names of these keys are unique in the document.
    camelToSnake(KEY[i], snake, sizeof snake);
    if (!js_raw(json, end_pos, snake, wrapper, sizeof wrapper) &&
        !js_raw(json, end_pos, KEY[i], wrapper, sizeof wrapper)) continue;
    if (wrapper[0] == '{') {
      // Unwraps {"type":...,"value":X}. The `type` comes before the `value` in the
      // web's encoder, so the first "value" key is the right one.
      if (!js_raw(wrapper, wrapper + strlen(wrapper), "value",
                    raw, sizeof raw)) continue;
    } else {
      snprintf(raw, sizeof raw, "%s", wrapper);
    }

    if (!strcmp(raw, "true") || !strcmp(raw, "false")) {
      // The first label of V_ON is "Ligado" and that of V_RAIL is "Recolhida" —
      // in both, index 0 is the web's `true`. A useful coincidence, but a
      // coincidence: if a new vector starts with the off state, it
      // needs its own literals in literalsOf().
      new_one = !strcmp(raw, "true") ? 0 : 1;
    } else if (raw[0] == '"') {
      const char *const *lit = literalsOf(i);
      char text[128];
      size_t n = strlen(raw);
      if (n < 2) continue;
      if (n - 2 >= sizeof text) continue;
      memcpy(text, raw + 1, n - 2);
      text[n - 2] = 0;
      new_one = -1;
      // CASE-INSENSITIVE comparison. MEASURED on the TV: the server stores these enums in
      // UPPER CASE ("IN_SEARCH", "CARD", "DEFAULT") while the web app's JS code writes them in
      // lower case. Reading only the web code led to rejecting
      // the real value — and the rejection was CORRECT (better to keep than
      // invent), but the effect was that the setting never arrived.
      if (lit) { int k; for (k = 0; lit[k]; k++) if (!sameNoBox(lit[k], text)) { new_one = k; break; } }
      if (new_one < 0) {
        // A value this app does not know (new web version, new option).
        // Keeping what is there is the right answer: choosing a default here
        // would invent a preference the person never set.
        printf("[settings] %s=\"%s\" not recognized; kept\n", KEY[i], text);
        continue;
      }
    } else if ((raw[0] >= '0' && raw[0] <= '9') || raw[0] == '-' || raw[0] == '.') {
      new_one = (int)(atof(raw) + 0.5);
    } else {
      continue;   // null, object, array: nothing to apply
    }

    recognized++;
    // DYNAMIC THEME BELONGS TO THIS TV, and the account does not undo it. The blob only knows the
    // twelve web themes (W_THEME), so what comes from it is always one of those — and
    // applying it over "Dinâmica imersiva" would swap the choice
    // the person made here for the one they made on their phone. With a FIXED theme here, the
    // account keeps ruling as it always did.
    if (i == AJ_THEME && themeDynamic()) {
      printf("[settings] account selected_theme kept in the account: dynamic theme is local\n");
      continue;
    }
    new_one = limits2(i, new_one);
    if (new_one != value[i]) { value[i] = new_one; changed++; }
  }

  if (changed) write_out();   // what came from the account must survive startup
  // ALWAYS log, even zero. "No line in the log" has two opposite
  // readings — the blob was not applied, or it was applied and everything was already the same —
  // and without the number there is no way to tell which. It was exactly the doubt left
  // over from the first check on the TV.
  printf("[settings] account blob: %d key(s) recognized, %d changed\n",
         recognized, changed);
  return changed;
}

// ---------------------------------------------------------------- upload (#85)
//
// THE RETURN PATH of the blob: what the person changed on THIS TV goes into the account's
// `settings_json` object and sync.c pushes it. Before this the TV only READ the blob,
// and the only defence against the next startup undoing the local change was
// to stop applying the account (ajustes-locais.txt) — that is, to diverge silently.
//
// THE STITCHING IS TEXTUAL, and not an object rebuilt field by field. Two reasons,
// both measured in this project:
//   - the real blob has MANY more keys than this app knows (that is what
//     blew the 4096-byte vector of the reader's first version). Rebuilding the
//     object here would send back a blob with only the ~40 keys from here, and the
//     server keeps whatever comes: the TV would ERASE the preferences that only the web
//     app has. It is the same defect as "an empty list erases everything" in section 1.6.
//   - the key is nested by feature ("layout_settings", "player_settings",
//     "theme_settings"...) and this app does not know which feature each key lives in.
//     Rewriting in place, it does not need to know.
//
// That is why the rule is strict: ONLY A KEY THAT ALREADY EXISTS IN THE BLOB is rewritten, and
// only its value. A key the account does not have is not invented — inventing it
// would require guessing the feature and the `type`, and a blob with the wrong shape is worse
// than one key fewer.
static int onlyOfThisDevice(int op) {
  switch (op) {
    // LAYOUT/DEVICE: they do not go up even if the blob has the key.
    // The rule that separates: if the value describes THIS TV (RAM, panel, network,
    // logging consent) or a choice that only this port has, it stays.
    // The living-room TV and the bedroom one do not have the same memory or the same screen, and the
    // account is only one.
    case AJ_RESOLUTION:      /* pedir superficie 4K: depende do painel */
    case AJ_TEX_MB:         /* image memory ceiling: depends on RAM */
    case AJ_QUALITY_IMG:  /* resolution of decoded art: same */
    case AJ_SEND_AUTO:     /* consent to send logs from this device */
    case AJ_ANIM:           /* animacoes reduzidas: acessibilidade nesta TV */
    case AJ_LANG:         /* this device's interface language */
    case AJ_SOURCE_APP:      /* fonte visual desta TV */
    case AJ_ROW_LIMIT:     /* home rows: per device (fileirasui-p<N>.txt) */
    case AJ_ROW_ORDER:
    case AJ_CW_SOURCE: case AJ_CW_ON:
    case AJ_BORDER_FOCUS:
    case AJ_TRAILER_POSTER:
    case AJ_NEXT_AUTO: case AJ_NEXT_CARD: case AJ_OWN_PLAYER:
    case AJ_PROT_DELAY: case AJ_PROT_SOURCE: case AJ_PROT_SWAP:
    case AJ_PROT_CLOCK: case AJ_PROT_INFO:
    case AJ_AVAILABLE:
    case AJ_HERO_ROTATION:
    case AJ_STYLE16: case AJ_SOURCE_TITLES: case AJ_FOCUS_GLOW:
    case AJ_FOCUS_DARKENS: case AJ_BG_OLED:
    case AJ_BAR_RIGHT: case AJ_EP_THIN: case AJ_PAGE_TABS:
    case AJ_SERVERS: case AJ_NORD_ALL:
    case AJ_SUB_HDR: case AJ_SUB_CATCH: case AJ_SUB_CAPS: case AJ_CTRL_HDR:
    case AJ_ART_DRIFT: case AJ_ART_SLIDE: case AJ_READY_LINE: case AJ_WATCHED_DIM: case AJ_QUIET_BADGES:
    case AJ_EP_SPOTLIGHT:
    case AJ_STYLE20: case AJ_COLOR: case AJ_COLOR_FROM: case AJ_ONE_ROW:
    case AJ_TONIGHT: case AJ_THREE_PLACES: case AJ_CORNER: case AJ_OPENING: case AJ_EYES:
    case AJ_PLAYER_LOOK: case AJ_PLAYER_COLOR: case AJ_SCENE_CAST: case AJ_RECAP: case AJ_KNOWN_FROM:
    case AJ_CARD_SIZE:
    case AJ_LIVE: case AJ_LIVE_START: case AJ_LIVE_NUMBERS:
    case AJ_HIDE_BAD:
    case AJ_SOURCE_MANUAL:
    case AJ_SOURCE_AUTO:
    case AJ_SOURCE_REFILL:
    case AJ_SAVED_DEST:
    // Highlight art: the web does not have the keys (heroFundoLocalV2,
    // heroDifferentFromCard); they stay on this device even if a future blob
    // brings something with the same name.
    case AJ_HERO_BG:
    case AJ_HERO_ART_DIF:
    // Trailer source: what plays depends on the TV (YouTube only on Samsung; the
    // Samsung IMDb depends on the recommendations service), so the choice is
    // this device's.
    case AJ_TRAILER_SOURCE:
    case AJ_MENU_DISCOVER:
    case AJ_COLOR_LOGO:       /* only exists with the dynamic themes, which are local */
      return 1;
    default:
      return 0;
  }
}

// Where the value of `chave` is inside [ini,fim): *vi points to the first
// character of the value and *vf to the one after the last. 1 when found.
//
// It looks for the key BETWEEN QUOTES and requires the colon: without that, "value" would match
// part of "values" and any text that contained the word.
static int findValue(const char *ini, const char *end_pos, const char *key2,
                      const char **vi, const char **vf) {
  char target[96];
  const char *p;
  size_t n;
  n = (size_t)snprintf(target, sizeof target, "\"%s\"", key2);
  if (n >= sizeof target) return 0;
  for (p = ini; p && (p = strstr(p, target)) != NULL && p < end_pos; p += n) {
    const char *v = p + n;
    while (v < end_pos && (unsigned char)*v <= ' ') v++;
    if (v >= end_pos || *v != ':') continue;
    v++;
    while (v < end_pos && (unsigned char)*v <= ' ') v++;
    if (v >= end_pos) return 0;
    if (*v == '{' || *v == '[') { *vf = js_end(v); }
    else if (*v == '"') {
      const char *q = v + 1;
      while (q < end_pos && *q != '"') q += (*q == '\\' && q + 1 < end_pos) ? 2 : 1;
      *vf = (q < end_pos) ? q + 1 : end_pos;
    } else {
      const char *q = v;
      while (q < end_pos && *q != ',' && *q != '}' && *q != ']' &&
             (unsigned char)*q > ' ') q++;
      *vf = q;
    }
    if (!*vf || *vf > end_pos) return 0;
    *vi = v;
    return 1;
  }
  return 0;
}

// The local value of `op` in the SAME format as what is already in the blob. 0 when it
// cannot be written faithfully — and then the key is not touched, which is always the
// right answer: sending a type different from what the server stores would make the web
// app read the wrong preference, or none.
static int textOfValue(int op, const char *vi, const char *vf,
                        char *dst, size_t size) {
  size_t n = (size_t)(vf - vi);
  if (n >= 4 && !strncmp(vi, "true", 4))  { snprintf(dst, size, "%s", value[op] == 0 ? "true" : "false"); return 1; }
  if (n >= 5 && !strncmp(vi, "false", 5)) { snprintf(dst, size, "%s", value[op] == 0 ? "true" : "false"); return 1; }
  if (*vi == '"') {
    const char *const *lit = literalsOf(op);
    int k, upper = 0, hasLow = 0;
    size_t i;
    if (!lit) return 0;
    for (k = 0; k <= value[op]; k++) if (!lit[k]) return 0;   // out of the list
    // THE SERVER'S CASE, and not the JS code's. MEASURED on the TV: the account stores
    // these enums in UPPER CASE ("IN_SEARCH", "CARD") while the web writes them
    // in lower case, and the read here is case-insensitive precisely for that. On
    // writing there is no such slack — returning the case the server already used is the
    // only way not to change the value's form for everyone.
    for (i = 1; i + 1 < n; i++) {
      if (vi[i] >= 'a' && vi[i] <= 'z') hasLow = 1;
      if (vi[i] >= 'A' && vi[i] <= 'Z') upper = 1;
    }
    upper = upper && !hasLow;
    snprintf(dst, size, "\"%s\"", lit[value[op]]);
    if (upper) for (i = 0; dst[i]; i++)
      if (dst[i] >= 'a' && dst[i] <= 'z') dst[i] = (char)(dst[i] - 'a' + 'A');
    return 1;
  }
  if ((*vi >= '0' && *vi <= '9') || *vi == '-' || *vi == '.') {
    snprintf(dst, size, "%d", value[op]);
    return 1;
  }
  return 0;   // null, object, array: nothing to write
}

typedef struct { const char *vi, *vf; char text[160]; } Swap;

int settings_merge_blob(const char *base, char **out2) {
  Swap swap_[AJ_N];
  int n = 0, i, j;
  const char *end_pos, *p;
  char *out;
  size_t cap, w = 0;

  if (out2) *out2 = NULL;
  if (!base || !*base || !out2) return 0;
  end_pos = base + strlen(base);

  for (i = 0; i < AJ_N; i++) {
    char snake[80];
    const char *vi, *vf, *ei, *ef;
    if (OPTIONS[i].kind == OP_READ || OPTIONS[i].kind == OP_ACTION) continue;
    if (!KEY[i] || KEY[i][0] == '-') continue;
    if (onlyOfThisDevice(i)) continue;
    // DYNAMIC THEME DOES NOT GO UP. The web does not have that theme: writing "DYNAMIC" to the
    // account would leave the web without a theme it knows how to draw, and writing the default
    // ("WHITE") in its place would ERASE the theme the person chose there — the phone's
    // JADE would turn white because they turned on dynamic on the TV. The account's value
    // stays exactly as it is (the stitching does not touch the key), which is the right
    // "default": the last fixed theme the account knows.
    if (i == AJ_THEME && themeDynamic()) continue;
    camelToSnake(KEY[i], snake, sizeof snake);
    if (!findValue(base, end_pos, snake, &vi, &vf) &&
        !findValue(base, end_pos, KEY[i], &vi, &vf)) continue;
    // Value wrapped in {"type":...,"value":X}: what is rewritten is the X.
    if (*vi == '{' && findValue(vi, vf, "value", &ei, &ef)) { vi = ei; vf = ef; }
    if (!textOfValue(i, vi, vf, swap_[n].text, sizeof swap_[n].text)) {
      printf("[settings] %s has no shape to upload; kept as it is in the account\n",
             KEY[i]);
      continue;
    }
    // Already equal: it does not enter the stitching. It also serves as a brake — a cycle in which
    // nothing really changed does not generate a push.
    if ((size_t)(vf - vi) == strlen(swap_[n].text) &&
        !strncmp(vi, swap_[n].text, strlen(swap_[n].text))) continue;
    swap_[n].vi = vi; swap_[n].vf = vf;
    n++;
  }
  if (!n) return 0;

  // By position, so the stitching is a single pass. n is small (dozens) and the
  // simple insertion is shorter to check than the alternative.
  for (i = 1; i < n; i++) {
    for (j = i; j > 0 && swap_[j - 1].vi > swap_[j].vi; j--) {
      Swap t = swap_[j - 1];
      swap_[j - 1] = swap_[j]; swap_[j] = t;
    }
  }

  cap = strlen(base) + 1;
  for (i = 0; i < n; i++) cap += strlen(swap_[i].text);
  out = (char *)malloc(cap);
  if (!out) return 0;
  p = base;
  for (i = 0; i < n; i++) {
    size_t pre = (size_t)(swap_[i].vi - p), t = strlen(swap_[i].text);
    memcpy(out + w, p, pre); w += pre;
    memcpy(out + w, swap_[i].text, t); w += t;
    p = swap_[i].vf;
  }
  memcpy(out + w, p, (size_t)(end_pos - p)); w += (size_t)(end_pos - p);
  out[w] = 0;
  *out2 = out;
  printf("[settings] %d setting(s) from this TV go into the account blob\n", n);
  return n;
}

// OPTIONS WITHOUT A ROW: hidden legacy, still saved for compatibility, and the ones
// a merged row shows (see mergedRead). tests/settings_sections.py has the same list.
static int noRow(int op) {
  switch (op) {
    case AJ_RAIL: case AJ_RAIL_MODERN: case AJ_RAIL_BLUR:   // the sidebar left
    case AJ_COLOR_LOGO: case AJ_DISCOVER: case AJ_STYLE16:
    case AJ_HIDE_NLANC:   // only the Library used it: chosen in its own bar
    case AJ_CW_ON:        // the row is turned off in Edit Home rows
    case AJ_STALKER_PORTAL: case AJ_STALKER_MAC: case AJ_STALKER_CLEAR:
    case AJ_XTREAM_SERVER: case AJ_XTREAM_USER: case AJ_XTREAM_PASSWORD: case AJ_XTREAM_CLEAR:
    case AJ_CARD_SIZE: case AJ_WIDTH_DP: case AJ_CW_STYLE:
    case AJ_AVAILABLE: case AJ_QUIET_BADGES: case AJ_SOURCE_AUTO: case AJ_SOURCE_MANUAL:
    case AJ_SUB_HDR: case AJ_CTRL_HDR: case AJ_HERO_TRAILER: case AJ_DET_TRAILER_AUTO:
      return 1;
    default: return 0;
  }
}
// An option outside SCREEN is neither drawn nor reached: the setting vanishes from
// the TV without warning. The compiler cannot see it (SCREEN is a list of items, not
// a vector indexed by the enum), nor an option with no key or no label, so it is
// checked at startup and it SHOUTS in the log; tests/settings_sections.sh does the
// same count by reading the code, in the suite.
static void focusSection(int s);
static void focusOption(int op);
static void screenRefresh(void);
static void checkScreen(void) {
  int i, times[AJ_N] = { 0 };
  for (i = 0; i < AJ_N_SCREEN; i++)
    if (SCREEN[i].kind == IT_OPC && SCREEN[i].op >= 0 && SCREEN[i].op < AJ_N)
      times[SCREEN[i].op]++;
  for (i = 0; i < AJ_N; i++) {
    if (!OPTIONS[i].label2 || !KEY[i]) printf("[settings] option %d has no label or no key\n", i);
    else if (times[i] != !noRow(i))
      printf("[settings] option %d (\"%s\") appears %d time(s) in SCREEN\n", i, OPTIONS[i].label2, times[i]);
  }
  if (SCREEN[0].kind != IT_SEC)
    printf("[settings] SCREEN doesn't start with a category\n");
  fflush(stdout);
}

// EVERY VALUE FITS IN ITS LIST. A value outside it (a default left behind by a list
// that got shorter, or a file from another version) becomes the first item, and the
// line in the log says which option. Costs one comparison per option, per opening.
static int nValues(int op);
// THE LIMIT IS nValues's, and not the table's `n` (#129). The two language
// rows have n=2 in the const table and the real list (nLanguage) — checking against 2
// zeroed every language chosen beyond "Da conta" on each opening of this screen,
// and the next save took the zero to disk: "English does not stay saved".
// Seen in the field logs from 1.4.1 to 1.4.3: "padrao fora da lista em 4
// (\"Idioma do áudio\"): 30 de 2 valores".
static void checkDefaults(void) {
  int i;
  for (i = 0; i < AJ_N; i++) {
    const Option *o = &OPTIONS[i];
    int n = nValues(i);
    if (o->kind == OP_CHOICE && n > 0 && (value[i] < 0 || value[i] >= n)) {
      printf("[settings] default outside the list at %d (\"%s\"): %d of %d values"
             "; using the first\n",
             i, o->label2, value[i], n);
      value[i] = 0;
    }
  }
  fflush(stdout);
}

// BACKGROUND: the art of the title the home had in focus, blurred, as on 1.6.
// One full-screen layer (the clear colour underneath is already the dark
// base), generated once per opening. Without art it stays the plain dark
// background, which is what this screen always had.
static char bgGenerated[512];
static int  bgFailures;
void settings_bg_blurred(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // 1.6 + OLED (Roro, 2026-12-09: "it isn't very visible when the background
  // shows a blurred version of the last poster"): true black, with only a
  // faint glow of the accent colour in the top-left corner so the screen is
  // not a flat void. One soft quad instead of a full-screen blurred layer.
  if (settings_bg_oled()) {
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    GfxRect light = { -520.0f, -560.0f, 1700.0f, 1300.0f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.10f);
    (void)screen;
    return;
  }
  const char *art_img = home_art_hero();
  if (art_img && art_img[0] && strcmp(art_img, bgGenerated) && bgFailures < 120) {
    GLuint tex = tex_get_hero(art_img);
    if (tex && gfx_blur_available(1)) {
      gfx_blur_generate(1, tex, tex_aspect(art_img));
      snprintf(bgGenerated, sizeof bgGenerated, "%s", art_img);
      bgFailures = 0;
    } else bgFailures++;   // art still decoding; give up after ~2 s
  }
  if (bgGenerated[0]) gfx_blur_draw(1, screen, 0.75f);
}

int settings_start(void) {
  buildScreen();
  checkScreen();
  // BEFORE checking: it is labelsOfLang that fills nLanguage.
  labelsOfLang();
  screenRefresh();
  checkDefaults();
  // BUG (#82/#86, 1.3.9 and 1.3.10): there was a Samsung block here writing
  // AJ_DET_TRAILER_AUTO = AJ_HERO_TRAILER = 1 (off) as the "factory
  // default". But settings_start() runs EVERY TIME the Ajustes screen
  // opens (app.c, SCREEN_SETTINGS), after settings_dir() has already read the
  // file — and nothing re-reads it. Whoever turned the trailer on, left and came back
  // found both off again, and the next save took the
  // off state to disk: it is rawldon's "the settings aren't retained". The
  // factory default is value[], and whoever came from 1.3.9 with autoplay born on gets the
  // one-time reset in settings_dir() (mark trailer-1310.txt).
  scrollY = 0.0f; velY = 0.0f; quit = 0; quitArmed = 0;
  bgFailures = 0;
  // Reopens on the category it was on, with focus on the index (see focusIndex).
  if (secCurrent < 0 || secCurrent >= nSections) secCurrent = 0;
  focusIndex = 1;
  focusSearch = 0; searchIsOpen = 0; fieldSearch = 0;
  focusSection(secCurrent);
  // "Experimentar a cor viva" (news card): opens on Aparencia with
  // focus ALREADY on the colour row, and not on the index — whoever pressed the button wants to
  // change the colour, not find where it lives.
  if (openInColor) { openInColor = 0; focusOption(AJ_THEME); }
  rowIsOpen = 0; rowFocus = 0; rowField = 0; rowTook = 0; rowTop = 0;
  emEdition = 0; choiceIsOpen = 0; favoritesIsOpen = 0; styleIsOpen = 0; sheetOn = 0; sheetA = 0.0f;
  value[AJ_ROW_LIMIT] = row_limit();
  // Here too, and not only in settings_dir: without a settings file that path
  // returns early and the labels would be empty on the screen's first opening.
  labelsOfLang();
  return 1;
}
void settings_end(void) { }
int settings_wants_quit(void) { int v = quit; quit = 0; return v; }

// Value of the read-only rows. The disk space is NOT an invented number:
// it comes from the texture cache, which is exactly what "imagens" consumes on the
// device — a fixed number here would be a lie and would never change.
// TRAKT SYNC STATUS (trakt_watched.c): when it last ran. The numbers are in the
// column on the right (drawPanelTrakt). Everything here goes to the screen, so every
// piece goes through i18n().
static int traktLinked(void) { return trakt_auth_state() == TRA_ON || trakt_active(); }
static const char *textTrakt(void) {
  static char tk[160];
  TvState e;
  long sec;
  trakt_watched_state(&e);
  if (e.state == TV_RUNNING) return i18n("syncing…");
  if (e.state == TV_ERROR) {
    // Short: the value column fits about 28 characters.
    if (e.errorHttp == 401 || e.errorHttp == 403)
      return i18n("failed: reconnect Trakt");
    if (e.errorHttp == 0) return i18n("failed: no answer");
    if (e.errorHttp < 0) return i18n("failed: list incomplete");
    snprintf(tk, sizeof tk, i18n("failed: HTTP %d"), e.errorHttp);
    return tk;
  }
  if (!e.when) return i18n("aguardando");
  sec = (long)(time(NULL) - e.when);
  if (sec < 60) snprintf(tk, sizeof tk, "%s", i18n("just now"));
  else if (sec < 3600) snprintf(tk, sizeof tk, i18n("%d min ago"), (int)(sec / 60));
  else if (sec < 86400) snprintf(tk, sizeof tk, i18n("%d h ago"), (int)(sec / 3600));
  else snprintf(tk, sizeof tk, i18n("%d days ago"), (int)(sec / 86400));
  return tk;
}

// When something last happened, to come after "Last copied:" and the like.
static const char *dayText(long when) {
  static char buf[64];
  time_t t = (time_t)when, now = time(NULL);
  struct tm then, today;
  char hour[8];
  int days;
  localtime_r(&t, &then); localtime_r(&now, &today);
  strftime(hour, sizeof hour, "%H:%M", &then);
  then.tm_hour = today.tm_hour = 12; then.tm_min = today.tm_min = then.tm_sec = today.tm_sec = 0;
  days = (int)((mktime(&today) - mktime(&then) + 43200) / 86400);
  if (days <= 0) snprintf(buf, sizeof buf, i18n("today at %s"), hour);
  else if (days == 1) snprintf(buf, sizeof buf, i18n("yesterday at %s"), hour);
  else snprintf(buf, sizeof buf, i18n("%d days ago"), days);
  return buf;
}

static const char *textRead(int op) {
  static char buf[64];
  if (op == AJ_TK_LAST) return textTrakt();
  if (op == AJ_DEVMODE) {
    long left = devmode_left();
    int days = (int)(left / 86400);
    if (devmode_busy()) return i18n("asking LG…");
    switch (devmode_state()) {
      case DEVMODE_KNOWN: break;
      case DEVMODE_OVER:  return i18n("ended");
      case DEVMODE_GUESS: return i18n("can't be read here");
      default:            return i18n(devmode_extended() == 0 ? "no answer from LG" : "asking LG…");
    }
    { // After an OK the number is often the same as before: 41 days is the most there is. So
      // the answer is in words.
      int said = devmode_said();
      size_t k = said != 1 ? 0 : (size_t)snprintf(buf, sizeof buf, "%s \302\267 ", i18n("extended"));
      if (!said) return i18n("that didn't work");
      if (k >= sizeof buf) k = 0;
      if (days < 2) snprintf(buf + k, sizeof buf - k, i18n("%d hours left"), (int)(left / 3600));
      else snprintf(buf + k, sizeof buf - k, i18n("%d days left"), days);
    }
    return buf;
  }
  if (op == AJ_SETUP_COPY) {
    if (backup_busy()) return i18n("copying…");
    switch (backup_state()) {
      case BACKUP_TV:      return i18n(backup_said() == 1 ? "copied just now" : "kept on the TV");
      case BACKUP_USB:     return i18n(backup_said() == 1 ? "copied just now" : "kept on a USB stick");
      case BACKUP_NOWHERE: return i18n(backup_said() == 0 ? "tried just now, refused" : "this TV refused it");
      default:             return i18n("not made yet");
    }
  }
  if (op == AJ_CLEAR_QUEUE) {
    int n = queue_n();
    if (!n) return i18n("Empty");
    snprintf(buf, sizeof buf, i18n(n == 1 ? "%d title" : "%d titles"), n);
    return buf;
  }
  if (op == AJ_SUB_STYLE) {
    char size2[24], color[32];
    tracks_style_value(TRACKS_STYLE_SIZE, size2, sizeof size2);
    tracks_style_value(TRACKS_STYLE_COLOR, color, sizeof color);
    snprintf(buf, sizeof buf, "%s · %s", size2, i18n(color));
    return buf;
  }
  if (op == AJ_SEEKR_KEY) {
    if (seekrKeyInvalidUntil && SDL_GetTicks() < seekrKeyInvalidUntil)
      return "Invalid key";
    if (!seekr_key_configured()) return "Set up key";
    if (seekr_key_personal_configured()) {
      switch (seekr_state()) {
        case SEEKR_EST_OK:         return "Working";
        case SEEKR_EST_REFUSED:   return "Key rejected by Seekr";
        case SEEKR_EST_LIMIT:     return "Daily limit reached";
        case SEEKR_EST_NO_PREVIEW: return "Key saved · last title had none";
        case SEEKR_EST_NET:       return "Couldn't reach Seekr";
        default:                   return "Key saved";
      }
    }
    snprintf(buf, sizeof buf, i18n("App key · %d/40 today"), seekr_used_today());
    return buf;
  }
  if (op == AJ_LIVE_SOURCES) {
    char n[20];
    if (!live_list() || live_store_busy()) return i18n("Reading\xE2\x80\xA6");
    snprintf(buf, sizeof buf, i18n(live_list()->n == 1 ? "%s channel" : "%s channels"),
             live_add_number(live_list()->n, settings_lang_english(), n, sizeof n));
    return buf;
  }
  if (op == AJ_LIVE_GUIDE) return i18n(settings_live_guide()[0] ? "Own link" : "Automatic");
  if (op == AJ_SERVERS_BAD) {
    int yes, no = trusted_count(&yes);
    if (!yes) snprintf(buf, sizeof buf, i18n("%d blocked"), no);
    else if (!no) snprintf(buf, sizeof buf, i18n("%d allowed"), yes);
    else snprintf(buf, sizeof buf, i18n("%d blocked, %d allowed"), no, yes);
    return buf;
  }
  if (op == AJ_NORD) return i18n(nord_ready() ? "Login saved" : "No login");
  if (op == AJ_SUB_FAVORITES) {
    int mask = lang_favorites_mask(), n = 0;
    if (mask < 0) return i18n("All");
    for (int i = 0; i < lang_favorite_n(); i++) if (mask & (1 << i)) n++;
    snprintf(buf, sizeof buf, i18n("%d language(s)"), n);
    return buf;
  }
  // MASKED, always. This screen gets photographed and pasted into issues — that is how
  // the Tracking panel report arrived. The portal comes out without the scheme and the MAC
  // with only the last two octets: enough for the person to recognise WHICH
  // registration is there, not enough for anyone to use their access.
  if (op == AJ_STALKER_PORTAL)
    return stalker_configured() ? stalker_portal_short() : i18n("Not set up");
  if (op == AJ_STALKER_MAC)
    return stalker_configured() ? stalker_mac_masked() : i18n("Not set up");
  if (op == AJ_XTREAM_SERVER)
    return strcmp(xtream_server_short(), "-") ? xtream_server_short() : i18n("Not set up");
  if (op == AJ_XTREAM_USER)
    return strcmp(xtream_user(), "-") ? xtream_user() : i18n("Not set up");
  if (op == AJ_XTREAM_PASSWORD)
    return strcmp(xtream_password_masked(), "-") ? xtream_password_masked() : i18n("Not set up");
  if (op == AJ_SEND_LOG) {
    switch (notices_send_state()) {
      case 1:  return i18n("sending…");
      case 2:
        // The link alone (Roro, 09/12: the row showed just "sent"): "sent:
        // dpaste.com/..." was wider than the value column, and the cut by
        // word dropped the whole link. It is also big in the info column.
        if (notices_send_link()[0]) return notices_send_link();
        return i18n("sent. Thank you.");
      case 3:  return i18n("could not send");
      default: return "";
    }
  }
  if (op == AJ_VERSION_I) {
    // With a newer release on GitHub, the row says both.
    if (update_new()[0]) {
      snprintf(buf, sizeof buf, i18n("%s · new: %s"), AJ_VERSION, update_new());
      return buf;
    }
    return AJ_VERSION;
  }
  if (op == AJ_PROFILE_ACTIVE) {
    static char bufp[80];
    int i;
    for (i = 0; i < profiles_n(); i++)
      if (profiles_item(i)->idx_ == profiles_active()) return profiles_item(i)->name_str;
    // Without a profile list, saying "Perfil 1" is more honest than leaving it empty: it is
    // literally what the app is using in p_profile_id.
    snprintf(bufp, sizeof bufp, i18n("Profile %d"), profiles_active());
    return bufp;
  }
  // EVERY VALUE FROM HERE GOES TO THE SCREEN, SO EVERY VALUE GOES THROUGH i18n().
  //
  // These came back RAW and the scan did not see them: it looks at the literal handed
  // to a DRAWING function, and here the literal is returned by a `return` — whoever
  // draws receives a `const char *` and has no way of knowing where it came from. Twelve
  // literals went through this way, and the reporter of #23 read them on the TV in English:
  // "conectado" and "conectar" on the Trakt and Simkl rows.
  //
  // Rule for whoever edits this function: if the text appears in the Ajustes list,
  // it is interface. There is no value "too technical to translate" here.
  if (op == AJ_SYNC) {
    switch (sync_state()) {
      case SYNC_RUNNING: return i18n("syncing…");
      case SYNC_FAILED:  return i18n("falhou");
      case SYNC_READY:  return sync_summary();
      default:           return session_logged_in() ? i18n("aguardando") : i18n("no account");
    }
  }
  if (op == AJ_TRAKT) {
    switch (trakt_auth_state()) {
      case TRA_ON:     return i18n("conectado");
      case TRA_REQUESTING:    return i18n("preparing…");
      case TRA_WAITING: return i18n("aguardando");
      case TRA_ERROR:       return i18n("falhou");
      case TRA_INVALID:   return i18n("expired — reconnect");
      default:             return i18n("conectar");
    }
  }
  if (op == AJ_SIMKL) {
    switch (simkl_auth_state()) {
      case SMK_ON:     return i18n("conectado");
      case SMK_REQUESTING:    return i18n("preparing…");
      case SMK_WAITING: return i18n("aguardando");
      case SMK_ERROR:       return i18n("falhou");
      default:             return i18n("conectar");
    }
  }
  if (op == AJ_ADDONS) {
    int i, is_on = 0, n = addons_n();
    for (i = 0; i < n; i++) if (addons_active(i)) is_on++;
    snprintf(buf, sizeof buf, i18n("%d of %d"), is_on, n);
    return buf;
  }
  if (op == AJ_PLUGINS) {
    snprintf(buf, sizeof buf, i18n("%d of %d"), plugins_active(), plugins_n());
    return buf;
  }
  // Armed by the first OK, the row says what the second does. At rest it says
  // nothing: the chevron already means "OK does something here".
  if (op == AJ_QUIT) return quitArmed == op ? i18n("OK again to sign out") : "";
  if (op == AJ_STALKER_CLEAR || op == AJ_XTREAM_CLEAR)
    return quitArmed == op ? i18n("OK again to remove") : "";
  // ACTION WITH NO VALUE OF ITS OWN. This `return` was the image memory's, and every
  // action that had no branch above fell into it: "Ordenar e ativar fileiras"
  // showed "100.1 MB em 119..." in the value column (owner's photo, 16/09).
  // Not even "Abrir": the row's "›" chevron already says that OK leads somewhere, and
  // the word repeated on every action only pushed the label into the cut.
  if (OPTIONS[op].kind == OP_ACTION) return "";
  return "";
}

// A ROW THAT CANNOT DO ANYTHING RIGHT NOW IS NOT THERE (Roro's settings review).
// They used to stay, dimmed, so the count under the finger never changed; with ten
// of them for the older layouts and most of the rest, the page was mostly rows that
// did nothing. What decides a row always sits above it, so what comes and goes is
// below the focus.
// Putting the favorites in order is a screen of Live TV itself (live_tv.h).
extern void live_tv_sort(void) __attribute__((weak));
static int hiddenNow(int op) {
  int older = !settings_one_row();   // more than one row on screen: 1.6, Classic, or by choice
  switch (op) {
    case AJ_ONE_ROW:      return !settings_style16();
    // With the accent itself on "The picture" there is no other color to take.
    case AJ_COLOR_FROM:   return value[AJ_COLOR] == 0 || themeDynamic();
    case AJ_PLAYER_COLOR: return !settings_player_light();
    // It looks at Seekr's pictures.
    case AJ_SCENE_CAST:   return !seekr_key_configured();
    // What you have watched comes from Trakt, with the numbers TMDB knows the titles by.
    case AJ_KNOWN_FROM:   return !traktLinked();
    // Three places have no profile picture, and Find already has Discover.
    case AJ_BAR_RIGHT: case AJ_MENU_DISCOVER: return settings_three_places();
    case AJ_ART_SLIDE:    return older;
    case AJ_HERO: case AJ_EXPAND: case AJ_EP_THIN: case AJ_PAGE_TABS: return !older;
    case AJ_HERO_FULL: case AJ_HERO_ROTATION: return !older || !settings_hero_on();
    case AJ_EXPAND_DELAY: case AJ_TRAILER_POSTER: return !older || !settings_expand_poster();
    case AJ_EP_SPOTLIGHT: return !settings_ep_thin();
    case AJ_CW_OK: case AJ_CW_SOURCE: case AJ_CW_ORDER: case AJ_CW_NOT_SHOWN:
    case AJ_M_CW_SHAPE: case AJ_CW_THUMB: case AJ_RATINGS_HOME:
      return row_hidden("continue_watching");
    case AJ_PROT_SOURCE: case AJ_PROT_CLOCK: case AJ_PROT_SEE:
      return settings_screensaver_minutes() == 0;
    case AJ_PROT_SWAP: case AJ_PROT_INFO:
      return settings_screensaver_minutes() == 0 ||
             settings_screensaver_source() >= SCREENSAVER_SO_CLOCK;
    case AJ_TMDB_LANG: case AJ_TMDB_ART: case AJ_TMDB_BASIC: return !settings_tmdb_on();
    case AJ_TK_LAST:      return !traktLinked();
    case AJ_DEVMODE:      return devmode_state() == DEVMODE_ABSENT;
    case AJ_SERVERS_BAD:  { int yes; return !trusted_count(&yes) && !yes; }
    case AJ_SETUP_COPY:   return backup_state() == BACKUP_ABSENT;
#ifdef __EMSCRIPTEN__
    case AJ_NORD: case AJ_NORD_ALL: return 1;
#else
    case AJ_NORD_ALL:     return !nord_ready() && !is_on(op);   // on without a login: it has to be possible to turn it off
#endif
    // Without either there is only this TV's list to save to.
    case AJ_SAVED_DEST:   return !traktLinked() && !simkl_auth_token()[0];
    // Only LG has this way out for the sound, and this player.
    case AJ_TRUEHD: case AJ_DOLBY:
#ifdef __EMSCRIPTEN__
      return 1;
#else
      return 0;
#endif
    // Live TV: off, only its switch; without channels, only the way to add them.
    case AJ_LIVE_ADD:     return !settings_live_tv();
    case AJ_LIVE_SORT:    if (!live_tv_sort) return 1; /* fall through */
    case AJ_LIVE_SOURCES: case AJ_LIVE_GUIDE: case AJ_LIVE_START: case AJ_LIVE_NUMBERS:
      return !settings_live_tv() || !live_sources();
    // Builds without the key or the server: the row would lead to an error.
    case AJ_SIMKL:        return !cloud_simkl_client()[0];
    case AJ_SEND_AUTO:    return !recommend_active();
    default: return 0;
  }
}

// THE MERGED ROWS: one choice on screen, two options in the file. Read from the
// saved options on every pass (screenRefresh), because the account and the player
// change those too, and written back by applyChoice.
static void mergedRead(void) {
  int i, near = 0;
  for (i = 1; i < 3; i++)
    if (abs(value[AJ_WIDTH_DP] - WIDTH_DP_OF[i]) < abs(value[AJ_WIDTH_DP] - WIDTH_DP_OF[near])) near = i;
  value[AJ_M_SIZE] = settings_one_row() ? value[AJ_CARD_SIZE] : near;
  value[AJ_M_CW_SHAPE] = value[AJ_CW_STYLE] == 2;
  value[AJ_M_BADGES] = !is_on(AJ_AVAILABLE) ? 0 : is_on(AJ_QUIET_BADGES) ? 1 : 2;
  value[AJ_M_ON_PLAY] = is_on(AJ_SOURCE_MANUAL) ? 2 : value[AJ_SOURCE_AUTO] == 1;
  value[AJ_M_HDR] = is_on(AJ_SUB_HDR) + 2 * is_on(AJ_CTRL_HDR);
  value[AJ_M_TRAILERS] = is_on(AJ_HERO_TRAILER) + 2 * is_on(AJ_DET_TRAILER_AUTO);
}
static void mergedWrite(int op, int v) {
  switch (op) {
    case AJ_M_SIZE:
      if (settings_one_row()) value[AJ_CARD_SIZE] = v;
      else value[AJ_WIDTH_DP] = WIDTH_DP_OF[v];
      break;
    case AJ_M_CW_SHAPE: value[AJ_CW_STYLE] = v ? 2 : 1; break;
    case AJ_M_BADGES:
      value[AJ_AVAILABLE] = !v;
      if (v) value[AJ_QUIET_BADGES] = v == 2;
      break;
    case AJ_M_ON_PLAY:
      value[AJ_SOURCE_MANUAL] = v != 2;
      if (v < 2) value[AJ_SOURCE_AUTO] = v;
      break;
    case AJ_M_HDR: value[AJ_SUB_HDR] = !(v & 1); value[AJ_CTRL_HDR] = !(v & 2); break;
    case AJ_M_TRAILERS: value[AJ_HERO_TRAILER] = !(v & 1); value[AJ_DET_TRAILER_AUTO] = !(v & 2); break;
    default: break;
  }
}

// An action is NOT read-only (it has the active-row highlight), but it is also NOT
// mutable (left/right do nothing on it). The two answers are different on
// purpose, and that is why there are two functions.
static int mutable(int op)   { return OPTIONS[op].kind != OP_READ &&
                                      OPTIONS[op].kind != OP_ACTION; }
// An action with somewhere to go right now. Version only leads to the card of a new
// one, and an empty queue has nothing to clear.
static int acts(int op) {
  return OPTIONS[op].kind == OP_ACTION && !(op == AJ_VERSION_I && !update_new()[0]) &&
         !(op == AJ_CLEAR_QUEUE && !queue_n());
}

// --- NAVIGATION OVER SCREEN[] -------------------------------------------------
// What shows now, worked out once per pass and not on every question: the list asks
// for each row's place several times a frame, and some of the answers take a lock.
static unsigned char shown[AJ_N_SCREEN];
static int visible(int i) { return shown[i]; }
static int focusable(int i) { return SCREEN[i].kind == IT_OPC && shown[i]; }
static void focus_on(int i);
static void screenRefresh(void) {
  int i, label = -1;
  buildScreen();
  mergedRead();
  for (i = 0; i < AJ_N_SCREEN; i++) {
    if (SCREEN[i].kind == IT_OPC) {
      shown[i] = !hiddenNow(SCREEN[i].op);
      if (shown[i] && label >= 0) shown[label] = 1;
    } else {
      shown[i] = SCREEN[i].kind == IT_SEC;   // a label shows when something under it does
      label = SCREEN[i].kind == IT_ROT ? i : -1;
    }
  }
  // The row in focus can leave too (Trakt disconnects while the page is open).
  if (SCREEN[focusItem].kind == IT_OPC && !shown[focusItem]) {
    for (i = focusItem - 1; i > secIni[secCurrent] && !focusable(i); i--) ;
    if (i <= secIni[secCurrent])
      for (i = focusItem + 1; i < secEnd(secCurrent) - 1 && !focusable(i); i++) ;
    if (focusable(i)) focus_on(i);
  }
}
static Uint32 drawnEm;     // last frame of Settings on the screen
static int    pageSnap;    // the page that is leaving was photographed
static void focus_on(int i) {
  if (i < 0 || i >= AJ_N_SCREEN) return;
  focusItem = i;
  focusOp = SCREEN[i].kind == IT_OPC ? SCREEN[i].op : -1;
  // The page on the right becomes another one: the old one fades out over it. The
  // index on the left stays live.
  if (secOfItem[i] != secCurrent && drawnEm && SDL_GetTicks() - drawnEm < 100u &&
      app_snap_area(AJ_LIST_X - 14.0f, 0.0f, NV_SCREEN_W - AJ_LIST_X + 14.0f, NV_SCREEN_H))
    pageSnap = 1;
  secCurrent = secOfItem[i];
  emEdition = 0;
  quitArmed = 0;
}
// First focusable item of the category. A category with none does not exist (the
// startup check would catch it), but landing on the SEC itself is better than -1.
static int firstDaSection(int s) {
  int i;
  for (i = secIni[s] + 1; i < secEnd(s); i++) if (focusable(i)) return i;
  return secIni[s];
}
static void focusSection(int s) {
  if (s < 0 || s >= nSections) return;
  focus_on(firstDaSection(s));
}
// Direct focus on an option, from outside the navigation (settings_open_in_color,
// the search): puts focus on the LIST, on its row.
static void focusOption(int op) {
  int i;
  for (i = 0; i < AJ_N_SCREEN; i++) {
    if (SCREEN[i].kind != IT_OPC || SCREEN[i].op != op || !shown[i]) continue;
    focus_on(i);
    focusIndex = 0;
    return;
  }
}

// ONE SENTENCE PER OPTION, no exception.
//
// The report was "there is little information". It was not an impression: of the 58 rows,
// fifteen had a sentence of their own and the OTHER FORTY-THREE fell into a
// generic text ("Use as setas laterais para escolher") that does not say what the option
// does — that is, the help area took up a third of the screen to inform
// nothing on three of every four rows. The `default` still exists as a
// safety net for a new option, but no option today falls into it.
//
// The sentence answers "what is this". What CHANGES in practice goes in effectOption,
// separate on purpose: the two questions are different and together they become
// a paragraph nobody reads from the sofa.
static const char *helpOption(int op) {
  switch (op) {
    // --- Reproducao
    case AJ_QUALITY: return "Sets the resolution preference. Availability depends on the add-on's sources.";
    case AJ_SUB_LANGUAGE: return "The language looked for first in each title's subtitles, and turned on by itself when the video starts. \"From account\" follows your profile.";
    case AJ_SUB_FAVORITES: return "Which languages the subtitle list shows in the player. Portuguese (Brazil) and Portuguese (Portugal) can be picked separately. This applies only to this TV.";
    case AJ_SEEKR_KEY: return "Pictures on the bar while you skip forward or back. Needs your personal Seekr key, from seekr.tv: scan a code with your phone and paste it there. It stays on this TV only and applies from the next title you play.";
    case AJ_AUD_LANGUAGE: return "Which audio track is picked when the file has more than one. If the language is not in the file, the player uses the first.";
    case AJ_PAUSE_OVERLAY: return "A few seconds after you pause, the story and details of what you are watching come up.";
    case AJ_STALKER_PORTAL: return "The portal's channels show up in the TV guide, alongside the ones from addons. Address with no http:// and no trailing slash: my-portal.example.tv:8080";
    case AJ_STALKER_MAC: return "The MAC your provider registered for you. It is a credential: it works like a password, and this screen only ever shows it masked.";
    case AJ_STALKER_CLEAR: return "Erases the portal and the MAC for this profile, and its channels leave the guide. Signing out erases them too.";
    case AJ_XTREAM_SERVER: return "The address and port your provider gave you, without http:// and without a trailing slash: my-server.tv:8080. Channels show up in the TV Guide once username and password are filled in.";
    case AJ_XTREAM_USER: {
      // #88: the list row cuts at ~360 px; the full value lives here in the help
      // panel, where there is plenty of width to read/check it.
      static char buf[220];
      const char *u = xtream_user();
      if (strcmp(u, "-")) {
        snprintf(buf, sizeof buf, i18n("The username of your Xtream subscription.\n\nNow: %s"), u);
        return buf;
      }
      return "The username of your Xtream subscription.";
    }
    case AJ_XTREAM_PASSWORD: return "The subscription password. It is a credential: it travels inside every channel URL and never shows in the clear on this screen.";
    case AJ_XTREAM_CLEAR: return "Erases server, username and password for this profile, and the channels leave the guide. Signing out erases them too.";
    case AJ_HIDE_BAD: return "Leaves out movies recorded in a cinema (CAM, TS) and sources with fewer than 3 seeders. A title left with fewer than 3 sources counts as having none, also on posters.";
    case AJ_SOURCE_REFILL: return "How many other sources are tried when the chosen one doesn't open. Each try may add a file to your debrid account.";

    // --- Home
    case AJ_LANDSCAPE: return "Uses the landscape artwork (16:9) instead of the upright poster on rows that have both.";
    case AJ_HERO_FULL: return "The spotlight fills the whole screen behind the rows instead of sitting in a block.";
    case AJ_HERO_BG: return "Where the big pictures come from: behind Home, title pages and Yours, in the screensaver, and on landscape cards. Automatic uses the one your add-on sends.";
    case AJ_HERO_ART_DIF: return "On: the big picture is a different photo from the one on the card, when there is one. Off: both show the same.";
    case AJ_ROW_LIMIT: return "How many rows Home shows. Fewer rows also make Home load faster.";
    case AJ_ROW_ORDER: return "Pick the rows Home shows, their order and the shape of their cards. Continue Watching, your Trakt lists and the Schedule are in there too.";
    case AJ_HERO: return "The large block at the top of Home, with one title's picture and name.";
    case AJ_BINGE: return "On: when a movie ends, the next title in your queue starts by itself. Off: its page opens. Applies to this profile only, on this TV.";
    case AJ_CLEAR_QUEUE: return "Removes every title from this profile's queue. To add or remove a title, hold OK on it.";
    case AJ_RATING_MAX: return "Titles rated above this limit won't play on this profile. It applies to this profile only, on this TV. Titles with no known rating are not blocked.";
    case AJ_MENU_DISCOVER: return "Shows Discover in the top bar, between Search and Library. When off, suggestions are still available in Search.";
    case AJ_LABELS: return "Writes the title under the poster. Most artwork already has the name printed on it.";
    case AJ_SUFFIX_KIND: return "Adds Movie or TV Show to the name of a row, to tell apart the two versions of the same catalog.";
    case AJ_RATINGS_HOME: return "Shows the IMDb rating on the Continue Watching cards.";

    // --- Continuar assistindo
    case AJ_CW_OK: return "What OK does on a resume card: plays from where you left off, or opens the title page. Holding OK opens the menu either way.";
    case AJ_CW_SOURCE: return "Where the row comes from. \"Both\" takes your Nuvio account and fills in what is missing from Trakt.";
    case AJ_CW_THUMB: return "Uses the episode's own picture on the card instead of the show's artwork.";
    case AJ_DET_BLUR_NOT_WATCHED: return "Hides thumbnail detail to avoid spoilers for episodes you have not watched.";
    case AJ_CW_NOT_SHOWN: return "Shows the next episode even before it airs.";
    case AJ_CW_ORDER: return "Most recent first, the way streaming apps do it, or with upcoming episodes in a row of their own.";

    // --- Pagina de detalhe
    case AJ_DET_DATA_FULL: return "Writes the release date in full instead of just the year.";
    case AJ_DET_VEIL: return "How much the dark shade covers the picture on a title page. 100 is the default. 0 shows the picture as it is, and text can get hard to read over bright scenes.";
    case AJ_TRAILER_WHICH: return "Resolution of the trailer video. Maximum uses the highest available for the title; the others are a ceiling, for slower connections.";
    case AJ_TRAILER_ASPECT: return "How much the trailer is zoomed to fill the screen. Cinema zoom removes the black bars of a widescreen trailer; Original shows the whole frame, bars included.";
    case AJ_TRAILER_SOURCE:
#ifdef __EMSCRIPTEN__
      return "Where trailers come from. Automatic tries Apple TV, then iTunes and, without both, YouTube (title page only). A chosen source is the only one tried. On this TV the trailer always plays muted.";
#else
      return "Where trailers come from. Automatic tries Apple TV and, without it, iTunes. A chosen source is the only one tried.";
#endif

    // --- Posteres e cards
    case AJ_EXPAND: return "The focused poster grows and shows its wide picture after a moment at rest.";
    case AJ_EXPAND_DELAY: return "How long the focus must rest before the poster expands.";
    case AJ_PROT_DELAY: return "How long with no key pressed before the screensaver appears. Never during a video. Any key returns; OK opens the title on screen.";
    case AJ_PROT_SOURCE: return "Mix shuffles what you are watching, your list and the Home rows together. A title comes back only after most of the others had their turn. Clock only leaves the screen black with the time moving around. Night clock tells the time with the two eyes: hours on the left, minutes on the right.";
    case AJ_PROT_SWAP: return "How long each picture stays on screen. It slowly zooms and drifts meanwhile.";
    case AJ_PROT_CLOCK: return "24-hour time and the full date, in the corner of the screen.";
    case AJ_PROT_INFO: return "The title's logo or name, with the year and genre, in the corner of the screen.";
    case AJ_PROT_SEE: return "Shows the screensaver now, with the settings above. Press any key to return.";
    case AJ_HERO_ROTATION: return "The spotlight at the top of Home moves to the next title every few seconds. Off, it only changes with the left and right arrows.";
    case AJ_RATINGS_CHART: return "Which per-episode rating feeds the title page's ratings grid and Quality arc. When IMDb has no rating for an episode, Trakt's is used.";
    case AJ_NEXT_AUTO: return "At the end of an episode, the next one starts by itself after a short countdown. When off, the player closes and goes back to the title page.";
    case AJ_OWN_PLAYER:
      if (film_cut_short()) return "The app closed twice while a film was starting this way, so this turned itself off. LG's player plays everything, as before. Turn it on to try once more.";
      return "LG's player shows Dolby Vision in MKV films as HDR10 and leaves TrueHD sound out. On, Roroflix plays those films itself, with both. When it can't play one, LG's player takes over at the same place.";
    case AJ_NEXT_CARD: return "When the small card with the next episode comes up. The start of the credits is not known for every episode: then it comes 30 s before the end.";
    case AJ_TRAILER_POSTER: return "After the poster expands, the trailer plays muted inside it. The time until it expands is the setting above. Uses more memory and network.";
    case AJ_BORDER_FOCUS: return "The colored ring that marks the focused card on the Home screen. Turned off, focus is shown by the card size alone.";
    case AJ_PROF: return "Gives posters relief: a lit edge and a sheen that follows the focus.";
    case AJ_RADIUS_DP: return "Controls how rounded the poster corners are.";
    case AJ_QUALITY_IMG: return "How much pixel the artwork carries. High asks for the large version of each image and uses more memory; Low asks for the small one, loads sooner and fits a TV with little RAM.";

    // --- Interface e conta
    case AJ_LANG: return "The language of the whole interface. It does not change subtitle or audio language.";
    case AJ_SOURCE_APP: return "Choose the font for menus, titles and other interface text.";
    case AJ_STYLE20: return "2.0: one picture, one row. 1.6: the look before. Classic: the first one.";
    case AJ_COLOR: return "How much color the background takes. Off keeps it black.";
    case AJ_COLOR_FROM: return "The picture of the title you are on, or always your accent color.";
    case AJ_ONE_ROW: return "The picture fills the screen, with one row under it. Down changes it.";
    case AJ_TONIGHT: return "What you were watching, new episodes and saved movies you can now stream.";
    case AJ_THREE_PLACES: return "Home, Find (Search and Discover) and Yours (Library and Schedule).";
    case AJ_CORNER: return "Back shrinks what is playing into a corner while you browse. The play button in the top bar brings it back.";
    case AJ_SOURCE_TITLES: return "Titles and cards in the interface font, or in the condensed font of the classic look.";
    case AJ_FOCUS_GLOW:
      // The eyes' edge of light takes the place of the glow (eyes_card).
      return settings_eyes() == EYES_ALL && settings_border_focus()
             ? "Gives the focused card on Home a deeper shadow. The glow itself is the eyes' edge of light while Roroflix eyes is on Everything."
             : "A soft glow in the accent color around the focused card.";
    case AJ_FOCUS_DARKENS: return "Cards that are not in focus get a little darker, so the focus stands out from across the room.";
    case AJ_BAR_RIGHT: return "Removes the profile picture from the top bar. To switch profiles, use Accounts > Manage profiles. Off puts it back in the left corner.";
    case AJ_SERVERS: return "Before Roroflix sends anything, the server has to prove that it is the one it says it is. That keeps your logins from somebody in between. One that can't is blocked, and the bell tells you.";
    case AJ_NORD: return "Your NordVPN login, for Live TV channels that only open in their own country and for the switch below. OK tries it out on this TV.";
    case AJ_NORD_ALL: return "Searches, pictures, add-ons and the films themselves go through NordVPN in Sweden. Your internet provider sees only NordVPN, and the services don't see your home. If NordVPN goes down, Roroflix stops and asks you.";
    case AJ_SERVERS_BAD: return "Servers that couldn't prove who they are. If an add-on is among them, it gives you nothing until its maker puts that right, or until you allow it here.";
    case AJ_SUB_CAPS: return "Some English subtitles come in capital letters only. This shows them in normal letters, with capitals for names. It can't change the few that the TV draws itself or that are pictures.";
    case AJ_SUB_CATCH: return "With subtitles off, going back a few seconds turns them on until you reach the point you left, then they turn off again.";
    case AJ_ART_SLIDE: return "On Home, Find and Yours the big picture comes in from the side you press: from the right with Right, from below with Down. Off, it fades in place. Off when Animations is set to Reduced.";
    case AJ_ART_DRIFT: return "The background picture on Home and on title pages moves and zooms very slowly instead of standing still. Off when Animations is set to Reduced.";
    case AJ_READY_LINE: return "Once your add-ons have answered, shows beside Play what will start: resolution, HDR format, Atmos and size.";
    case AJ_PLAYER_LOOK: return "Film light: large words with a row of pictures under each, a bar made of the film's own colors, and time left you can read from the sofa. Round buttons: the small row of icons under the bar. Live channels always use the buttons.";
    case AJ_RECAP: return "When you come back to a show after this long, a card before the episode reminds you of the last one you watched: its picture, what happened and a few of its scenes. OK starts at once, and it starts by itself once you had time to read it. The arrow keys keep it waiting.";
    case AJ_KNOWN_FROM: return "Under an actor's name you see a film or show you have watched them in, on the title page, on the pause screen and in the player's Cast.";
    case AJ_SCENE_CAST: return "The pause screen and the player's Cast put the actors who are in the scene first, with a ring around them. This TV compares the faces in Seekr's preview pictures with photos of the cast while the film plays. Faces that are far away or turned aside are left out, and when it isn't sure of anyone you see the usual cast.";
    case AJ_PLAYER_COLOR: return "The film: each moment of the bar has the color it has on screen, and the scene lights the rest. It needs the Seekr key (Previews on the seek bar, further down); without one, or for a film Seekr doesn't know, the bar takes the title's picture.";
    case AJ_EYES: return "Everything: the eyes sit beside the menu and watch what you select, and the selected card gets their edge of light. Quiet moments: only while a film opens, on empty pages and on Still watching. Never over a film that is playing.";
    case AJ_OPENING: return "The three seconds of Roroflix when the app starts. Any button skips it. Off when Animations is set to Reduced.";
    case AJ_EP_SPOTLIGHT: return "While you move along the episodes, the focused one is shown big above the row: name, runtime, date, rating and synopsis, over the show's art.";
    case AJ_WATCHED_DIM: return "Posters of titles you have finished get darker on Home, so what is left to watch stands out. The focused one shows in full.";
    case AJ_PAGE_TABS: return "Below the episodes, a tab bar: Cast, Ratings, More like this and Details (trailers, comments, studios and quotes). Instead of one long page, only the chosen tab shows.";
    case AJ_EP_THIN: return "Episodes show a clean picture with the name, runtime and rating below it. The synopsis appears on the focused card. Off brings back the card with text over the picture.";
    case AJ_BG_OLED: return "True black behind content and in Settings, best on OLED TVs. Off uses a dark grey.";
    case AJ_THEME: return "The color of highlights and buttons. The picture takes it from each title's logo or art.";
    case AJ_ANIM: return "Use Reduced for gentler movement as you navigate the interface.";
    case AJ_RESOLUTION: return "4K makes text and artwork sharper, but every frame has four times as much to draw, so moving around can stutter. If it does, go back to 1080p. It changes when you close the app and open it again. Films play in 4K either way. Some TVs stay at 1080p.";
    case AJ_PROFILE_ACTIVE: return "Edit account profiles, create another or set a PIN.";
    case AJ_SYNC: return "State of the last exchange with your account: add-ons, progress, collections and preferences.";
    case AJ_ADDONS: return "Scan the QR to install, remove or reorder add-ons on your phone. Then refresh the TV.";
    case AJ_PLUGINS: return "The account's JavaScript repositories. Their sources appear alongside the addons' sources during playback.";
    case AJ_TRAKT: return "Connects your Trakt account to mark what you have watched and use your list.";
    case AJ_TK_LAST: return "When the app last read what you watched on Trakt. It checks by itself every 5 minutes. OK reads everything again right now.";
    case AJ_DEVMODE: return "LG lets a TV keep an app like this one for 41 days at a time. Roroflix starts the 41 days again by itself, so there is nothing for you to do. OK does it now.";
    case AJ_SETUP_COPY: return "If the TV ever deletes the app, this copy brings back your settings, rows, links and keys when you sign in again. It is locked to your Nuvio account. Signing out deletes it. OK makes a new one now.";
    case AJ_SIMKL: return "Connects your Simkl account, an alternative to Trakt for tracking shows.";
    case AJ_QUIT: return "Signs out on this TV and erases the stored session, add-ons, progress and the copy of your setup from here.";
    case AJ_TEX_MB: return "How much memory pictures may use. Automatic goes by what this TV has, and a value above what it supports is capped. Below: what is in use now.";
    case AJ_VERSION_I: return "App version. Roroflix is built on Better Nuvio and Nuvio, under the GPL-3 license.";
    case AJ_SEND_LOG: return "Uploads this session's and the previous session's logs (no passwords, keys or e-mails) to a temporary dpaste.com page that is deleted after 1 day, and shows the link here. Send that link to whoever is helping.";
    case AJ_SEND_AUTO: return "On, the app uploads the log by itself: the previous session's when it opens and this one's every minute. No passwords or keys; it is what finds what freezes Samsung TVs. Turn it off whenever you want.";
    case AJ_DIAGNOSTICS: return "Tests add-on manifests, sources and artwork, measures timings and applies a safe Quality or Performance profile. The test does not mark titles as watched.";
    case AJ_SPEED: return "Measures the speed of your add-ons and sources on this TV and tells you how many GB per movie and per episode play without stalling. It changes no setting.";
    case AJ_TRUEHD: return "Dolby TrueHD is the sound on big Blu-ray copies, and LG's player leaves it out. This looks at whether Roroflix could send it to your soundbar by itself, and plays a short test. Films play as before.";
    case AJ_DOLBY: return "LG's player shows Dolby Vision films in MKV files as plain HDR10. This plays a short 4K clip through a player of Roroflix's own instead, to see if your TV then switches to Dolby Vision. Films play as before.";

    // --- Integracoes
    case AJ_TMDB_ON: return "TMDB enriches titles with overview, cast photos, details and trailers. Turning it off removes all of it at once.";
    case AJ_TMDB_LANG: return "Language of the texts TMDB provides (overview, titles). \"Interface language\" follows the app language.";
    case AJ_TMDB_ART: return "Prefers TMDB's localized poster and backdrop when the title has art in your language.";
    case AJ_TMDB_BASIC: return "Uses TMDB's title and overview instead of the ones from the add-on catalog.";
    case AJ_MDB_ON: return "Gathers ratings from several sources in one place, like Rotten Tomatoes and Metacritic. It needs an MDBList key in your Nuvio account.";
    case AJ_MDB_TRAKT: case AJ_MDB_IMDB: case AJ_MDB_TMDB:
    case AJ_MDB_LETTER: case AJ_MDB_TOMATOES: case AJ_MDB_AUDIENCE:
    case AJ_MDB_META:
      return "Shows or hides this source's ratings everywhere: Home, title page, episodes and the pause screen.";
    // --- The merged rows
    case AJ_M_SIZE: return settings_one_row() ? "How big the cards are on Home, on title pages and in Yours."
                                              : "How big the posters are on Home.";
    case AJ_M_CW_SHAPE: return "A wide picture, or an upright poster like the other rows.";
    case AJ_M_BADGES: return "The best quality your add-ons have for a title (4K, 1080p...), or No sources. They are asked when you stop on a poster, and the answer is kept for a few hours. Quiet: the badge takes its color only on the poster you are on.";
    case AJ_M_ON_PLAY: return "Best source: works on this TV, in your audio language, with the best picture and then the best sound, checking one at a time. First in list: plays the first one your add-ons send, for people who already sort them there. Ask me: opens the list every time. Live channels never ask.";
    case AJ_M_HDR: return "On HDR or Dolby Vision video, pure white glares on an OLED TV. This makes the subtitles, the player controls or both a little darker, on those videos only.";
    case AJ_M_TRAILERS: return "Where a title's trailer starts by itself, muted, a few seconds after you stop on it. Browsing is Home, Find and Yours. Moving on brings the picture back.";
    case AJ_LIVE: return "Watch channels like on a TV, with a guide and your favorites. It gets its own place in the top bar, between Find and Yours. Off, nothing of it runs and nothing of it shows.";
    case AJ_LIVE_SOURCES: return "The links and logins you added. Choose again which countries you want from each, read them again, or remove one.";
    case AJ_LIVE_ADD: return "Scan a code and paste on your phone what you were given: a link, or an address with a username and password. Roroflix works out which it is, and you choose the countries you want here.";
    case AJ_LIVE_SORT: return "Put your favorite channels in the order you want to zap through them.";
    case AJ_LIVE_GUIDE: return "What is on now and later. The guide for the countries you chose is found by itself. If your service gave you a guide link of its own, you can add it here.";
    case AJ_LIVE_START: return "The last channel you watched can start as soon as you open Live TV, or wait until you press OK on a channel.";
    case AJ_LIVE_NUMBERS: return "Shows each channel's number, for a remote with number keys. Your favorites come first.";
    case AJ_SUB_STYLE: return "Size, color, font and background of the subtitles, with a preview. The same choices are in the player.";
    case AJ_SAVED_DEST: return "Where the + on a title saves it, besides the list on this TV.";
    default: return "Use left and right to choose. The preference applies as you change the value.";
  }
}

// WHAT CHANGES IN PRACTICE when this option changes. NULL when there is nothing
// honest to say — inventing a consequence for every row would fill the screen
// with text and teach the person not to read any of it.
//
// Only the consequences the person does NOT guess by looking at the row come in: network
// cost, scope (this TV x the account), and dependency between options.
static const char *effectOption(int op) {
  static char made[500];
  switch (op) {
    case AJ_STYLE20:
      return "Changes the other options of this look too. Each one can still be changed after.";
    case AJ_ONE_ROW:
      return settings_one_row() ? NULL : "What only this layout has is at the end of this page, under Older layout.";
    case AJ_MDB_TOMATOES: case AJ_MDB_META: case AJ_MDB_AUDIENCE: case AJ_MDB_LETTER:
      return !settings_mdblist_on() ? "Comes from MDBList, which is off at the end of this page."
           : extras_mdblist_has_key() ? NULL
           : "Comes from MDBList, and there is no MDBList key in your Nuvio account.";
    case AJ_MDB_ON:
      return extras_mdblist_has_key() ? "Your account has a key." : "There is no key in your account yet.";
    case AJ_VERSION_I:
      return update_new()[0] ? "OK shows what is new and installs it." : NULL;
    case AJ_DEVMODE:
      switch (devmode_state()) {
        case DEVMODE_KNOWN:
          if (devmode_extended() == 0)
            return "Extending it didn't work last time. LG's Developer Mode app on this TV can do it too: press Extend there.";
          if (devmode_said() == 1) return "Done. LG gave this TV the full 41 days again, which is the most there is.";
          if (!devmode_extended_when()) return "LG's own app may show less time: its number only moves when you press Extend there.";
          snprintf(made, sizeof made, "%s %s. %s", i18n("Last extended:"), dayText(devmode_extended_when()),
                   i18n("LG's own app may show less time: its number only moves when you press Extend there."));
          return made;
        case DEVMODE_OVER:
          return "The TV may delete Roroflix the next time it starts. OK opens LG's app: sign in there and turn it on again.";
        case DEVMODE_GUESS:
          return "This TV doesn't let the app see the time left. OK opens LG's Developer Mode app, which extends it.";
        default: return NULL;
      }
    case AJ_SETUP_COPY:
      if (backup_state() == BACKUP_NOWHERE) {
        char why[160];
        backup_refusal(why, sizeof why);
        snprintf(made, sizeof made, "%s%s%s", i18n("There is nothing you need to do, and Roroflix tries again by itself. Without a copy, you would only have to set up this TV again if it ever deleted the app."),
                 why[0] ? " " : "", why[0] ? i18n("The TV's answer:") : "");
        if (why[0]) { size_t k = strlen(made); snprintf(made + k, sizeof made - k, " %s", why); }
        return made;
      }
      if (!backup_when()) return NULL;
      snprintf(made, sizeof made, "%s %s. %s", i18n("Last copied:"), dayText(backup_when()),
               i18n(backup_state() == BACKUP_USB ? "The copy is only up to date while the stick is plugged in."
                                                 : "It is in the TV's own storage, outside the app."));
      return made;
    case AJ_ROW_LIMIT:
      return "Applies to this TV only. More rows make Home take longer to load.";
    case AJ_ROW_ORDER:
      return "Applies to this TV only: it does not change the Home screen on your other devices.";
    case AJ_CW_OK:
      return "Applies to this TV only: it does not change the Home screen on your other devices.";
    case AJ_CW_SOURCE:
      // WITHOUT A LINK, "Simkl" is an empty row. Saying so here, on the row
      // where the choice is made, is what stops Home from just losing the row
      // with no explanation. Same sentence as simkl.h, which the other screens use.
      if (value[op] == AJ_CWF_SIMKL && !simkl_auth_token()[0])
        return "Link Simkl in Accounts: without the link, this row stays empty.";
      // Same for Trakt. The official Nuvio apps keep the Trakt link on the
      // device (it is not in the account's provider credentials) and, with
      // Trakt linked, stop sending progress to the Nuvio account. So on a fresh
      // install both sources are empty until Trakt is linked HERE.
      if (value[op] == AJ_CWF_TRAKT && !trakt_active())
        return "Link Trakt in Accounts: without the link, this row stays empty.";
      if (value[op] == AJ_CWF_BOTH && !trakt_active())
        return "Trakt is not linked on this TV. If you use Trakt on your other devices, link it in Accounts to see what you are watching.";
      return "Applies to this TV only. On change, the row is rebuilt right away.";
    case AJ_NORD_ALL: {
      char at[8];
      if (!is_on(op)) return NULL;
      if (nord_all_paused()) return "Left out until you next start Roroflix, as you chose. Turn this off and on to use NordVPN again now.";
      switch (nord_all_state(NULL)) {
        case NORD_LOOKS: return "Looking for a way through NordVPN\xE2\x80\xA6";
        case NORD_DOWN:  return "There is no way through NordVPN right now, so Roroflix sends nothing. It goes on by itself when there is one.";
        default: break;
      }
      if (!nord_all_seen(at, sizeof at)) return NULL;
      return !strcmp(at, "SE") ? "On now, seen from Sweden. What the TV does by itself, outside Roroflix, isn't covered." :
             "On now, seen from another country. What the TV does by itself, outside Roroflix, isn't covered.";
    }
    case AJ_SERVERS:
      switch (net_check_state()) {
        case NET_CHECK_OFF:     return "Roroflix talks to any server that answers, and can't tell if somebody in between reads along.";
        case NET_CHECK_CLOCK:   return "The TV's clock is wrong, so nothing can be checked right now. Set the date and time in the TV's own settings.";
        case NET_CHECK_NO_LIST: return "The list to check with is missing, so nothing is checked. Installing Roroflix again brings it back.";
        case NET_CHECK_CANT:    return "This TV couldn't check a single server, so nothing is checked until the next start. Settings > This TV > Send log says why.";
        default:                return NULL;
      }
    case AJ_LIVE:
      return settings_live_tv() && !live_sources() ? "There are no channels yet. Add the ones you have a link or a login for." : NULL;
    case AJ_LANG:
      return "On change, the rows are rebuilt so titles come back in the new language.";
    case AJ_SUB_LANGUAGE:
      return "If a title is already open, the subtitle search is redone a moment later.";
    case AJ_PROF:
      return "The most work of all for the TV to draw. Turn it off if scrolling stutters.";
    case AJ_STALKER_CLEAR: case AJ_XTREAM_CLEAR:
      return "Asks for OK twice. To use it again you will need to type everything in again.";
    case AJ_QUIT:
      return "Asks for OK twice. To come back you need to sign in again with the QR code.";
    case AJ_SAVED_DEST:
      if (value[op] == AJ_SAVED_SIMKL && !simkl_auth_token()[0])
        return "Link Simkl first: without the link, + saves only to this TV's list.";
      return NULL;
    default: return NULL;
  }
}

// ONE CATEGORY PER PAGE (owner, 20/09/2026: "separate by categories instead of
// showing everything at once"). The list draws only the category of the focused
// option, so an option's y is measured from the top of its OWN category — and
// switching category zeroes the scroll (settings_update).
// HEIGHT OF EACH ITEM IN THE LIST, and the position of each measured from the top of
// the category. One place for the scroll and for the drawing loop in settings_draw:
// two calculations of the same layout are two chances to disagree, and when they
// disagree the scroll stops on the wrong row.
static float heightItem(int i) {
  if (!visible(i)) return 0.0f;
  switch (SCREEN[i].kind) {
    case IT_SEC: return AJ_SEC_HEADER;
    case IT_ROT: return AJ_SUB_HEADER;
    default:     return SCREEN[i].op == AJ_THEME ? AJ_THEME_H + AJ_LINE_GAP
                                             : AJ_LINE_H + AJ_LINE_GAP;
  }
}
static float yOfItem(int item) {
  int s = secOfItem[item], i;
  float y = 0.0f;
  for (i = secIni[s]; i < item && i < secEnd(s); i++) y += heightItem(i);
  return y;
}
static float heightFocus(int i) { return SCREEN[i].op == AJ_THEME ? AJ_THEME_H : AJ_LINE_H; }

// Key inside the rows sheet.
//
// THE GESTURE. "OK to pick up, up/down to move, OK to drop" is the standard for
// reordering on TV and is what the sheet uses — but only in the FIRST column, the name one.
// If OK picked up in any column, no key would be left to turn on,
// turn off and swap the card: the remote's coloured keys do not reach both targets
// (on webOS only blue has a known scancode, and on Tizen red is already the
// shell's diagnostics panel), and left/right are the navigation between
// columns. So: left/right choose THE COLUMN, OK acts ON THE COLUMN, and the
// name column is the move handle. The sheet writes this on the screen.
// REACTING TO A CHANGE IN THE SHEET. Changing the order/on-off only saved
// the preference — the home kept the old arrangement and the "Fora do limite" label
// stayed stuck, because inHome is only re-marked when the home remounts. Two
// reactions, from cheap to expensive:
//
// 1. desc_rebuild_rows(): no network, reapplies order/limit over what was already
//    downloaded. It solves at once everything that already has data on the device.
// 2. desc_repeat(): a row promoted into the limit that was never
//    fetched (seen in the declaration, never inHome) has no saved
//    item — there is nothing for the remount to draw. Only a network cycle brings it. It sweeps only
//    the first `limite` positions: outside it, it would stay cut anyway,
//    and the cycle would be paid for with no effect.
static void rowsReact(void) {
  int i, ceiling = row_limit(), n = row_n();
  desc_rebuild_rows();
  for (i = 0; i < n && i < ceiling; i++)
    if (!row_line_hidden(i) && row_line_view(i) && !row_line_in_home(i)) {
      printf("[settings] %d within the limit without data: network cycle\n", i);
      fflush(stdout);
      desc_repeat();
      return;
    }
}

// TWO TABS: "Na Home" and "Fora da Home". The owner's drawing.
//
// The previous single list mixed everything — 192 rows with enabled ones in the middle,
// disabled ones, an addon that vanished, search catalogues — and the person could not find the
// 16 that matter (report from @rawldon: "the active ones should be grouped at
// the top"). Now:
//
//   NA HOME      the enabled ones, in the order the home builds them. Up to `limite` of them
//                are on the home; those past the limit are IN THE QUEUE, below
//                a separator, and come in on their own when someone leaves. Here you
//                reorder, remove and choose card and size.
//
//   FORA DA HOME everything that is off, grouped by addon and in alphabetical
//                order, with a jump by letter when holding up/down. OK
//                adds: it goes on the home if it fits, otherwise it goes into the queue — and the
//                screen SAYS "Home cheia".
//
// The queue is not a new structure: it is the usual order read another way (see
// row_state in rows.h). Everything stays in the same file, now per profile.
static int rowTab;                    // 0 = On Home, 1 = Off Home
static int rowInBar;                // focus on the tab bar
// ROW_MAX + 1: the "Na Home" tab writes the HIGHLIGHT before the rows, and with the
// table full (320) the list would have 321 entries. One more here costs 4 bytes and
// removes an overflow that would only show up on the TV of someone with too many addons.
static int rowList[ROW_MAX + 1];     // fil_* indices of the current tab, in screen order
static int rowListN;
static int rowSep;                    // position in the list where the queue starts (-1 = none)
static char   rowNotice[120];          // "Home cheia..." por alguns segundos
static Uint32 rowNoticeUntil;
// Jump by letter: up/down HELD. The firmware repeats the KEYDOWN; three
// consecutive repeats within ROW_BURST_MS become a jump to the next letter.
static Uint32 rowUltKey; static int rowBurst; static SDL_Keycode rowBurstKey;
#define ROW_BURST_MS   260
#define ROW_BURST_MIN    3

static void rowNotify(const char *txt) {
  snprintf(rowNotice, sizeof rowNotice, "%s", txt);
  rowNoticeUntil = SDL_GetTicks() + 2600;
}

// Order of the "Fora" tab: origin (app, collection, catalogue), then addon, then
// title — all three case-insensitive. Stable: a tie stays in list order.
static int rowOutsideGrouped = 1;   // aba "Fora": por addon (1) ou alfabetica unica (0)
static int rowCmpOutside(const void *pa, const void *pb) {
  int a = *(const int *)pa, b = *(const int *)pb, c;
  if (rowOutsideGrouped) {
    // Addon first; a collection group goes into its addon when it has one
    // (col_group_addon), otherwise it stays in the "Colecao" block with those without an addon.
    c = strcasecmp(row_line_addon(a), row_line_addon(b));
    if (c) return c;
    c = row_line_origin(a) - row_line_origin(b);
    if (c) return c;
  }
  c = strcasecmp(row_title(a), row_title(b));
  if (c) return c;
  return a - b;
}

// THE HIGHLIGHT IS A ROW OF THE LIST, with its own index.
//
// It is not a row (it has no catalogue, does not enter the queue, does not move), but
// the person looks for it where they look for the rows — that was the request: "in reorder
// there has to be the hero so I can replace it and put whatever I want there". Coming in as a
// SENTINEL inside rowList, instead of shifting everyone else's positions,
// keeps navigation, scrolling, the letter jump and dragging exactly
// as they were: all of that already goes through rowIdx, and every path that acts on a
// row already had the `if (idx < 0) return` that the footer button required.
#define AJ_ROW_HIGHLIGHT (-2)

static void rowBuildList(void) {
  int i, n = row_n();
  rowListN = 0; rowSep = -1;
  if (rowTab == 0) {
    rowList[rowListN++] = AJ_ROW_HIGHLIGHT;
    for (i = 0; i < n; i++) {
      int e = row_state(i);
      if (e == ROW_OUTSIDE) continue;
      if (e == ROW_IN_QUEUE && rowSep < 0) rowSep = rowListN;
      rowList[rowListN++] = i;
    }
  } else {
    for (i = 0; i < n; i++) if (row_state(i) == ROW_OUTSIDE) rowList[rowListN++] = i;
    qsort(rowList, (size_t)rowListN, sizeof *rowList, rowCmpOutside);
  }
  { int max = rowListN + (rowTab == 1 ? 1 : 0);
    if (rowFocus > max) rowFocus = max; }
  if (rowFocus < 0) rowFocus = 0;
}

// Screen row -> index in fil_*. -1 on the button (tab 0, position rowListN).
static int rowIdx(int pos) {
  return (pos >= 0 && pos < rowListN) ? rowList[pos] : -1;
}

// First "sorting" letter of the title, in upper case; digit and symbol become '#'.
static char rowLetter(int i) {
  const char *t = row_title(i);
  unsigned char c = (unsigned char)(t && t[0] ? t[0] : '#');
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 'A' && c <= 'Z') return (char)c;
  return '#';
}

// Label of the highlight's source, for the value column.
static const char *heroSourceLabel(void) {
  const char *f = row_hero_source();
  int i, n;
  if (!f[0]) return i18n("Automatic");
  if (f[0] == '*' && !f[1]) return i18n("Random from the catalog");
  n = row_n();
  for (i = 0; i < n; i++)
    if (!strcmp(row_key(i), f)) return row_title(i);
  // The row left (addon removed). The choice is NOT erased here — see
  // rows.h —, so the label has to say what is happening instead of
  // showing "Automático" and pretending nobody chose anything.
  return i18n("Row unavailable");
}

// Walks the possible sources: automatic, random draw, and each row that is on the
// home, in the order it appears. Rows OFF the home do not come in: the
// highlight would show titles from a row the person turned off.
static void heroSourceCycle(int dir) {
  char ops[ROW_MAX + 2][ROW_KEY];
  int n = 0, i, current = 0, total = row_n();
  snprintf(ops[n++], ROW_KEY, "%s", "");
  snprintf(ops[n++], ROW_KEY, "%s", "*");
  for (i = 0; i < total && n < (int)(sizeof ops / sizeof *ops); i++)
    if (row_state(i) == ROW_IN_HOME)
      snprintf(ops[n++], ROW_KEY, "%s", row_key(i));
  { const char *f = row_hero_source();
    for (i = 0; i < n; i++) if (!strcmp(ops[i], f)) { current = i; break; } }
  current += dir;
  if (current < 0) current = n - 1;
  if (current >= n) current = 0;
  row_set_hero_source(ops[current]);
}

static void eventRows(SDL_Keycode k) {
  int n;
  rowBuildList();
  n = rowListN;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    if (rowTook) {
      // Back with the item in hand UNDOES the move. Dropping and cancelling must be
      // different keys: without cancelling, a wrong move on a TV
      // remote can only be fixed by counting the steps back.
      //
      // The `passos` is not paranoia: if the list shrinks while the item is in
      // hand (logout, or an addon that vanished), row_move returns the SAME index
      // and a `while` with no ceiling gets stuck — it freezes the app with the remote in the
      // person's hand. With the ceiling, the worst case is the item staying where it is.
      int steps = ROW_MAX + 1;
      int idx = rowIdx(rowFocus);
      while (idx >= 0 && idx != rowTookOf && steps-- > 0) {
        int before = idx;
        idx = (rowTook == 2) ? row_move_group(idx, rowTookOf > idx ? 1 : -1)
                              : row_move(idx, rowTookOf > idx ? 1 : -1);
        if (idx == before) break;
      }
      rowTook = 0;
      rowBuildList();
      { int p; for (p = 0; p < rowListN; p++) if (rowList[p] == idx) rowFocus = p; }
    } else {
      rowIsOpen = 0;
    }
    return;
  }

  // TAB BAR: ← → switch the tab, ↓ returns to the list.
  if (rowInBar) {
    if (k == SDLK_LEFT || k == SDLK_RIGHT) {
      rowTab = !rowTab; rowFocus = 0; rowTop = 0; rowField = 0; rowTook = 0;
      rowBuildList();
    } else if (k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      rowInBar = 0;
    }
    return;
  }

  if (k == SDLK_DOWN || k == SDLK_UP) {
    int dir = (k == SDLK_DOWN) ? 1 : -1;
    Uint32 now = SDL_GetTicks();
    // Burst: the same key repeated with no gap.
    if (k == rowBurstKey && now - rowUltKey < ROW_BURST_MS) rowBurst++;
    else rowBurst = 0;
    rowBurstKey = k; rowUltKey = now;

    if (rowTook == 2) { int idx = row_move_group(rowIdx(rowFocus), dir); rowBuildList();
                         { int p; for (p = 0; p < rowListN; p++) if (rowList[p] == idx) rowFocus = p; } return; }
    if (rowTook)      { int idx = row_move(rowIdx(rowFocus), dir); rowBuildList();
                         { int p; for (p = 0; p < rowListN; p++) if (rowList[p] == idx) rowFocus = p; } return; }
    if (k == SDLK_UP && rowFocus == 0) { rowInBar = 1; return; }
    // JUMP BY LETTER on the "Fora" tab: when held, it jumps to the next letter
    // instead of walking row by row — with 200 rows it is the only way to get
    // to the end without holding the finger down for a minute.
    if (rowTab == 1 && rowBurst >= ROW_BURST_MIN && n > 0 && rowFocus < n) {
      int p = rowFocus, letter = rowLetter(rowIdx(rowFocus));
      while (p + dir >= 0 && p + dir < n && rowLetter(rowIdx(p + dir)) == letter) p += dir;
      if (p + dir >= 0 && p + dir < n) p += dir;
      // With no next letter the jump does not move — and then the normal step applies, otherwise the
      // held key never reached the "Atualizar tudo" button at the end of the list.
      if (p != rowFocus) { rowFocus = p; return; }
    }
    // Buttons at the end: tab 0 has "Refresh all" at n; tab 1 has "Group by
    // addon" at n and "Refresh all" at n+1.
    { int max = (rowTab == 0) ? n : n + 1;
      if (rowFocus + dir >= 0 && rowFocus + dir <= max) rowFocus += dir; }
    return;
  }
  rowBurst = 0;

  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    if (rowTook) {
      // With the item in hand, left/right switches between moving the ROW and
      // moving the addon's whole BLOCK. The sheet's text says which mode it is.
      rowTook = (rowTook == 1) ? 2 : 1;
      return;
    }
    if (rowIdx(rowFocus) == AJ_ROW_HIGHLIGHT) {
      // The highlight row has no columns: it has a value, and the arrows
      // change it — the same grammar as the choice rows of the main list.
      heroSourceCycle(k == SDLK_RIGHT ? 1 : -1);
      return;
    }
    if (rowTab == 1 || rowFocus >= n) return;   // just one column; the buttons have no columns
    rowField += (k == SDLK_RIGHT) ? 1 : -1;
    if (rowField < 0) rowField = 0;
    if (rowField > AJ_ROW_FIELDS - 1) rowField = AJ_ROW_FIELDS - 1;
    return;
  }

  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    int idx = rowIdx(rowFocus);
    // UPDATE EVERYTHING: an account sync (addons, collections, settings) and a full
    // discovery pass. It is the button for "I installed/removed an addon on my
    // phone and want to see it here now", without leaving the account or waiting for the cycle.
    // The pruning of ghosts runs inside the pass.
    if ((rowTab == 0 && rowFocus == n) || (rowTab == 1 && rowFocus == n + 1)) {
      sync_start();
      desc_repeat();
      rowNotify(i18n("Refreshing: add-ons, collections and rows — Home rebuilds once, at the end"));
      return;
    }
    if (rowIdx(rowFocus) == AJ_ROW_HIGHLIGHT) { heroSourceCycle(1); return; }
    if (n < 1) return;
    if (rowTab == 1 && rowFocus == n) {
      // GROUP BY ADDON is a toggle of this tab: grouped (default) or
      // a single alphabetical list. On the "Na Home" tab it does not exist — there the order is
      // the home's, and the person is the one who arranges it.
      rowOutsideGrouped = !rowOutsideGrouped;
      rowFocus = 0; rowTop = 0;
      rowBuildList();
      return;
    }
    if (rowTab == 1) {
      // ADD. Fits: it goes on the home. Does not fit: it goes into the queue, and the screen says so.
      int est = -1;
      if (idx < 0) return;
      row_add(idx, &est);
      if (est == ROW_IN_QUEUE) {
        char b[120];
        snprintf(b, sizeof b, i18n("Home is full (%d of %d) · queued, moves up when a slot opens"),
                 row_limit(), row_limit());
        rowNotify(b);
      } else rowNotify(i18n("Added to Home"));
      rowsReact();
      rowBuildList();
      if (rowFocus >= rowListN) rowFocus = rowListN - 1;
      if (rowFocus < 0) rowFocus = 0;
      return;
    }
    if (idx < 0) return;
    switch (rowField) {
      case 0: if (!rowTook) { rowTook = 1; rowTookOf = idx; }
              else { rowTook = 0;
                     // Dropped in a different place: the home does not know yet.
                     if (idx != rowTookOf) rowsReact(); }
              break;
      case 1: // REMOVE: goes to "Fora da Home"; whoever was in the queue moves up.
              row_remove(idx);
              rowNotify(i18n("Removed from Home"));
              rowsReact(); rowBuildList();
              if (rowFocus >= rowListN) rowFocus = rowListN > 0 ? rowListN - 1 : 0;
              break;
      case 2: if (row_accepts_kind(idx)) { row_cycle_kind(idx); rowsReact(); } break;
      default: row_cycle_size(idx); break;
    }
  }
}

// ONE STEP IN THE VALUE OF OPTION `op` (dir = +1 or -1), with everything the change
// has to trigger, and the saving. One place for the edit-mode arrows and
// for the switch's OK: two paths to the same value were two lists
// of side effects to keep equal.
static void applyChoice(int op, int new_one) {
  int prev = value[op];
  if (new_one == prev || new_one < 0 || new_one >= nValues(op)) return;
  value[op] = new_one;
  mergedWrite(op, new_one);
  // The language choice only applies when it reaches langs.c.
  if (op == AJ_SUB_LANGUAGE || op == AJ_AUD_LANGUAGE) applyLang(op);
  if (op == AJ_LANG) desc_repeat();
  if (op == AJ_OWN_PLAYER && is_on(op)) { film_again(); film_prepare(); }
  if (op == AJ_SERVERS) net_check(is_on(op));
  if (op == AJ_NORD_ALL) nord_all(is_on(op));
  if (op == AJ_LIVE && !is_on(op)) live_store_stop();   // off means off: nothing stays in memory
  if (op == AJ_SOURCE_APP && !txt_set_source_app(value[op]))
    value[op] = prev;
  if (op == AJ_STYLE20) applyPreset20(new_one);
  if (op == AJ_SOURCE_TITLES) txt_set_editorial(new_one == 1);
  if (op == AJ_BG_OLED) live_color_bg_oled(new_one == 0);
  if (op == AJ_CW_SOURCE) desc_repeat();
  if (op == AJ_CW_ORDER || op == AJ_CW_NOT_SHOWN) desc_redo_resume();
  if (op == AJ_SAVED_DEST) desc_repeat();
  if (op == AJ_RATING_MAX) restriction_set(new_one);
  if (op == AJ_BINGE) queue_set_binge(new_one == 0);
  write_out();
  sync_protect_settings_local();
  screenRefresh();
}

static void changeValue(int op, int dir) {
  const Option *o = &OPTIONS[op];
  if (o->kind == OP_NUMBER) {
    // A number does NOT wrap around: going from 100% to 0% with one extra tap is a
    // jump nobody asks for, and on the TV remote the arrow repeats on its own.
    int v = value[op] + dir * o->step;
    value[op] = limits2(op, v);
    // The row limit does not live in valor[]: rows.c is what saves and queries it.
    // Without this line the number would change on screen and the home would not.
    if (op == AJ_ROW_LIMIT) {
      row_set_limit(value[op]);
      value[op] = row_limit();
    }
    // The image ceiling applies immediately.
    if (op == AJ_TEX_MB) tex_set_budget_mb(settings_tex_mb());
  } else {
    int n = nValues(op);
    if (n <= 0) return;
    if (op == AJ_THEME) {
      int pos = themePos(value[op]);
      if (pos < 0 || pos >= n) pos = 0;
      applyChoice(op, themeIndex((pos + (dir > 0 ? 1 : n - 1)) % n));
    } else applyChoice(op, (value[op] + (dir > 0 ? 1 : n - 1)) % n);
    return;
  }
  write_out();   // saves on every change: there is no "save" button on this screen
  // #85 (rest): the TV reads the account's layout blob but does not write it. Without
  // this, the next startup reapplied the old blob and undid width,
  // rounding, depth and accent colour changed only on the TV.
  // It does NOT go inside write_out(): the account blob also calls write_out() and
  // must not mark the TV as the "source of truth" for having received the account.
  sync_protect_settings_local();
}

// Only the Ligado/Desligado choices are switches. All the other
// choices open the full list on OK.
static int ehSwitch(int op) {
  return op >= 0 && OPTIONS[op].kind == OP_CHOICE && OPTIONS[op].values == V_ON;
}

#define AJ_CHOICE_VISIBLE 7
static void openChoice(int op) {
  int n = nValues(op);
  choiceOp = op;
  choiceFocus = value[op];
  if (choiceFocus < 0 || choiceFocus >= n) choiceFocus = 0;
  choiceTop = choiceFocus > AJ_CHOICE_VISIBLE - 1
              ? choiceFocus - (AJ_CHOICE_VISIBLE - 1) : 0;
  choiceIsOpen = 1;
}

static void eventChoice(SDL_Keycode k) {
  int n = nValues(choiceOp);
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) { choiceIsOpen = 0; return; }
  if (k == SDLK_UP && choiceFocus > 0) choiceFocus--;
  else if (k == SDLK_DOWN && choiceFocus < n - 1) choiceFocus++;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    choiceIsOpen = 0;
    applyChoice(choiceOp, choiceFocus);
    return;
  }
  if (choiceFocus < choiceTop) choiceTop = choiceFocus;
  if (choiceFocus >= choiceTop + AJ_CHOICE_VISIBLE)
    choiceTop = choiceFocus - AJ_CHOICE_VISIBLE + 1;
}

static void eventFavorites(SDL_Keycode k) {
  int n = lang_favorite_n() + 2; // All, languages and Done
  // BACK KEEPS THE TICKS (Roro, 05/12/2026: "I choose only English, go back,
  // it still says All"). Back used to cancel, and the only way to save was
  // a "Done" row below thirty languages. Back and Done now both save.
  int save = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE;
  if (!save && k == SDLK_UP && favoritesFocus > 0) favoritesFocus--;
  else if (!save && k == SDLK_DOWN && favoritesFocus < n - 1) favoritesFocus++;
  else if (save || k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (!save && favoritesFocus == 0) favoritesTemp = -1;
    else if (save || favoritesFocus == n - 1) {
      lang_favorites_set(favoritesTemp);
      write_out();
      subtitleWait = 0.7f;
      sync_protect_settings_local();
      favoritesIsOpen = 0;
      return;
    } else {
      int bit = 1 << (favoritesFocus - 1);
      favoritesTemp = favoritesTemp < 0 ? bit : (favoritesTemp ^ bit);
      if (!favoritesTemp) favoritesTemp = -1;
    }
  }
  if (favoritesFocus < favoritesTop) favoritesTop = favoritesFocus;
  if (favoritesFocus >= favoritesTop + AJ_CHOICE_VISIBLE)
    favoritesTop = favoritesFocus - AJ_CHOICE_VISIBLE + 1;
}

static const char *textValue(int op);
// --- SETTINGS SEARCH ---------------------------------------------------------
// Lowercase and accent-free copy, so "legenda" finds "Legendas" and "audio"
// finds "Áudio". Only the Latin-1 letters Portuguese uses are folded; any
// other byte is kept, which still matches itself.
static void fold(const char *src, char *dst, size_t cap) {
  static const char *of = "àáâãäçèéêëìíîïñòóôõöùúûüýÀÁÂÃÄÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝ";
  static const char *to = "aaaaaceeeeiiiinooooouuuuyaaaaaceeeeiiiinooooouuuuy";
  size_t w = 0;
  while (src && *src && w + 1 < cap) {
    unsigned char c = (unsigned char)*src;
    if (c == 0xC3 && src[1]) {
      const char *p; int k = 0;
      for (p = of; *p; p += 2, k++)
        if (p[0] == src[0] && p[1] == src[1]) break;
      dst[w++] = *p ? to[k] : '?';
      src += 2;
      continue;
    }
    dst[w++] = (char)tolower(c);
    src++;
  }
  dst[w] = 0;
}
// Every word of the query (split on spaces) must be in `alvo`.
static int matchWords(const char *target, const char *query) {
  char word[64];
  const char *p = query;
  while (*p) {
    size_t n = 0;
    while (*p == ' ') p++;
    while (*p && *p != ' ' && n + 1 < sizeof word) word[n++] = *p++;
    word[n] = 0;
    if (n && !strstr(target, word)) return 0;
    while (*p && *p != ' ') p++;
  }
  return 1;
}
static int itemDaOption(int op) {
  int i;
  for (i = 0; i < AJ_N_SCREEN; i++) if (SCREEN[i].kind == IT_OPC && SCREEN[i].op == op) return i;
  return -1;
}
// The label above an option ("Color", "Trailers"), or -1.
static int labelOfItem(int i) {
  while (i >= 0 && SCREEN[i].kind == IT_OPC) i--;
  return i >= 0 && SCREEN[i].kind == IT_ROT ? i : -1;
}
static void fetch(void) {
  char q[FIELD_MAX + 1], target[2048];
  int i;
  fold(searchTxt, q, sizeof q);
  searchN = 0;
  { const char *p = q; while (*p == ' ') p++; if (!*p) return; }
  for (i = 0; i < AJ_N_SCREEN && searchN < (int)(sizeof searchOps / sizeof *searchOps); i++) {
    char together[2048];
    int op, s, g;
    if (!focusable(i)) continue;
    op = SCREEN[i].op;
    s = secOfItem[i]; g = labelOfItem(i);
    // Both languages: the person may think of the Portuguese name the app
    // shipped with or the English one on screen.
    snprintf(together, sizeof together, "%s %s %s %s %s %s %s",
             OPTIONS[op].label2, i18n(OPTIONS[op].label2),
             helpOption(op), i18n(helpOption(op)),
             SCREEN[secIni[s]].title_text ? i18n(SCREEN[secIni[s]].title_text) : "",
             g >= 0 && SCREEN[g].title_text ? SCREEN[g].title_text : "",
             g >= 0 && SCREEN[g].title_text ? i18n(SCREEN[g].title_text) : "");
    fold(together, target, sizeof target);
    if (matchWords(target, q)) searchOps[searchN++] = op;
  }
  // Names that match go before rows that only match in their help sentence.
  { int a, b, nameA, nameB, t;
    char n1[256];
    for (a = 1; a < searchN; a++)
      for (b = a; b > 0; b--) {
        char j2[512];
        snprintf(j2, sizeof j2, "%s %s", OPTIONS[searchOps[b]].label2, i18n(OPTIONS[searchOps[b]].label2));
        fold(j2, n1, sizeof n1); nameB = matchWords(n1, q);
        snprintf(j2, sizeof j2, "%s %s", OPTIONS[searchOps[b - 1]].label2, i18n(OPTIONS[searchOps[b - 1]].label2));
        fold(j2, n1, sizeof n1); nameA = matchWords(n1, q);
        if (!(nameB && !nameA)) break;
        t = searchOps[b]; searchOps[b] = searchOps[b - 1]; searchOps[b - 1] = t;
      }
  }
}
static void openFieldSearch(void) {
  fieldSearch = 1;
  field_open("Search settings",
              "Type or say a word, like subtitles, trailer or color.",
              60, 0);
}
#define AJ_SEARCH_VIS 7
// SUBTITLE STYLE: the look the player's own sheet sets (tracks.c), without having to
// open a film for it. Every change applies at once and shows on the sample beside it.
static void eventStyle(SDL_Keycode k) {
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) { styleIsOpen = 0; return; }
  if (k == SDLK_UP && styleFocus > 0) styleFocus--;
  else if (k == SDLK_DOWN && styleFocus < TRACKS_STYLE_N - 1) styleFocus++;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) tracks_style_adjust(styleFocus, 1);
  else if ((k == SDLK_LEFT || k == SDLK_RIGHT) && styleFocus != TRACKS_STYLE_RESTORE)
    tracks_style_adjust(styleFocus, k == SDLK_RIGHT ? 1 : -1);
}

static void eventSearch(SDL_Keycode k) {
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) { searchIsOpen = 0; return; }
  if (k == SDLK_UP && searchFocus > 0) searchFocus--;
  else if (k == SDLK_DOWN && searchFocus < searchN) searchFocus++;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // Row 0 is "Search again"; the results follow it.
    if (searchFocus == 0) { searchIsOpen = 0; openFieldSearch(); return; }
    searchIsOpen = 0;
    focusSearch = 0;
    focusOption(searchOps[searchFocus - 1]);
    return;
  }
  if (searchFocus < searchTop) searchTop = searchFocus;
  if (searchFocus >= searchTop + AJ_SEARCH_VIS) searchTop = searchFocus - AJ_SEARCH_VIS + 1;
}
static void drawSearch(void) {
  int n = searchN + 1, vis = n < AJ_SEARCH_VIS ? n : AJ_SEARCH_VIS, i;
  float lineH = 96.0f, w = 1180.0f;
  float height_px = 150.0f + vis * (lineH + 10.0f) + (searchN ? 150.0f : 70.0f);
  GfxRect screen = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
  GfxRect card = {(NV_SCREEN_W - w) * 0.5f, (NV_SCREEN_H - height_px) * 0.5f, w, height_px};
  float ar, ag, ab;
  char t[FIELD_MAX + 64];
  settings_accent(&ar, &ag, &ab);
  gfx_color(screen, 0, 0, 0, 0, 0.72f);
  gfx_color(card, 28.0f / height_px, 0.075f, 0.078f, 0.088f, 1.0f);
  gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0, 28.0f / height_px, 1.0f, 1.0f, 1.0f, 0.10f);
  gfx_icon((GfxRect){card.x + 46.0f, card.y + 44.0f, 40.0f, 40.0f}, "menu_search", 1, 1, 1, 1);
  snprintf(t, sizeof t, "“%s”", searchTxt);
  { TxtLine l = txt_line_cut(TXT_TITLE2, t, 250, 250, 252, 255, w - 360.0f);
    txt_draw(l, card.x + 104.0f, card.y + 42.0f); }
  snprintf(t, sizeof t, searchN == 1 ? i18n("%d result") : i18n("%d results"), searchN);
  { TxtLine l = txt_line(TXT_CAPTION, t, 160, 164, 172, 255);
    txt_draw(l, card.x + w - 48.0f - l.w, card.y + 56.0f); }
  for (i = 0; i < vis; i++) {
    int pos = searchTop + i, focus = pos == searchFocus;
    GfxRect r = {card.x + 34.0f, card.y + 130.0f + i * (lineH + 10.0f), w - 68.0f, lineH};
    int c = focus ? AJ_TEXT_DARK : 240, c2 = focus ? AJ_TEXT_DARK2 : 160;
    if (focus) gfx_color(r, 22.0f / lineH, ar, ag, ab, 1.0f);
    else gfx_color(r, 22.0f / lineH, 0.115f, 0.12f, 0.135f, 1.0f);
    if (pos == 0) {
      TxtLine l = txt_line(TXT_CALLOUT, i18n("Search again"), c, c, c, 255);
      txt_draw(l, r.x + 34.0f, r.y + (r.h - l.h) * 0.5f);
      continue;
    }
    { int op = searchOps[pos - 1], it = itemDaOption(op);
      int s = it >= 0 ? secOfItem[it] : 0, g = it >= 0 ? labelOfItem(it) : -1;
      const char *val = OPTIONS[op].kind == OP_ACTION ? "" : textValue(op);
      char where[256];
      TxtLine v = txt_line_cut(TXT_CALLOUT, val ? val : "", c2, c2, c2, 255, 300.0f);
      TxtLine name_str = txt_line_cut(TXT_CALLOUT, OPTIONS[op].label2, c, c, c, 255, r.w - 110.0f - v.w);
      if (g >= 0 && SCREEN[g].title_text)
        snprintf(where, sizeof where, "%s  ›  %s", i18n(SCREEN[secIni[s]].title_text), i18n(SCREEN[g].title_text));
      else snprintf(where, sizeof where, "%s", i18n(SCREEN[secIni[s]].title_text));
      txt_draw(name_str, r.x + 34.0f, r.y + 14.0f);
      { TxtLine l = txt_line_cut(TXT_CAPTION, where, c2, c2, c2, 255, r.w - 110.0f - v.w);
        txt_draw(l, r.x + 34.0f, r.y + 54.0f); }
      if (v.w) txt_draw(v, r.x + r.w - 34.0f - v.w, r.y + (r.h - v.h) * 0.5f);
    }
  }
  { float y = card.y + 130.0f + vis * (lineH + 10.0f) + 14.0f;
    if (!searchN) {
      TxtLine l = txt_line(TXT_CALLOUT, i18n("Nothing found. Try another word."), 200, 203, 210, 255);
      txt_draw(l, card.x + 48.0f, y);
    } else if (searchFocus > 0) {
      // What the focused option does: the same sentence the list shows.
      txt_block(TXT_CAPTION, helpOption(searchOps[searchFocus - 1]), 200, 203, 210,
                card.x + 48.0f, y, w - 96.0f, 30, 1.0f, 3);
    }
  }
}

void settings_event(const SDL_Event *e) {
  if (live_add_is_open()) { live_add_event(e); return; }
  // THE TYPING MODAL COMES BEFORE EVERYTHING, as in library.c and rec_send.c:
  // while it is up, no key belongs to the options list behind it.
  // Without this line, the D-pad would move the list's focus underneath the modal.
  if (phone_card_is_open()) { phone_card_event(e); return; }
  if (truehd_card_is_open()) { truehd_card_event(e); return; }
  if (dolby_card_is_open()) { dolby_card_event(e); return; }
  if (nord_card_is_open()) { nord_card_event(e); return; }
  if (trusted_card_is_open()) { trusted_card_event(e); return; }
  if (field_is_open()) { field_event(e); return; }
  if (keyboard_is_open()) { keyboard_event(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  screenRefresh();   // what shows may have changed since the last frame

  // A link in progress is a question: while it is up, nothing else on the
  // screen answers to the remote.
  { TraState ta = trakt_auth_state();
    SmkState sa = simkl_auth_state();
    int traActive = (ta == TRA_REQUESTING || ta == TRA_WAITING || ta == TRA_ERROR);
    int smkActive = (sa == SMK_REQUESTING || sa == SMK_WAITING || sa == SMK_ERROR);
    if (traActive || smkActive) {
      if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) {
        if (traActive) trakt_auth_cancel(); else simkl_auth_cancel();
      } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        // OK only redoes the request when there was an error; with the code on screen it
        // does nothing on purpose, so as not to swap the code the person just
        // typed on their phone.
        if (traActive && ta == TRA_ERROR) trakt_auth_begin();
        else if (smkActive && sa == SMK_ERROR) simkl_auth_begin();
      }
      return;
    } }
  // The rows sheet is modal, like the link one above.
  if (rowIsOpen) { eventRows(k); return; }
  if (favoritesIsOpen) { eventFavorites(k); return; }
  if (choiceIsOpen) { eventChoice(k); return; }
  if (styleIsOpen) { eventStyle(k); return; }
  if (searchIsOpen) { eventSearch(k); return; }

  { int go_back = (k == SDLK_ESCAPE || k == SDLK_AC_BACK ||
                  k == SDLK_BACKSPACE || k == SDLK_DELETE);
    // NAVIGATING BETWEEN CATEGORIES WITH THE KEY THE REMOTE HAS.
    //
    // The sections shortcut was PgUp/PgDn, and on a TV remote those two keys
    // DO NOT EXIST. The coloured ones will not do — on webOS only blue has a known
    // scancode and on Tizen red is the shell's diagnostics panel.
    // Back and Left take you from the list to the tabs. On them, left/right
    // change category, down/OK enter and up reaches the global navigation.
    if (focusIndex) {
      if (go_back) { quit = 1; return; }
      // The categories are a COLUMN now (1.6 layout): up/down walk it, up
      // from the first one reaches the global navigation, right/OK enter.
      // The search magnifier sits above the first category: up from the
      // first one reaches it, up again reaches the global navigation.
      if (focusSearch) {
        if (k == SDLK_UP) { focusSearch = 0; quit = 1; return; }
        if (k == SDLK_DOWN || k == SDLK_RIGHT) { focusSearch = 0; return; }
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { openFieldSearch(); return; }
        return;
      }
      if (k == SDLK_UP) { if (secCurrent > 0) focusSection(secCurrent - 1); else focusSearch = 1; return; }
      if (k == SDLK_DOWN) { if (secCurrent < nSections - 1) focusSection(secCurrent + 1); return; }
      if (k == SDLK_LEFT) return;
      if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        focusIndex = 0; return;
      }
      return;
    }
    // BACK GOES UP ONE LEVEL AT A TIME: it releases editing, then goes from the list
    // to the categories. Each tap undoes exactly the last "enter".
    if (go_back) {
      if (emEdition) { emEdition = 0; return; }
      focusIndex = 1; quitArmed = 0;
      return;
    } }

  if (k == SDLK_DOWN || k == SDLK_UP) {
    if (k == SDLK_UP && focusItem == firstDaSection(secCurrent) &&
        !emEdition) { focusIndex = 1; return; }
    // Navigating CONFIRMS the edit (the value was already saved on every tap) — like
    // OK, and not like a cancel, which the list does not have. focus_on() releases.
    // It moves only within the category: moving to the next is in the index, and the
    // list shows one category at a time.
    int dir = (k == SDLK_DOWN) ? 1 : -1, i;
    for (i = focusItem + dir; i > secIni[secCurrent] && i < secEnd(secCurrent); i += dir)
      if (focusable(i)) { focus_on(i); break; }
    emEdition = 0;
  }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (focusOp < 0) return;
    // A switch toggles on OK; a choice opens a menu; a number enters editing.
    if (OPTIONS[focusOp].kind != OP_ACTION) {
      if (!mutable(focusOp)) return;
      if (ehSwitch(focusOp)) { changeValue(focusOp, 1); return; }
      if (focusOp == AJ_THEME) { emEdition = !emEdition; return; }
      if (OPTIONS[focusOp].kind == OP_CHOICE) { openChoice(focusOp); return; }
      if (OPTIONS[focusOp].kind == OP_NUMBER) emEdition = !emEdition;
      return;
    }
    if (!acts(focusOp)) return;
    if (focusOp == AJ_ROW_ORDER) {
      rowIsOpen = 1; rowFocus = 0; rowField = 0; rowTook = 0; rowTop = 0;
      rowTab = 0; rowInBar = 0; rowNotice[0] = 0;
      // What went past the limit without being asked goes to "Fora da Home"
      // before the list appears — see row_normalize.
      row_normalize();
      emEdition = 0;
      return;
    }
    if (focusOp == AJ_SUB_STYLE) { styleIsOpen = 1; styleFocus = 0; return; }
    if (focusOp == AJ_SUB_FAVORITES) {
      favoritesIsOpen = 1; favoritesFocus = favoritesTop = 0;
      favoritesTemp = lang_favorites_mask();
      return;
    }
    if (focusOp == AJ_LIVE_ADD) { live_add_open(); return; }
    if (focusOp == AJ_LIVE_SOURCES) { live_add_sources_open(); return; }
    if (focusOp == AJ_LIVE_SORT) { if (live_tv_sort) live_tv_sort(); return; }
    if (focusOp == AJ_LIVE_GUIDE) {
      askingGuide = ASK_GUIDE;
      if (!liveGuidePhone()) liveGuideType();
      return;
    }
    if (focusOp == AJ_SERVERS_BAD) { trusted_card_open(); return; }
    if (focusOp == AJ_NORD) { if (nord_ready()) nord_card_open(); else nordAsk(); return; }
    if (focusOp == AJ_SEEKR_KEY) {
      askingGuide = 0;
      if (!seekrPhone(NULL)) seekrType();
      return;
    }
    if (focusOp == AJ_VERSION_I) { update_open(); return; }
    if (focusOp == AJ_DEVMODE) { devmode_extend(); return; }
    if (focusOp == AJ_SETUP_COPY) { backup_now(); return; }
    if (focusOp == AJ_SEND_LOG) { notices_send_log_current(); return; }
    if (focusOp == AJ_PROFILE_ACTIVE) { askedSwapProfile = 1; return; }
    if (focusOp == AJ_ADDONS) { askedAddons = 1; return; }
    if (focusOp == AJ_PLUGINS) { askedPlugins = 1; return; }
    if (focusOp == AJ_DIAGNOSTICS) { askedDiagnostics = 1; return; }
    if (focusOp == AJ_SPEED) { askedSpeed = 1; return; }
    if (focusOp == AJ_TRUEHD) { truehd_card_open(); return; }
    if (focusOp == AJ_DOLBY) { dolby_card_open(); return; }
    if (focusOp == AJ_CLEAR_QUEUE) { queue_clear(); return; }
    if (focusOp == AJ_PROT_SEE) { screensaver_show(); return; }
    if (focusOp == AJ_STALKER_PORTAL || focusOp == AJ_STALKER_MAC) {
      int mac = focusOp == AJ_STALKER_MAC;
      stField = focusOp;
      // The current value goes back into the field: changing a portal's port must not
      // force retyping the whole address on the D-pad. The MAC is the exception —
      // it is never returned in clear, not even to the owner, because the modal
      // stays on screen and the screen becomes a photo.
      keyboard_open_with(mac ? "Portal MAC" : "Stalker portal (MAC)",
                        mac ? "Format 00:1a:79:xx:xx:xx"
                            : "Address and port, no http://",
                        mac ? 17 : 48,
                        mac ? ST_ALPHA_MAC : ST_ALPHA_PORTAL,
                        (!mac && stalker_configured()) ? stalker_portal_short() : NULL);
      return;
    }
    // The first OK only arms (see asksConfirmation); the second acts.
    if (asksConfirmation(focusOp) && quitArmed != focusOp) { quitArmed = focusOp; return; }
    quitArmed = 0;
    if (focusOp == AJ_STALKER_CLEAR) { stalker_forget(); return; }
    if (focusOp == AJ_XTREAM_SERVER || focusOp == AJ_XTREAM_USER || focusOp == AJ_XTREAM_PASSWORD) {
      int srv = focusOp == AJ_XTREAM_SERVER, sen = focusOp == AJ_XTREAM_PASSWORD;
      stField = focusOp;
      // Server and user go back into the field (fixing one letter must not
      // force retyping everything on the D-pad); the password does not — the modal stays on
      // screen and the screen becomes a photo.
      keyboard_open_with(srv ? "Xtream server" : sen ? "Xtream password" : "Xtream username",
                        srv ? "Address and port, no http://" : sen ? "As your provider gave it" : "As your provider gave it",
                        srv ? 64 : 48,
                        srv ? ST_ALPHA_PORTAL : XT_ALPHA_ACCOUNT,
                        srv ? (strcmp(xtream_server_short(), "-") ? xtream_server_short() : NULL)
                            : (!sen && strcmp(xtream_user(), "-")) ? xtream_user() : NULL);
      return;
    }
    if (focusOp == AJ_XTREAM_CLEAR) { xtream_forget(); return; }
    if (focusOp == AJ_TRAKT) { trakt_auth_begin(); return; }
    if (focusOp == AJ_TK_LAST) { if (trakt_active()) trakt_watched_sync_now(); return; }
    if (focusOp == AJ_SIMKL) { simkl_auth_begin(); return; }
    if (focusOp == AJ_QUIT) {
      // Signing out erases the session from disk. It only gets here on the SECOND OK (see
      // asksConfirmation, above): the first arms and the row says what the
      // next does; any movement disarms (focar).
      backup_forget();       // the account's number names it, so before the session goes
      session_quit();
      trakt_auth_forget();
      simkl_auth_forget();
      simkl_forget();
      // The order and the on/off of the rows belong to the home of WHOEVER LEFT, like the
      // order that comes from the account (see cat_order_forget). Without this, the next
      // person inherits the home built by the previous one.
      row_forget();
      // The PINNED lists also belong to the account that left: a Trakt list
      // pinned in the Library would stay there, with the name of whoever went away, and
      // its row on the home would try to fetch items with the new token.
      lst_forget_account();
      // The session alone is not enough: addons, Trakt, profile and progress would be left
      // for the next person. See the header of sync_forget_user.
      sync_forget_user();
      quit = 1;   // goes back to the home, which falls to login on the next frame
    }
  }
  else if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) {
    int s = secCurrent + (k == SDLK_PAGEDOWN ? 1 : -1);
    if (s >= 0 && s < nSections) focusSection(s);
  }
  else if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    // Outside edit mode the arrows touch no value — OK is the entrance
    // door (see the note on emEdition). LEFT, outside editing, returns
    // to the category index, which is on the left of the screen.
    if (!emEdition) { if (k == SDLK_LEFT) { focusIndex = 1; quitArmed = 0; } return; }
    if (!mutable(focusOp)) return;
    changeValue(focusOp, (k == SDLK_RIGHT) ? 1 : -1);
  }
}

// What the phone card and the TV's keyboard brought back. The page that adds channels has a
// field of its own (live_add.c), and asks for that result itself.
static void askedField(float dt) {
  switch (phone_card_result()) {
    case PHONE_TYPE:   if (askingGuide == ASK_NORD) nordType(); else if (askingGuide) liveGuideType(); else seekrType(); break;
    case PHONE_REMOVE: if (askingGuide == ASK_NORD) nord_login(""); else if (askingGuide) liveGuideSave(""); else seekr_set_key(""); break;
    default: break;
  }
  field_update(dt);
  { int r = field_result();
    if (r != FIELD_NOTHING && fieldSearch) {
      fieldSearch = 0;
      if (r == FIELD_READY) {
        snprintf(searchTxt, sizeof searchTxt, "%s", field_text());
        fetch();
        searchIsOpen = 1; searchFocus = searchTop = 0;
      }
    } else if (r == FIELD_READY && askingGuide == ASK_NORD) {
      if (!nordSave(field_text())) nordPhone();
    } else if (r == FIELD_READY && askingGuide) {
      if (!liveGuideSave(field_text())) liveGuidePhone();
    } else if (r == FIELD_READY) {
      // Refused: most likely a paste that the TV's keyboard cut. The phone can do it.
      seekrKeyInvalidUntil = seekr_set_key(field_text()) ? 0 : SDL_GetTicks() + 5000;
      if (seekrKeyInvalidUntil && seekrPhone("The TV's keyboard didn't pass on the whole key. Send it from your phone instead."))
        seekrKeyInvalidUntil = 0;
    } }
}

void settings_update(float dt, Uint32 now) {
  (void)now;
  // The rows of Live TV say what the store has. While it is off, not even that is asked.
  if (settings_live_wants()) { live_store_start(); live_store_pump(); }
  screenRefresh();
  live_add_update(dt);
  if (!live_add_is_open()) askedField(dt);
  if (keyboard_is_open()) keyboard_update(dt, now);
  phone_card_update(dt);
  truehd_card_update(dt);
  dolby_card_update(dt);
  if (nord_card_change()) nordAsk();
  if (nordSaved && !phone_card_is_open() && !field_is_open()) { nordSaved = 0; nord_card_open(); }
  nord_card_update(dt);
  trusted_card_update(dt);
  // The result is CONSUMED ON READING (see keyboard.h): reading twice would give
  // KEYBOARD_NOTHING the second time, and that is why the saving happens here, once.
  { int r = keyboard_result();
    if (r == KEYBOARD_READY && stField) {
      if (stField == AJ_STALKER_MAC) stalker_set_mac(keyboard_text());
      else if (stField == AJ_XTREAM_SERVER) xtream_set_server(keyboard_text());
      else if (stField == AJ_XTREAM_USER)  xtream_set_user(keyboard_text());
      else if (stField == AJ_XTREAM_PASSWORD)    xtream_set_password(keyboard_text());
      else if (stField == AJ_SEEKR_KEY) {
        if (!seekr_set_key(keyboard_text()))
          seekrKeyInvalidUntil=SDL_GetTicks()+5000;
        else seekrKeyInvalidUntil=0;
      }
      else                           stalker_set_portal(keyboard_text());
      stField = 0;
    } else if (r == KEYBOARD_CANCELLED) {
      stField = 0;
    } }
  // Rest of the subtitle language choice: see applyLang.
  if (subtitleWait > 0.0f) {
    subtitleWait -= dt;
    if (subtitleWait <= 0.0f) { subtitleWait = 0.0f; addons_subtitles_restart(); }
  }
  for (int i = 0; i < AJ_N_SCREEN; i++) {
    // With focus on the category column the row RESTS: the highlight fill
    // is the focus's, and the focus is on the category — two light
    // surfaces at the same time would say "you are in two places".
    float target = (i == focusItem && !focusIndex) ? 1.0f : 0.0f;
    animItem[i] = settings_animations_reduced() ? target : anim_spring(animItem[i], target, dt,
                            target > animItem[i] ? NV_SPRING_FOCUS : NV_SPRING_BLUR);
  }
  // Scrolls the minimum for the focused item to fit, and brings along what labels it: the
  // category header when it is the first focusable one in it (without that,
  // entering a category shows the row without saying where one is) and the block
  // label right above it — a block that starts off screen becomes a list
  // with no title.
  float top = yOfItem(focusItem);
  if (focusItem == firstDaSection(secCurrent)) top = 0.0f;
  else {
    int i = focusItem - 1;
    while (i > 0 && !visible(i)) i--;
    if (i >= 0 && SCREEN[i].kind == IT_ROT) top -= AJ_SUB_HEADER;
  }
  float base = yOfItem(focusItem) + heightFocus(focusItem);
  float target = scrollY;
  // NEW PAGE: the list becomes another category. The scroll does not animate from
  // one list to the other — it restarts from the top, and the page comes in through
  // `pageA` (a short slide on the list, not on the index).
  { static int secView = -1;
    int secNow = secCurrent;
    if (secNow != secView) {
      if (secView >= 0) { pageA = pageSnap ? 1.0f : 0.0f; pageReady = 0; pageSince = SDL_GetTicks(); }
      pageSnap = 0;
      secView = secNow; scrollY = 0.0f; velY = 0.0f; target = 0.0f;
    } }
  if (pageReady)
    pageA = settings_animations_reduced() ? 1.0f : anim_ramp(pageA, 1.0f, dt, 220.0f);
  base += 14.0f;      // air under the row, and a hint that there is more
  if (base - target > AJ_BASE - AJ_TOP) target = base - (AJ_BASE - AJ_TOP);
  if (top < target) target = top;
  if (target < 0.0f) target = 0.0f;
  // WHOLE HEADER OR NONE. A category that exceeds the height by a little
  // (Avancado, with the speed test and the "Diagnóstico" label) scrolled only
  // about 40 px, and the list's clip cut the category title in half —
  // it looked like a drawing defect. When scrolling, scroll until the header is gone; only if the
  // focused item stays whole on screen (top >= h0).
  { float h0 = yOfItem(firstDaSection(secCurrent));
    if (target > 0.0f && target < h0 && top >= h0) target = h0; }
  scrollY = anim_spring2_reduced(&velY, scrollY, target, dt, NV_SPRING2_SCROLL,
                                settings_animations_reduced());
}

// Takes the row's choice to langs.c. "Da conta" (index 0) sends an empty
// string, which is how langs.c represents "no local choice, follow the account".
static void applyLang(int op) {
  const char *c = lang_option_code(value[op]);
  if (op == AJ_SUB_LANGUAGE) {
    lang_local_subtitle(c);
    // The subtitle list of the loaded title was built with the PREVIOUS language
    // and does not redo itself (see addons_subtitles_restart). But do NOT redo it
    // here, only after the person STOPS fiddling: this function runs on every
    // left/right tap, the list has thirty languages, and on the TV
    // remote the arrow repeats on its own — going through the list would fire dozens of
    // searches, each one querying all the subtitle addons.
    subtitleWait = 0.7f;
  } else {
    // Audio needs nothing equivalent: the audio tracks come from the
    // file being played and the preference only chooses among those that already
    // exist (video.c), without querying the network.
    lang_local_audio(c);
  }
}

// How many values a choice row has. The two language rows are the
// only dynamic ones: the list comes from langs.c and not from the OPCOES table, which is
// const and was written before langs.c existed.
static int nValues(int op) {
  if (op == AJ_SUB_LANGUAGE || op == AJ_AUD_LANGUAGE) return nLanguage > 0 ? nLanguage : 1;
  // Simkl is the last of both lists, and only there in a build that can link it.
  if ((op == AJ_CW_SOURCE || op == AJ_SAVED_DEST) && !cloud_simkl_client()[0]) return OPTIONS[op].n - 1;
  return OPTIONS[op].n;
}

// Text of a row's value. Static buffer because only one row is drawn
// at a time inside drawLine.
static const char *textValue(int op) {
  static char buf[48];
  const Option *o = &OPTIONS[op];
  if (o->kind == OP_READ || o->kind == OP_ACTION) return textRead(op);
  if (o->kind == OP_NUMBER) {
    snprintf(buf, sizeof buf, "%d%s", value[op], o->suffix ? o->suffix : "");
    return buf;
  }
  if (op == AJ_SUB_LANGUAGE || op == AJ_AUD_LANGUAGE) {
    int v = value[op];
    return (v >= 0 && v < nLanguage && V_LANGUAGE[v]) ? V_LANGUAGE[v] : "From account";
  }
  // OUT OF RANGE DOES NOT READ OUTSIDE THE VECTOR.
  //
  // This line was `return o->valores[valor[op]]`, checking nothing, and it was the
  // segfault that the Ajustes harness caught: `valor[]` is a POSITIONAL vector
  // initialised by hand, and a new option inserted in the middle of the enum shifts all
  // the following defaults — the row limit's 7 ended up in a list of
  // two items, and `valores[7]` is garbage that becomes a string pointer.
  //
  // The shift is a separate defect and is fixed right below; THIS
  // guard stays anyway, because `valor[]` also comes from DISK: an
  // ajustes.txt from another version, or hand-edited, brings the app down the first
  // time the row appears on screen. An invalid value has to read as "the
  // first", never as an arbitrary memory address.
  if (!o->values || o->n <= 0) return "";
  { int v = value[op];
    if (v < 0 || v >= o->n) v = 0;
    return o->values[v] ? o->values[v] : ""; }
}

// NO ICON PER ROW. There was one (owner, 20/09/2026), chosen by the option's
// FAMILY — and therefore repeated: the nine Continuar assistindo rows carried
// the same symbol, and so did the fourteen TMDB ones. An icon equal on every row does not
// help find any, and ate 60 px of label. The family is now told
// by the label above the block. The icon stays where it distinguishes: in the
// category column, the Lucide aj_* of SCREEN[]. The per-option map (iconeOpcao, 99 cases, merge of
// 1.5) left with it: with no row to draw it, it only held PNGs in the package.

// THE SURFACE OF A ROW: card-rest at rest; on focus, the
// fill in the accent with the soft halo behind (DESIGN.md: "Foco = linha
// preenchida com a cor de realce, sem anel" — focus = row filled with the accent colour, no ring). `f` is the focus spring (0..1).
static void drawSurface(GfxRect r, float radius, float f, float a) {
  float ar, ag, ab; settings_accent(&ar, &ag, &ab);
  // Rows sit inside the glass card (1.6 layout): no surface of their own
  // until focused.
  (void)radius;
  // Diffuse glow behind the focused row (0.9x the height of slack above
  // and below, alpha 0.35 x spring): the same light as the side menu's pill
  // (21/09/2026). NO side slack: the list is clipped 4 px from the row
  // (settings_draw), and a light that leaked sideways would be cut straight.
  if (f > 0.01f) {
    GfxRect light = { r.x, r.y - r.h * 0.9f, r.w, r.h * 2.8f };
    gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
    gfx_color(r, radius, ar, ag, ab, f * a);
  }
}

// Two-position switch, as in the official app. The larger knob preserves the reading
// of the state from a distance; on focus, the track contrasts with the row's colour.
#define AJ_SWITCH_W 88.0f
#define AJ_SWITCH_H 44.0f
static void drawSwitch(float xDir, float y, float h, int on,
                               int emFocus, float a) {
  GfxRect rail = { xDir - AJ_SWITCH_W, y + (h - AJ_SWITCH_H) * 0.5f,
                     AJ_SWITCH_W, AJ_SWITCH_H };
  GfxRect knob = { rail.x + (on ? AJ_SWITCH_W - 39.0f : 5.0f),
                   rail.y + 5.0f, 34.0f, 34.0f };
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  if (on && !emFocus) gfx_color(rail, 0.5f, ar, ag, ab, a);
  else {
    float c = on && emFocus && !focusDark() ? 0.88f : 0.14f;
    gfx_color(rail, 0.5f, c, c, c, a);
  }
  gfx_rect(rail, 0, GFX_RING, 0, 0.035f, 0, 0.5f,
           emFocus ? 1.0f : 0.52f, emFocus ? 1.0f : 0.52f,
           emFocus ? 1.0f : 0.52f, 0.32f * a);
  { float c = on && emFocus && !focusDark() ? 0.12f :
              on ? 0.98f : 0.58f;
    // An ON switch on the accent track gets the accent's INK for its knob (dark
    // on a white accent), so the knob never vanishes into the track.
    if (on && !emFocus)
      c = settings_accent_ink(NULL, NULL, NULL) > 0.5f ? 1.0f : 0.07f;
    gfx_color(knob, 0.5f, c, c, c, a); }
}

// The colour choice takes a panel of its own: the swatches show the result
// before OK, without creating thirteen new focus targets on the remote. Colour is
// the requested exception: it still changes sideways in the panel itself.
static void drawTheme(float y, float f, float dx, float a) {
  GfxRect panel = { AJ_LIST_X + dx, y, AJ_LIST_W, AJ_THEME_H };
  float ar, ag, ab;
  int chosen = themePos(value[AJ_THEME]), start, j;
  const int visible_ones = 6;
  const float margin = 28.0f, interval = 12.0f;
  float width = (panel.w - 2.0f * margin - (visible_ones - 1) * interval) / visible_ones;
  TxtLine title_text, sub, hint;
  settings_accent(&ar, &ag, &ab);
  if (chosen < 0 || chosen >= AJ_N_THEMES_OPC) chosen = 0;
  gfx_color(panel, 22.0f / panel.h, 0.16f, 0.15f, 0.13f, a);
  if (f > 0.01f)
    gfx_rect(panel, 0, GFX_RING, 0, 0.025f, 0,
             22.0f / panel.h, ar, ag, ab, f * a);
  title_text = txt_line(TXT_CALLOUT, OPTIONS[AJ_THEME].label2, 245, 244, 241, 255);
  sub = txt_line(TXT_CAPTION, i18n("The picture follows each title. Or pick one color"),
                  165, 163, 160, 255);
  hint = txt_line(TXT_CAPTION, emEdition ? i18n("← →   Change the value")
                                           : i18n("OK   Change the value"),
                  174, 170, 162, 255);
  txt_draw_alpha(title_text, panel.x + margin, y + 17.0f, a);
  txt_draw_alpha(sub, panel.x + margin, y + 59.0f, a);
  txt_draw_alpha(hint, panel.x + panel.w - margin - hint.w,
                     y + 22.0f, a);

  start = chosen > visible_ones - 1 ? chosen - (visible_ones - 1) : 0;
  for (j = 0; j < visible_ones && start + j < AJ_N_THEMES_OPC; j++) {
    int idx_ = themeIndex(start + j), active = start + j == chosen;
    float cr = idx_ == AJ_THEME_IMMERSIVE ? ar : THEME_ACCENT[idx_].r;
    float cg = idx_ == AJ_THEME_IMMERSIVE ? ag : THEME_ACCENT[idx_].g;
    float cb = idx_ == AJ_THEME_IMMERSIVE ? ab : THEME_ACCENT[idx_].b;
    GfxRect card = { panel.x + margin + j * (width + interval),
                     y + 105.0f, width, 137.0f };
    GfxRect dot = { card.x + (card.w - 64.0f) * 0.5f,
                        card.y + 18.0f, 64.0f, 64.0f };
    TxtLine name_str;
    gfx_color(card, 18.0f / card.h, 0.055f, 0.052f, 0.047f, a);
    if (active)
      gfx_rect(card, 0, GFX_RING, 0, 0.035f, 0,
               18.0f / card.h, ar, ag, ab, a);
    if (idx_ == AJ_THEME_IMMERSIVE) {
      const char *icon = extras_path_brand_name("cor_dinamica");
      GLuint tex = tex_get_larg(icon, 64.0f);
      if (tex) gfx_rect(dot, tex, GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, a);
      else gfx_color(dot, 0.5f, cr, cg, cb, a);
    } else gfx_color(dot, 0.5f, cr, cg, cb, a);
    if (active) {
      int ink = settings_ink_focus();
      if (idx_ == AJ_THEME_IMMERSIVE)
        gfx_color((GfxRect){dot.x+18,dot.y+18,28,28},0.5f,
                0.08f,0.08f,0.09f,0.70f*a);
      TxtLine check = txt_line(TXT_CALLOUT, "✓", ink, ink, ink, 255);
      if (idx_ == AJ_THEME_IMMERSIVE)
        check = txt_line(TXT_CALLOUT, "✓", 255,255,255,255);
      txt_draw_alpha(check, dot.x + (dot.w - check.w) * 0.5f,
                         dot.y + (dot.h - check.h) * 0.5f, a);
    }
    name_str = txt_line_cut(TXT_CAPTION,
                           idx_ == AJ_THEME_IMMERSIVE ? i18n("Picture") : V_THEME[idx_],
                           active ? 243 : 183,
                           active ? 242 : 182, active ? 239 : 179, 255,
                           card.w - 14.0f);
    txt_draw_alpha(name_str, card.x + (card.w - name_str.w) * 0.5f,
                       card.y + 98.0f, a);
  }
  if (start > 0) {
    TxtLine arrow = txt_line(TXT_HEADLINE, "‹", 235, 231, 222, 255);
    txt_draw_alpha(arrow, panel.x + 5.0f, y + 155.0f, a);
  }
  if (start + visible_ones < AJ_N_THEMES_OPC) {
    TxtLine arrow = txt_line(TXT_HEADLINE, "›", 235, 231, 222, 255);
    txt_draw_alpha(arrow, panel.x + panel.w - 19.0f, y + 155.0f, a);
  }
}

// THREE KINDS OF ROW, THREE TAILS (the rule at the top of the file, now in the
// web's vocabulary): switch = little toggle; list of values,
// number and action = value + chevron "›"; read-only = just the value, no chevron.
static void drawLine(int item, float y, float f, float dx, float aPage) {
  int op = SCREEN[item].op;
  float height_px = op == AJ_THEME ? AJ_THEME_H : AJ_LINE_H;
  if (y + height_px < AJ_TOP - 40.0f || y > AJ_BASE + 40.0f) return;
  // Disappears before crossing the screen title, like the sections of the detail page:
  // text passing under text reads as a blur.
  float a = topFade(y) * aPage;
  if (a <= 0.005f) return;
  if (op == AJ_THEME) { drawTheme(y, f, dx, a); return; }

  int canChange = mutable(op);
  int action = acts(op);
  GfxRect line = { AJ_LIST_X + dx, y, AJ_LIST_W, AJ_LINE_H };
  drawSurface(line, AJ_RADIUS, f, a);
  // Text already rasterised does not change colour, and asking for a rasterisation per spring
  // step would fill the line cache: the colour switches halfway.
  int emFocus = (f > 0.5f);
  if (emFocus) eyes_watch(line.x + line.w * 0.5f, line.y + line.h * 0.5f);

  float aText = a;
  int cr = emFocus ? AJ_TEXT_DARK : ((canChange || action) ? 240 : 192);
  float xDir = line.x + line.w - AJ_PAD;
  float tail;   // width taken by the tail, so the label cuts before it

  if (ehSwitch(op)) {
    drawSwitch(xDir, y, AJ_LINE_H, is_on(op), emFocus, aText);
    tail = AJ_SWITCH_W;
  } else {
    const char *v = textValue(op);
    int cv = emFocus ? AJ_TEXT_DARK2 : (canChange ? 220 : 176);
    // The "›" only where OK leads somewhere: choice, number and action.
    int chevron = op != AJ_SEND_LOG && (canChange || action);
    TxtLine chv = txt_line(TXT_HEADLINE, "\xe2\x80\xba", cv, cv, cv, 255);
    float valueDir = chevron ? xDir - chv.w - 16.0f : xDir;
    TxtLine val = txt_line_cut(TXT_CALLOUT, v, cv, cv, cv, 255, op == AJ_SEND_LOG ? 640.0f : 340.0f);
    float vy = y + (AJ_LINE_H - val.h) * 0.5f;
    tail = xDir - (valueDir - val.w);

    // Fill bar of the numeric row. Without it, "28%" says nothing
    // about where 28 sits in the range — and the web shows a slider for that.
    if (OPTIONS[op].kind == OP_NUMBER) {
      const Option *o = &OPTIONS[op];
      float t = (o->max > o->min)
              ? (float)(value[op] - o->min) / (float)(o->max - o->min) : 0.0f;
      float bw = 200.0f, bh = 4.0f;
      float bx = valueDir - bw;
      // The value and the chevron stay at the centre of the row, at the label's height; the
      // bar goes down into the lower breathing room instead of pushing the value
      // up (it rose 8 px and fell outside the label's reading line).
      float by = y + AJ_LINE_H - 12.0f;
      GfxRect rail = { bx, by, bw, bh };
      GfxRect full  = { bx, by, bw * anim_clamp(t, 0.0f, 1.0f), bh };
      // Over the light focus fill the bar has to be dark.
      float cb = (emFocus && focusDark()) ? 0.08f : 0.94f;
      gfx_color(rail, 0.5f, cb, cb, cb + 0.02f, 0.22f * aText);
      if (full.w > 0.5f)
        gfx_color(full, 0.5f, cb, cb, cb + 0.02f, 0.92f * aText);
      if (bw > val.w) tail = xDir - bx;
    }

    // EDIT MODE: the arrows swap places with the chevron. "◀ value ▶" is
    // the sign that left and right now change the value, and it only exists
    // after OK.
    if (canChange && OPTIONS[op].kind == OP_NUMBER && emEdition && f > 0.02f) {
      TxtLine dir = txt_line(TXT_CAPTION2, "\xe2\x96\xb6", cv, cv, cv, 255);
      TxtLine left = txt_line(TXT_CAPTION2, "\xe2\x97\x80", cv, cv, cv, 255);
      float vd = xDir - dir.w - 16.0f;
      GfxRect pill = { vd - val.w - left.w - 30.0f, y + (AJ_LINE_H - 40.0f) * 0.5f,
                       val.w + left.w + dir.w + 60.0f, 40.0f };
      gfx_color(pill, 0.5f, 0.0f, 0.0f, 0.0f, 0.14f * a);
      txt_draw_alpha(dir, xDir - dir.w, y + (AJ_LINE_H - dir.h) * 0.5f, aText * f);
      txt_draw_alpha(left, vd - val.w - 14.0f - left.w,
                         y + (AJ_LINE_H - left.h) * 0.5f, aText * f);
      txt_draw_alpha(val, vd - val.w, vy, aText);
    } else {
      if (chevron)
        txt_draw_alpha(chv, xDir - chv.w,
                           vy + (val.h - chv.h) * 0.5f - 2.0f, aText);
      txt_draw_ink(TXT_CALLOUT, v, op == AJ_SEND_LOG ? 640.0f : 340.0f, canChange ? 220 : 176,
                   AJ_TEXT_DARK2, f, valueDir - val.w, vy, aText);
    }
  }

  TxtLine rot = txt_line_cut(TXT_CALLOUT, OPTIONS[op].label2, cr, cr, cr, 255,
                                 line.w - AJ_PAD * 2.0f - tail - 28.0f);
  // Two inks, fading: switching halfway left the name out for a frame, until the new
  // ink was rasterised.
  txt_draw_ink(TXT_CALLOUT, OPTIONS[op].label2, line.w - AJ_PAD * 2.0f - tail - 28.0f,
               (canChange || action) ? 240 : 192, AJ_TEXT_DARK, f,
               line.x + AJ_PAD, y + (AJ_LINE_H - rot.h) * 0.5f, aText);
}

// The link's QR opens the activation page on the phone. The address and the code
// also stay legible for those who prefer to type them. As on the login screen,
// the QR uses NEAREST and a light background with a quiet zone.
static GLuint texQrVin;
static char   qrVinOf[256];

static void qrVinTex(const char *text) {
  if (!text || !text[0] || (!strcmp(qrVinOf, text) && texQrVin)) return;
  if (qr_tex(&texQrVin, text)) snprintf(qrVinOf, sizeof qrVinOf, "%s", text);
}

static void drawLink(const char *service, const char *code,
                           const char *address, const char *crash, int waiting) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  int withCode = !(crash && crash[0]) && code && code[0];
  float height_px = withCode ? 570.0f : 310.0f;
  GfxRect card = { (NV_SCREEN_W - 1080.0f) * 0.5f,
                     (NV_SCREEN_H - height_px) * 0.5f, 1080.0f, height_px };
  TxtLine l;
  char t[80];
  float y = card.y + 46.0f;
  // The background now already comes blurred; the veil separates the layers and the solid card
  // guarantees clean reading for the code the person transcribes on their phone.
  gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, 0.68f);
  gfx_color(card, 0.045f, NV_COLOR_BG_R, NV_COLOR_BG_G, NV_COLOR_BG_B, 1.0f);

  snprintf(t, sizeof t, i18n("Connect %s"), i18n(service));
  l = txt_line(TXT_TITLE2, t, 255, 255, 255, 255);
  txt_draw(l, card.x + (card.w - l.w) * 0.5f, y);
  y += 102.0f;

  if (crash && crash[0]) {
    l = txt_line_cut(TXT_BODY, crash, 236, 108, 108, 255,
                        card.w - 100.0f);
    txt_draw(l, card.x + (card.w - l.w) * 0.5f, y);
    y += 68.0f;
    l = txt_line(TXT_CAPTION, "OK to try again · Back to close",
                  150, 152, 160, 255);
    txt_draw(l, card.x + (card.w - l.w) * 0.5f, y);
    return;
  }
  if (!code || !code[0]) {
    l = txt_line(TXT_HEADLINE, "Preparing the code…", 210, 212, 220, 255);
    txt_draw(l, card.x + (card.w - l.w) * 0.5f, y);
    return;
  }

  // QR on the LEFT, instructions on the RIGHT. Pointing the camera opens the
  // activation page; the code stays large alongside because the page asks for it
  // next — without it visible the QR would be of no use.
  { float qSide = 280.0f;
    float qx = card.x + 72.0f, qy = card.y + 142.0f;
    float tx = card.x + 420.0f, ty = qy + 3.0f;
    float textW = card.x + card.w - 56.0f - tx;
    char addressVisible[200];
    const char *addressShort = address && address[0] ? address : "-";
    if (!strncmp(addressShort, "https://", 8)) addressShort += 8;
    else if (!strncmp(addressShort, "http://", 7)) addressShort += 7;
    snprintf(addressVisible, sizeof addressVisible, "%s", addressShort);
    // For Simkl the QR receives the full URL, which already fills in the code. Alongside
    // appears only the address that the person can type manually.
    { char *query = strchr(addressVisible, '?');
      if (query) *query = 0; }
    qrVinTex(address);
    if (texQrVin) {
      GfxRect frame = { qx - 16.0f, qy - 16.0f, qSide + 32.0f, qSide + 32.0f };
      GfxRect rq = { qx, qy, qSide, qSide };
      gfx_color(frame, 0.06f, 1.0f, 1.0f, 1.0f, 1.0f);
      gfx_tex_aspect_current = 0.0f;   // 1:1, no crop
      gfx_rect(rq, texQrVin, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, 1.0f);
    }
    l = txt_line(TXT_BODY, "On your phone, open:", 176, 178, 186, 255);
    txt_draw(l, tx, ty);
    ty += 45.0f;
    l = txt_line_cut(TXT_HEADLINE, addressVisible,
                        255, 255, 255, 255, textW);
    txt_draw(l, tx, ty);
    ty += 86.0f;
    l = txt_line(TXT_BODY, "and enter the code:", 176, 178, 186, 255);
    txt_draw(l, tx, ty);
    ty += 50.0f;
    // Letter spacing: a short code without tracking reads as a word,
    // and the person transcribes it wrongly.
    txt_tracking(TXT_TITLE3, code, 255, 255, 255, tx, ty, 1.0f, 8.0f); }

  if (waiting) {
    l = txt_line(TXT_CAPTION, "Waiting for authorization…", 150, 152, 160, 255);
    txt_draw(l, (NV_SCREEN_W - l.w) * 0.5f, card.y + card.h - 60.0f);
  }
}


// List of a row's choices. The selection is only applied on OK: Back leaves
// without changing the setting, including in selectors with many languages.
static void drawChoice(void) {
  int n = nValues(choiceOp);
  int vis = n < AJ_CHOICE_VISIBLE ? n : AJ_CHOICE_VISIBLE;
  float height_px = 146.0f + vis * 74.0f + 64.0f;
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  GfxRect card = { (NV_SCREEN_W - 760.0f) * 0.5f,
                     (NV_SCREEN_H - height_px) * 0.5f, 760.0f, height_px };
  char title_text[192];
  int i;
  gfx_color(screen, 0, 0, 0, 0, 0.68f);
  gfx_color(card, 28.0f / height_px, 0.105f, 0.105f, 0.11f, 1.0f);
  gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0,
           28.0f / height_px, 0.44f, 0.44f, 0.46f, 0.52f);
  snprintf(title_text, sizeof title_text, i18n("Choose %s"), i18n(OPTIONS[choiceOp].label2));
  { int big = txt_line(TXT_TITLE2, title_text, 250, 250, 250, 255).w <= card.w - 96.0f;
    TxtLine t = txt_line_cut(big ? TXT_TITLE2 : TXT_TITLE3, title_text, 250, 250, 250, 255,
                                 card.w - 96.0f);
    txt_draw(t, card.x + 48.0f, card.y + 45.0f); }
  for (i = 0; i < vis; i++) {
    int pos = choiceTop + i;
    int selected = value[choiceOp] == pos;
    int focus = choiceFocus == pos;
    const char *name_str = choiceOp == AJ_SUB_LANGUAGE || choiceOp == AJ_AUD_LANGUAGE
                     ? V_LANGUAGE[pos] : OPTIONS[choiceOp].values[pos];
    GfxRect line = { card.x + 34.0f, card.y + 133.0f + i * 74.0f,
                      card.w - 68.0f, 64.0f };
    float tx = line.x + 34.0f;
    int color = focus ? 22 : 238;
    gfx_color(line, 0.5f, focus ? 0.97f : selected ? 0.23f : 0.15f,
            focus ? 0.97f : selected ? 0.23f : 0.15f,
            focus ? 0.97f : selected ? 0.23f : 0.15f, 1.0f);
    { TxtLine t = txt_line_cut(TXT_CALLOUT, name_str ? name_str : "", color, color, color, 255,
                                   line.w - (tx - line.x) - 72.0f);
      txt_draw(t, tx, line.y + (line.h - t.h) * 0.5f); }
    if (selected) {
      TxtLine check = txt_line(TXT_CALLOUT, "✓", focus ? 24 : 214,
                                 focus ? 24 : 214, focus ? 24 : 214, 255);
      txt_draw(check, line.x + line.w - 48.0f,
                   line.y + (line.h - check.h) * 0.5f);
    }
  }
  if (n > AJ_CHOICE_VISIBLE) {
    char account[48];
    snprintf(account, sizeof account, i18n("%d of %d"), choiceFocus + 1, n);
    TxtLine t = txt_line(TXT_CAPTION, account, 156, 157, 162, 255);
    txt_draw(t, card.x + card.w - 46.0f - t.w,
                 card.y + 97.0f);
  }
}

static void drawStyle(void) {
  static RevealFocus rowFocusA[TRACKS_STYLE_N];
  const float rowH = 74.0f, w = 700.0f, h = 133.0f + TRACKS_STYLE_N * 74.0f + 62.0f;
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  GfxRect card = { 72.0f, (NV_SCREEN_H - h) * 0.5f, w, h };
  const char *art_img = home_art_hero();
  Uint32 now = SDL_GetTicks();
  int i;
  // A picture behind the sample, so color, outline and background can be judged the
  // way they will be seen: over a film.
  gfx_color(screen, 0, 0.05f, 0.05f, 0.055f, 1.0f);
  if (art_img && art_img[0]) {
    GLuint tex = tex_get_hero(art_img);
    float asp = tex_aspect(art_img);
    if (tex && asp > 0.0f) {
      GfxRect r = screen;
      if (asp > NV_SCREEN_W / NV_SCREEN_H) { r.w = NV_SCREEN_H * asp; r.x = (NV_SCREEN_W - r.w) * 0.5f; }
      else { r.h = NV_SCREEN_W / asp; r.y = (NV_SCREEN_H - r.h) * 0.5f; }
      gfx_rect(r, tex, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, 0.85f);
    }
  }
  gfx_color(card, 28.0f / w, 0.105f, 0.105f, 0.11f, 0.97f);
  gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0, 28.0f / w, 0.44f, 0.44f, 0.46f, 0.52f);
  txt_draw(txt_line(TXT_TITLE2, i18n("Subtitle style"), 250, 250, 250, 255), card.x + 48.0f, card.y + 45.0f);
  for (i = 0; i < TRACKS_STYLE_N; i++) {
    char v[64];
    float f = reveal_focus(&rowFocusA[i], i == styleFocus, now);
    GfxRect line = { card.x + 34.0f, card.y + 133.0f + i * rowH, card.w - 68.0f, 64.0f };
    const char *name_str = i18n(tracks_style_label(i));
    gfx_color(line, 0.5f, 0.15f, 0.15f, 0.15f, 1.0f);
    if (f > 0.0f) gfx_color(line, 0.5f, 0.97f, 0.97f, 0.97f, f);
    { TxtLine t = txt_line(TXT_CALLOUT, name_str, 238, 238, 238, 255);
      txt_draw_ink(TXT_CALLOUT, name_str, 0, 238, 22, f, line.x + 34.0f, line.y + (line.h - t.h) * 0.5f, 1.0f); }
    if (i == TRACKS_STYLE_RESTORE) continue;
    tracks_style_value(i, v, sizeof v);
    { const char *val = i18n(v);
      TxtLine t = txt_line(TXT_CALLOUT, val, 200, 200, 204, 255);
      float vx = line.x + line.w - 34.0f - 34.0f - t.w, vy = line.y + (line.h - t.h) * 0.5f;
      txt_draw_ink(TXT_CALLOUT, val, 0, 200, 50, f, vx, vy, 1.0f);
      if (f > 0.0f) {
        TxtLine left = txt_line(TXT_CALLOUT, "‹", 50, 50, 50, 255), dir = txt_line(TXT_CALLOUT, "›", 50, 50, 50, 255);
        txt_draw_alpha(left, vx - left.w - 16.0f, vy, f);
        txt_draw_alpha(dir, line.x + line.w - 34.0f - dir.w, vy, f);
      } }
  }
  { TxtLine t = txt_line(TXT_CAPTION, i18n("← → Change the value · Back Close"), 156, 157, 162, 255);
    txt_draw(t, card.x + 48.0f, card.y + h - 45.0f); }
  player_sub_preview((card.x + card.w + NV_SCREEN_W) * 0.5f, i18n("This is how your\nsubtitles will look."));
}

static void drawFavorites(void) {
  int n = lang_favorite_n() + 2;
  int vis = n < AJ_CHOICE_VISIBLE ? n : AJ_CHOICE_VISIBLE;
  float height_px = 146.0f + vis * 74.0f + 24.0f;
  GfxRect screen = {0, 0, NV_SCREEN_W, NV_SCREEN_H};
  GfxRect card = {(NV_SCREEN_W - 800.0f) * 0.5f,
                    (NV_SCREEN_H - height_px) * 0.5f, 800.0f, height_px};
  gfx_color(screen, 0, 0, 0, 0, 0.68f);
  gfx_color(card, 28.0f / height_px, 0.105f, 0.105f, 0.11f, 1.0f);
  gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0,
           28.0f / height_px, 0.44f, 0.44f, 0.46f, 0.52f);
  TxtLine title_text = txt_line(TXT_TITLE2, i18n("Subtitle languages to list"),
                              250, 250, 250, 255);
  txt_draw(title_text, card.x + 48.0f, card.y + 45.0f);
  for (int i = 0; i < vis; i++) {
    int pos = favoritesTop + i;
    int focus = pos == favoritesFocus;
    int selected = pos == 0 ? favoritesTemp < 0 :
                      pos == n - 1 ? 0 :
                      favoritesTemp >= 0 && (favoritesTemp & (1 << (pos - 1)));
    const char *name_str = pos == 0 ? i18n("All languages") :
                       pos == n - 1 ? i18n("Done") :
                       i18n(lang_name(lang_favorite_code(pos - 1)));
    GfxRect line = {card.x + 34.0f, card.y + 133.0f + i * 74.0f,
                     card.w - 68.0f, 64.0f};
    int color = focus ? 22 : 238;
    gfx_color(line, 0.5f, focus ? 0.97f : selected ? 0.23f : 0.15f,
            focus ? 0.97f : selected ? 0.23f : 0.15f,
            focus ? 0.97f : selected ? 0.23f : 0.15f, 1.0f);
    TxtLine t = txt_line_cut(TXT_CALLOUT, name_str, color, color, color, 255,
                                 line.w - 120.0f);
    txt_draw(t, line.x + 34.0f, line.y + (line.h - t.h) * 0.5f);
    if (selected) {
      TxtLine check = txt_line(TXT_CALLOUT, "✓", focus ? 24 : 214,
                                 focus ? 24 : 214, focus ? 24 : 214, 255);
      txt_draw(check, line.x + line.w - 48.0f,
                   line.y + (line.h - check.h) * 0.5f);
    }
  }
  char account[48];
  snprintf(account, sizeof account, i18n("%d of %d"), favoritesFocus + 1, n);
  TxtLine c = txt_line(TXT_CAPTION, account, 156, 157, 162, 255);
  txt_draw(c, card.x + card.w - 46.0f - c.w, card.y + 97.0f);
  TxtLine hint = txt_line(TXT_CAPTION,
                             i18n("OK select · Done saves · Back cancels"),
                             156, 157, 162, 255);
  txt_draw(hint, card.x + (card.w - hint.w) * 0.5f,
               card.y + height_px - 43.0f);
}

// --- SECTION TABS -----------------------------------------------------------
// Always visible and scrolled to the active category. The TV remote has no
// PgUp/PgDn; left/right run through the tabs without losing the current category.
static void drawIndex(void) {
  static float offset;
  GfxRect side = { AJ_SIDE_X, AJ_SIDE_Y, AJ_SIDE_W, AJ_SIDE_H };
  const float top = AJ_SIDE_Y + (settings_style16() ? 120.0f : 150.0f),
              base = AJ_SIDE_Y + AJ_SIDE_H - 70.0f;
  const float lineIdx = settings_style16() ? 68.0f : AJ_SIDE_LINE;
  float ar, ag, ab;
  int s;
  settings_accent(&ar, &ag, &ab);
  if (settings_bg_oled()) {
    // OLED: solid dark column, same surface as the options card.
    gfx_color(side, 34.0f / side.w, 0.075f, 0.078f, 0.086f, 1.0f);
    gfx_rect(side, 0, GFX_RING, 0, 0.0025f, 0, 34.0f / side.w, 1.0f, 1.0f, 1.0f, 0.08f);
  } else {
    // Frosted glass: a light veil over the blurred background plus a thin rim.
    gfx_color(side, 34.0f / side.w, 0.78f, 0.80f, 0.84f, 0.20f);
    gfx_rect(side, 0, GFX_RING, 0, 0.0025f, 0, 34.0f / side.w, 1.0f, 1.0f, 1.0f, 0.22f);
  }
  // 1.6: a smaller "Settings" title so all ten categories fit without scrolling.
  { TxtLine t = txt_line_cut(settings_style16() ? TXT_TITLE2 : TXT_TITLE1,
                                 i18n("Settings"), 250, 250, 252, 255, AJ_SIDE_W - 60.0f);
    txt_draw(t, AJ_SIDE_X + 30.0f, AJ_SIDE_Y + (settings_style16() ? 34.0f : 36.0f)); }
  { float yCurrent = secCurrent * lineIdx;
    if (yCurrent - offset < 0.0f) offset = yCurrent;
    if (yCurrent + lineIdx - offset > base - top)
      offset = yCurrent + lineIdx - (base - top); }
  gfx_crop(AJ_SIDE_X, top - 4.0f, AJ_SIDE_W, base - top + 8.0f);
  // ONE PILL THAT SLIDES from category to category, and fades between "here is the
  // focus" and "this is the open one".
  static float pillY = -1.0f, pillVel, pillF;
  static Uint32 pillEm;
  { Uint32 now = SDL_GetTicks();
    float ms = pillEm ? (float)(now - pillEm) : 1000.0f, want = (float)secCurrent * lineIdx;
    float f = focusIndex && !focusSearch ? 1.0f : 0.0f;
    if (ms > 200.0f || pillY < 0.0f || settings_animations_reduced()) { pillY = want; pillVel = 0.0f; pillF = f; }
    else if (ms > 0.0f) {
      float dt = (ms > 33.0f ? 33.0f : ms) / 1000.0f;
      pillY = anim_spring2(&pillVel, pillY, want, dt, 34.0f);
      pillF = anim_spring(pillF, f, dt, NV_SPRING_FOCUS);
    }
    pillEm = now ? now : 1u; }
  { GfxRect p = { AJ_SIDE_X + 14.0f, top + pillY - offset, AJ_SIDE_W - 28.0f, lineIdx - 8.0f };
    gfx_color(p, 0.5f, 1.0f, 1.0f, 1.0f, 0.16f * (1.0f - pillF));
    gfx_color(p, 0.5f, ar, ag, ab, pillF); }
  for (s = 0; s < nSections; s++) {
    const Item *sec = &SCREEN[secIni[s]];
    GfxRect r = { AJ_SIDE_X + 14.0f, top + s * lineIdx - offset,
                  AJ_SIDE_W - 28.0f, lineIdx - 8.0f };
    // How much of the pill is under this one: the ink goes from light to dark.
    float over = pillF * anim_clamp(1.0f - fabsf(pillY - (float)s * lineIdx) / lineIdx, 0.0f, 1.0f);
    float ci = 0.96f + ((focusDark() ? 0.08f : 1.0f) - 0.96f) * over;
    GfxRect ic = { r.x + 22.0f, r.y + (r.h - AJ_IDX_ICON) * 0.5f,
                   AJ_IDX_ICON, AJ_IDX_ICON };
    float tx = ic.x + AJ_IDX_ICON + 20.0f;
    TxtLine t;
    if (r.y + r.h < top || r.y > base) continue;
    if (over > 0.5f) eyes_watch(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    gfx_icon(ic, sec->icon, ci, ci, ci, 1.0f);
    t = txt_line_cut(TXT_CALLOUT, sec->title_text, 244, 244, 244, 255, r.x + r.w - 18.0f - tx);
    txt_draw_alpha(t, tx, r.y + (r.h - t.h) * 0.5f, 1.0f - over);
    if (over > 0.01f) {
      t = txt_line_cut(TXT_CALLOUT, sec->title_text, AJ_TEXT_DARK, AJ_TEXT_DARK, AJ_TEXT_DARK, 255,
                       r.x + r.w - 18.0f - tx);
      txt_draw_alpha(t, tx, r.y + (r.h - t.h) * 0.5f, over);
    }
  }
  gfx_no_crop();
  // SEARCH: a round magnifier at the top right of the column, focused from
  // the first category with up.
  { GfxRect b = { AJ_SIDE_X + AJ_SIDE_W - 92.0f, AJ_SIDE_Y + 26.0f, 64.0f, 64.0f };
    int f = focusIndex && focusSearch;
    float ci = f ? (focusDark() ? 0.08f : 1.0f) : 0.96f;
    if (f) gfx_color(b, 0.5f, ar, ag, ab, 1.0f);
    else gfx_color(b, 0.5f, 1.0f, 1.0f, 1.0f, 0.10f);
    gfx_icon((GfxRect){ b.x + 16.0f, b.y + 16.0f, 32.0f, 32.0f }, "menu_search", ci, ci, ci, 1.0f); }
  // Only the one thing the arrows do that is not plain moving around.
  if (emEdition) {
    TxtLine hint = txt_line_cut(TXT_CAPTION, i18n("← →   Change the value · OK   Confirm"), 226, 228, 234, 255,
                                    AJ_SIDE_W - 60.0f);
    txt_draw(hint, AJ_SIDE_X + 30.0f, AJ_SIDE_Y + AJ_SIDE_H - 50.0f); }
}

// --- FOLHA "ORDENAR E ATIVAR FILEIRAS" --------------------------------------
#define AJ_ROW_W      1480.0f
#define AJ_ROW_H       920.0f
#define AJ_ROW_Y        80.0f
#define AJ_ROW_LINE    76.0f
#define AJ_ROW_LGAP      6.0f
// SIX, and not seven. The row grew to 76 to fit the addon name under the
// title — seven rows of 76 would end at y+578 and the card starts at y+684.
#define AJ_ROW_VIS       6      // lines drawn at a time

// The four columns, in x relative to the card. The first is the MOVE HANDLE: it is
// on it that OK picks up and drops the row.
static const struct { float x, w; const char *header; } AJ_ROW_COL[AJ_ROW_FIELDS] = {
  {   40.0f, 600.0f, "Row"  },
  {  670.0f, 190.0f, "Status"   },
  {  880.0f, 250.0f, "Card"     },
  { 1150.0f, 250.0f, "Size"  },
};

// WHY THIS ROW DOES NOT CHOOSE THE CARD SHAPE. Saying "Fixo" and leaving the
// person pressing OK with no effect is the same defect as the inactive rows of the main
// list: the dependency has to stay visible.
static const char *reasonShapePinned(const char *key2) {
  if (!strcmp(key2, "continue_watching"))
    return "This row's shape comes from Card shape, in Settings › Home.";
  if (!strcmp(key2, "social_activity"))
    return "The friends feed uses the card that shows who watched.";
  if (!strncmp(key2, "collection_", 11))
    return "A collection group shows catalog shortcuts, not titles.";
  return "This row's shape is not chosen here.";
}

// PREVIEW OF THE CARD SHAPES, drawn with the REAL MEASUREMENTS.
//
// The "Card" column offers seven names and the "Tamanho" one three names, and nothing said
// what each does to the row — "Coleção" and "Serviço" are both landscape
// art, and the difference between them is only size. The owner's request: "put more
// information, images and svg on each card type in the row that has no
// info, and on the size too".
//
// The numbers below are the SAME as home.c's (widthOf/heightOf), scaled down by
// a single factor — and so the preview shows the proportion AND the size
// difference between the shapes, which is exactly what the name does not say. If home.c
// changes a measurement, this preview starts to lie; the table cites the source so that
// whoever touches it there knows there is a second place.
static const struct { float w, h; } AJ_ROW_SHAPE[ROW_KIND_N] = {
  { 212.0f, 322.0f },   // AUTO     — drawn as a ghost, see below
  { 212.0f, 322.0f },   // CARTAZ   — NV_CARD_W x NV_CARD_H
  { NV_HIGHLIGHT_EDITORIAL_W, NV_HIGHLIGHT_EDITORIAL_H }, // DESTAQUE — 16:9
  { 480.0f, 270.0f },   // COLECAO
  { 360.0f, 203.0f },   // SERVICO
  { 212.0f, 320.0f },   // TOP10
  { NV_HIGHLIGHT_SQUARE_W, NV_HIGHLIGHT_SQUARE_H }, // DESTAQUE 4:3
};

// One sentence per shape. It says what the shape IS and what it is for, not what it is called.
static const char *aj_row_shape_help(int t) {
  switch (t) {
    case ROW_KIND_POSTER:   return i18n("Portrait 2:3 poster, the same as the catalog rows.");
    case ROW_KIND_HIGHLIGHT: return i18n("Panoramic 16:9 landscape art, like the Spotlight row.");
    case ROW_KIND_COLLECTION:  return i18n("Medium landscape art: fits more than the large one and still shows the scene.");
    case ROW_KIND_SERVICE:  return i18n("Compact landscape art: the one that fits the most titles per row.");
    case ROW_KIND_TOP10:    return i18n("Poster with the ranking number beside it, as in Top 10.");
    case ROW_KIND_HIGHLIGHT_SQUARE:
      return i18n("Larger 4:3 art: crops the poster to fill the whole card.");
    default:                return i18n("The app decides per row: resume and collections already have their own shape.");
  }
}

// The drawing of ONE shape, at the given scale. `foco` lights it up; `fantasma` (ghost) is the
// AUTOMATICO, which has no shape of its own — two overlapping silhouettes say
// "it depends" better than any old rectangle with a label.
static void drawShape(float x, float yBase, int kind, float esc, int lit,
                         float ar, float ag, float ab) {
  float w = AJ_ROW_SHAPE[kind].w * esc, h = AJ_ROW_SHAPE[kind].h * esc;
  float radius = 10.0f * esc;
  GfxRect r = { x, yBase - h, w, h };
  if (kind == ROW_KIND_AUTO) {
    GfxRect landscape = { x, yBase - AJ_ROW_SHAPE[ROW_KIND_SERVICE].h * esc,
                        AJ_ROW_SHAPE[ROW_KIND_SERVICE].w * esc,
                        AJ_ROW_SHAPE[ROW_KIND_SERVICE].h * esc };
    gfx_color(landscape, radius / landscape.h, 0.62f, 0.65f, 0.72f, lit ? 0.45f : 0.22f);
    r.w = AJ_ROW_SHAPE[ROW_KIND_POSTER].w * esc * 0.7f;
    gfx_color(r, radius / r.h, lit ? ar : 0.72f, lit ? ag : 0.74f,
            lit ? ab : 0.80f, lit ? 0.9f : 0.5f);
    return;
  }
  gfx_color(r, radius / h, lit ? ar : 0.55f, lit ? ag : 0.57f, lit ? ab : 0.63f,
          lit ? 1.0f : 0.55f);
  if (kind == ROW_KIND_TOP10) {
    // The numeral IS the shape: the Top 10 draws the poster offset with the number
    // behind. Without it the Top 10 preview is the same as the poster's.
    TxtLine num = txt_line(TXT_TITLE1, "1", lit ? 250 : 170,
                             lit ? 250 : 172, lit ? 252 : 180, 255);
    txt_draw_alpha(num, x - num.w * 0.42f, yBase - h * 0.58f,
                       lit ? 0.95f : 0.5f);
  }
}

static void drawRows(void) {
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  GfxRect card = { (NV_SCREEN_W - AJ_ROW_W) * 0.5f, AJ_ROW_Y, AJ_ROW_W, AJ_ROW_H };
  int n, lim = row_limit();
  int i, vis;
  float cx = card.x, y, rowHeaderY;
  TxtLine l;
  char buf[160];
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);

  rowBuildList();
  n = rowListN;

  // The background already comes blurred, the top bar included. Darkening without erasing it
  // keeps the screen's context; the card protects the four text columns.
  gfx_color(screen, 0.0f, 0.0f, 0.0f, 0.0f, 0.68f);
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background — the 0.92 veil behind already
  // erases the list — and ONE diffuse light in the accent colour from the top-left
  // corner, pinned to the card's corners (GFX_LIGHT).
  gfx_color(card, 28.0f / AJ_ROW_H, 0.055f, 0.058f, 0.068f, 0.94f);
  gfx_light_corner(card, 28.0f / AJ_ROW_H, AJ_ROW_H * 0.1f, -AJ_ROW_H * 0.1f, AJ_ROW_H * 0.65f, ar, ag, ab, 0.22f);

  // STACKED BY MEASURED HEIGHT, and not by fixed offsets: the height of
  // a row depends on the style, the scale and the language, and only txt_line knows.
  { float hy = card.y + 30.0f;
    l = txt_line(TXT_TITLE2, "Home rows", 255, 255, 255, 255);
    txt_draw(l, cx + 40.0f, hy);
    hy += l.h + 8.0f;
    l = txt_line(TXT_MINI, "Applies to this TV and this profile only · does not change Home on other devices",
                  150, 153, 162, 255);
    txt_draw(l, cx + 40.0f, hy);
    hy += l.h + 14.0f;

    // TAB BAR. Two pills with the count: "Na Home 14 de 16" says at
    // once what is in use and the limit; "Fora da Home 178" says the size
    // of the rest. The active one is light; the other, dimmed; the ring only when the bar
    // has focus.
    { float bx = cx + 40.0f, bh = 44.0f;
      int t;
      for (t = 0; t < 2; t++) {
        int active = (rowTab == t);
        if (t == 0) snprintf(buf, sizeof buf, i18n("On Home  %d of %d"), row_n_in_home(), lim);
        else        snprintf(buf, sizeof buf, i18n("Not on Home  %d"), row_n() - row_n_in_home() - row_n_queue());
        { int emFocus = (rowInBar && active);
          int ct = emFocus ? AJ_TEXT_DARK : (active ? 255 : 170);
          l = txt_line(TXT_CALLOUT, buf, ct, emFocus || active ? ct : 173,
                        emFocus || active ? ct : 182, 255);
          GfxRect pil = { bx, hy, l.w + 44.0f, bh };
          // Focus = pill in the accent colour with dark text; active without focus =
          // light surface; the other, dimmed. No ring (see drawLine).
          if (emFocus) {
            GfxRect light = { pil.x - bh * 0.9f, pil.y - bh * 0.9f, pil.w + bh * 1.8f, bh * 2.8f };
            gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f);
            gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, 1.0f);
          }
          else gfx_color(pil, NV_RADIUS_PILL, NV_COLOR_FOCUS_R, NV_COLOR_FOCUS_G, NV_COLOR_FOCUS_B,
                       active ? 0.95f : 0.30f);
          txt_draw(l, pil.x + 22.0f, pil.y + (bh - l.h) * 0.5f);
          bx += pil.w + 14.0f; }
      }
      // Queue, when there is one: a number beside the tabs, so it is not a surprise.
      if (row_n_queue() > 0) {
        snprintf(buf, sizeof buf, row_n_queue() == 1 ? i18n("%d queued") : i18n("%d queued"), row_n_queue());
        l = txt_line(TXT_CAPTION, buf, 226, 186, 108, 255);
        txt_draw(l, bx + 8.0f, hy + (bh - l.h) * 0.5f);
      }
      hy += bh + 12.0f; }
    rowHeaderY = hy; }

  if (n < 1 && rowTab == 0) {
    l = txt_line(TXT_HEADLINE, "No rows enabled", 222, 224, 232, 255);
    txt_draw(l, cx + 40.0f, rowHeaderY + 40.0f);
    txt_block(TXT_CAPTION,
              "Go to the \"Not on Home\" tab (↑ then →) and press OK on a row to add it.",
              183, 186, 194, cx + 40.0f, rowHeaderY + 88.0f, AJ_ROW_W - 80.0f, 34, 1, 3);
  } else if (n < 1) {
    l = txt_line(TXT_HEADLINE, "Everything the app knows is already on Home", 222, 224, 232, 255);
    txt_draw(l, cx + 40.0f, rowHeaderY + 40.0f);
    txt_block(TXT_CAPTION,
              "Rows show up here after the app reads your add-ons' catalogs. Open Home, wait for the catalog to load and come back to this screen.",
              183, 186, 194, cx + 40.0f, rowHeaderY + 88.0f, AJ_ROW_W - 80.0f, 34, 1, 3);
  }

  // HOW MANY ROWS FIT, measured in the space left between the column
  // header and the footer card — and not a hard-coded number. The tab bar
  // pushed the list ~60 px down, and with the fixed 6 the sixth row fell
  // on top of the card and the button (seen in the review capture).
  { float topList = rowHeaderY + 34.0f;
    float endList  = card.y + AJ_ROW_H - 232.0f - 8.0f - (52.0f + 8.0f);
    vis = (int)((endList - topList) / (AJ_ROW_LINE + AJ_ROW_LGAP));
    if (vis < 3) vis = 3; }

  { int max = n + (rowTab == 1 ? 1 : 0);
    if (rowFocus > max) rowFocus = max; }
  if (rowFocus < 0) rowFocus = 0;
  if (rowFocus < rowTop) rowTop = rowFocus;
  if (rowFocus >= rowTop + vis) rowTop = rowFocus - vis + 1;
  if (rowTop > n - vis) rowTop = n - vis;
  if (rowTop < 0) rowTop = 0;

  // Column header. On the "Fora" tab there is only the row column and the action.
  if (n > 0) {
    if (rowTab == 0)
      for (i = 0; i < AJ_ROW_FIELDS; i++) {
        l = txt_line(TXT_MINI, AJ_ROW_COL[i].header, 148, 151, 160, 255);
        txt_draw(l, cx + AJ_ROW_COL[i].x, rowHeaderY);
      }
    else {
      l = txt_line(TXT_MINI, "Row", 148, 151, 160, 255);
      txt_draw(l, cx + AJ_ROW_COL[0].x, rowHeaderY);
      l = txt_line(TXT_MINI, "Addon", 148, 151, 160, 255);
      txt_draw(l, cx + AJ_ROW_COL[1].x, rowHeaderY);
    }
  }

  y = rowHeaderY + 34.0f;
  for (i = rowTop; i < n && i < rowTop + vis; i++) {
    int idx = rowList[i];
    GfxRect line = { cx + 24.0f, y, AJ_ROW_W - 48.0f, AJ_ROW_LINE };
    float radius = 12.0f / AJ_ROW_LINE;
    int focus = (i == rowFocus && !rowInBar);
    int inQueue = (rowTab == 0 && rowSep >= 0 && i >= rowSep);
    float aText = inQueue ? 0.80f : 1.0f;
    int c = 234;
    gfx_color(line, radius, NV_COLOR_FOCUS_R, NV_COLOR_FOCUS_G, NV_COLOR_FOCUS_B,
            rowTook && focus ? 1.0f : (focus ? 0.72f : 0.30f));

    // QUEUE SEPARATOR: from here on the rows wait for a slot.
    if (rowTab == 0 && rowSep >= 0 && i == rowSep) {
      GfxRect cut = { cx + 24.0f, y - AJ_ROW_LGAP * 0.5f - 1.0f, AJ_ROW_W - 48.0f, 2.0f };
      gfx_color(cut, 0.0f, 0.90f, 0.72f, 0.42f, 0.65f);
    }

    if (focus) {
      // THE RING MARKS THE COLUMN, not the row: it is the column that says what OK will
      // do. On the "Fora" tab there is only one action, and the ring takes the whole row — and
      // on the HIGHLIGHT too, which has no columns but a value.
      GfxRect cel = (rowTab == 0 && idx != AJ_ROW_HIGHLIGHT)
        ? (GfxRect){ cx + AJ_ROW_COL[rowField].x - 12.0f, y, AJ_ROW_COL[rowField].w + 24.0f, AJ_ROW_LINE }
        : line;
      gfx_rect(cel, 0, GFX_RING, 0, NV_RING_FOCUS / AJ_ROW_LINE, 0, radius, ar, ag, ab, 1.0f);
    }

    // THE HIGHLIGHT ROW. Name on the left, source on the right, and the arrows hint
    // only when it is focused — the grammar of the main list's choice rows,
    // which is where the person learned that ← → change a value.
    if (idx == AJ_ROW_HIGHLIGHT) {
      { GfxRect ic = { cx + AJ_ROW_COL[0].x, y + (AJ_ROW_LINE - 26.0f) * 0.5f, 26.0f, 26.0f };
        gfx_icon(ic, "aj_panel-top", 0.78f, 0.80f, 0.85f, 0.9f); }   // the one from "Mostrar destaque"
      l = txt_line_cut(TXT_CALLOUT, i18n("Spotlight on top"), 234, 234, 234, 255,
                          AJ_ROW_COL[0].w - 38.0f);
      txt_draw(l, cx + AJ_ROW_COL[0].x + 38.0f, y + 8.0f);
      { TxtLine sub = txt_line_cut(TXT_MINI,
            i18n("What the Home spotlight shows"), 148, 151, 160, 255,
            AJ_ROW_COL[0].w - 38.0f);
        txt_draw_alpha(sub, cx + AJ_ROW_COL[0].x + 38.0f, y + 8.0f + l.h + 4.0f, 0.85f); }
      { float vw = AJ_ROW_COL[2].w + AJ_ROW_COL[3].w;
        l = txt_line_cut(TXT_CALLOUT, heroSourceLabel(), 220, 220, 220, 255, vw);
        txt_draw(l, cx + AJ_ROW_COL[2].x, y + (AJ_ROW_LINE - l.h) * 0.5f); }
      if (focus) {
        l = txt_line(TXT_MINI, i18n("← →  change"), 150, 214, 158, 255);
        txt_draw(l, cx + AJ_ROW_COL[1].x, y + (AJ_ROW_LINE - l.h) * 0.5f);
      }
      y += AJ_ROW_LINE + AJ_ROW_LGAP;
      continue;
    }

    { float tx = cx + AJ_ROW_COL[0].x;
      float tw = AJ_ROW_COL[0].w;
      // ORIGIN BADGE BEFORE THE NAME: an icon, because at 3 m two greys are
      // the same and the shape survives the language.
      { int orig = row_line_origin(idx);
        GfxRect ic = { tx, y + (AJ_ROW_LINE - 26.0f) * 0.5f, 26.0f, 26.0f };
        gfx_icon(ic, row_origin_icon(orig), 0.78f, 0.80f, 0.85f, aText * 0.9f);
        tx += 38.0f; tw -= 38.0f; }
      if (rowTook && focus) {
        TxtLine m = txt_line(TXT_CALLOUT, "\xe2\x87\x95", 250, 250, 252, 255);
        txt_draw(m, tx, y + (AJ_ROW_LINE - m.h) * 0.5f);
        tx += m.w + 12.0f; tw -= m.w + 12.0f;
      }
      { const char *addon = row_line_addon(idx);
        l = txt_line_cut(TXT_CALLOUT, row_title(idx), c, c, c, 255, tw);
        txt_draw_alpha(l, tx, y + 8.0f, aText);
        // On tab 0 the addon goes under the title; on tab 1 it has its own column,
        // because it is the grouping — and the group header is the name change.
        if (rowTab == 0 && addon[0]) {
          TxtLine ad = txt_line_cut(TXT_MINI, addon, 148, 151, 160, 255, tw);
          txt_draw_alpha(ad, tx, y + 8.0f + l.h + 4.0f, aText * 0.85f);
        }
      } }

    if (rowTab == 0) {
      { const char *est = inQueue ? "Queued" : "On Home";
        int er = inQueue ? 226 : 150, eg = inQueue ? 186 : 214, eb = inQueue ? 108 : 158;
        // The "Estado" column is also the REMOVE action: with focus on it, it says so.
        if (focus && rowField == 1) { est = "Remove"; er = 240; eg = 200; eb = 200; }
        l = txt_line_cut(TXT_CALLOUT, est, er, eg, eb, 255, AJ_ROW_COL[1].w);
        txt_draw_alpha(l, cx + AJ_ROW_COL[1].x, y + (AJ_ROW_LINE - l.h) * 0.5f, 1.0f); }
      { int accepts = row_accepts_kind(idx);
        const char *rot = accepts ? row_kind_label(row_line_kind(idx)) : "Fixed";
        int cc = accepts ? 220 : 150;
        l = txt_line_cut(TXT_CALLOUT, rot, cc, cc, cc, 255, AJ_ROW_COL[2].w);
        txt_draw_alpha(l, cx + AJ_ROW_COL[2].x, y + (AJ_ROW_LINE - l.h) * 0.5f, aText); }
      { l = txt_line_cut(TXT_CALLOUT, row_size_label(row_line_size(idx)), 220, 220, 220, 255, AJ_ROW_COL[3].w);
        txt_draw_alpha(l, cx + AJ_ROW_COL[3].x, y + (AJ_ROW_LINE - l.h) * 0.5f, aText); }
    } else {
      // GROUP: the addon name appears on the FIRST row of each block and vanishes
      // on the following ones — it is the grouping the person asked for, without spending a
      // header row on a list that is already long.
      const char *addon = row_line_addon(idx);
      const char *rot = addon[0] ? addon : i18n(row_origin_label(row_line_origin(idx)));
      int first = !rowOutsideGrouped || (i == 0) ||
                     strcasecmp(row_line_addon(rowList[i - 1]), addon) != 0 ||
                     row_line_origin(rowList[i - 1]) != row_line_origin(idx);
      if (first) {
        l = txt_line_cut(TXT_CALLOUT, rot, 200, 203, 212, 255, AJ_ROW_COL[1].w + AJ_ROW_COL[2].w);
        txt_draw_alpha(l, cx + AJ_ROW_COL[1].x, y + (AJ_ROW_LINE - l.h) * 0.5f, 1.0f);
      }
      { const char *action = focus ? "OK  Add to Home" : "";
        l = txt_line(TXT_CALLOUT, action, 150, 214, 158, 255);
        txt_draw_alpha(l, cx + AJ_ROW_COL[3].x, y + (AJ_ROW_LINE - l.h) * 0.5f, 1.0f); }
    }
    y += AJ_ROW_LINE + AJ_ROW_LGAP;
  }

  // Position in the list: with 200 rows the scroll bar would be 6 px.
  if (n > 0) {
    // THE HIGHLIGHT DOES NOT ENTER THE COUNT. It is in the list, but it is not a row:
    // saying "1 of 8" with the tab showing "7 of 7" would be two numbers of the same
    // set that do not match, and whoever reads believes the one that is nearest.
    int rowsN = n - (rowTab == 0 ? 1 : 0);
    if (rowTab == 0 && rowFocus == 0) snprintf(buf, sizeof buf, "%s", i18n("Spotlight"));
    else if (rowFocus >= n) snprintf(buf, sizeof buf, "%s", i18n("Button"));
    else snprintf(buf, sizeof buf, i18n("%d of %d"),
                  rowFocus + (rowTab == 0 ? 0 : 1), rowsN);
    l = txt_line(TXT_CAPTION, buf, 156, 159, 168, 255);
    txt_draw(l, cx + AJ_ROW_W - 40.0f - l.w, rowHeaderY);
  }

  // BUTTONS at the end of the list, side by side. "Fora" tab: "Agrupar por addon" (the
  // grouped/alphabetical toggle) and "Atualizar tudo". "Na Home" tab: only
  // "Atualizar tudo" — there the order is the home's and the person is the one who arranges it.
  { float sy = y + 14.0f, bw = AJ_ROW_W - 48.0f, bx = cx + 24.0f;
    int nb = (rowTab == 1) ? 2 : 1, b;
    float each = (bw - (nb - 1) * 16.0f) / nb;
    for (b = 0; b < nb; b++) {
      int ehGroup = (rowTab == 1 && b == 0);
      int pos = ehGroup ? n : (rowTab == 1 ? n + 1 : n);
      int focus = (rowFocus == pos && !rowInBar);
      const char *rot = ehGroup ? (rowOutsideGrouped ? "Grouped by add-on · OK: alphabetical list"
                                                     : "Alphabetical · OK: group by add-on")
                                  : "Refresh everything";
      GfxRect btn = { bx + b * (each + 16.0f), sy, each, 52.0f };
      // Focused button: filled with the accent colour, dark text, no ring.
      if (focus) gfx_color(btn, 26.0f / each, ar, ag, ab, 1.0f);
      else gfx_color(btn, 26.0f / each, NV_COLOR_FOCUS_R, NV_COLOR_FOCUS_G, NV_COLOR_FOCUS_B, 0.30f);
      { int ct = focus ? AJ_TEXT_DARK : 220;
        l = txt_line(TXT_CALLOUT, rot, ct, ct, ct, 255); }
      txt_draw(l, btn.x + (btn.w - l.w) * 0.5f, btn.y + (btn.h - l.h) * 0.5f);
    } }

  // THE FOCUSED ROW'S CARD: which addon it came from, movie or series, and how many
  // titles it has NOW (omitted before the Home assembles — "0 titulos" would be
  // a lie about a row that may be full).
  if (n > 0 && rowFocus >= 0 && rowFocus < n && !rowInBar &&
      rowList[rowFocus] == AJ_ROW_HIGHLIGHT) {
    l = txt_line_cut(TXT_CALLOUT, heroSourceLabel(), 232, 234, 241, 255,
                        AJ_ROW_W - 80.0f);
    txt_draw(l, cx + 40.0f, card.y + AJ_ROW_H - 232.0f);
    l = txt_line_cut(TXT_MINI,
        i18n("Automatic uses the first titles in the catalog; the shuffle changes on each launch; a row shows its own titles."),
        170, 173, 182, 255, AJ_ROW_W - 80.0f);
    txt_draw(l, cx + 40.0f, card.y + AJ_ROW_H - 200.0f);
  } else if (n > 0 && rowFocus >= 0 && rowFocus < n && !rowInBar) {
    int idx = rowList[rowFocus];
    int orig = row_line_origin(idx);
    const char *addon = row_line_addon(idx);
    const char *cont  = row_line_content(idx);
    int items = row_line_items(idx);
    char sheet[220];
    int k = snprintf(sheet, sizeof sheet, "%s", i18n(row_origin_label(orig)));
    if (addon && addon[0]) k += snprintf(sheet + k, sizeof sheet - (size_t)k, "  ·  %s", addon);
    if (cont && cont[0])   k += snprintf(sheet + k, sizeof sheet - (size_t)k, "  ·  %s", i18n(cont));
    if (items >= 0)
      snprintf(sheet + k, sizeof sheet - (size_t)k,
               items == 1 ? i18n("  ·  %d title") : i18n("  ·  %d titles"), items);
    l = txt_line_cut(TXT_CALLOUT, sheet, 232, 234, 241, 255, AJ_ROW_W - 80.0f);
    txt_draw(l, cx + 40.0f, card.y + AJ_ROW_H - 232.0f);
    // THE SECOND LINE BELONGS TO THE FOCUSED COLUMN when it has something to explain. The
    // row's origin was already said in the line above (the label and the addon); with
    // focus on "Card" or "Tamanho" the question of whoever is there is a different one.
    { const char *phrase = !strcmp(row_key(idx), ROW_SCHEDULE_KEY)
          ? (row_line_hidden(idx)
             ? "Upcoming episodes of the shows you follow, on a timeline. It starts off: press OK to add it to Home."
             : "Upcoming episodes of the shows you follow, on a timeline.")
          : !row_eh_trakt(row_key(idx)) ? row_origin_help(orig)
          : row_line_hidden(idx)
          ? "A row from your Trakt account, no addon needed. It starts off: press OK to add it to Home."
          : "A row from your Trakt account, no addon needed.";
      if (rowTab == 0 && !rowTook) {
        if (rowField == 2)
          phrase = row_accepts_kind(idx)
                ? aj_row_shape_help(row_line_kind(idx))
                : "This row has a shape of its own: see the line under its name.";
        else if (rowField == 3)
          phrase = "The factor applies to the type’s own measure, so the card keeps its proportions.";
      }
      l = txt_line_cut(TXT_MINI, phrase, 170, 173, 182, 255, AJ_ROW_W - 760.0f); }
    txt_draw(l, cx + 40.0f, card.y + AJ_ROW_H - 200.0f);
  }

  // THE PREVIEW OF THE FOCUSED COLUMN, in the free space to the right of the instructions.
  //
  // It only appears on the "Card" and "Tamanho" columns, which are the ones that offer a
  // choice without saying what it does. On the others the space stays empty on
  // purpose: drawing something there always would teach people to ignore the corner.
  if (rowTab == 0 && !rowTook && !rowInBar &&
      rowFocus >= 0 && rowFocus < n && rowList[rowFocus] >= 0 &&
      (rowField == 2 || rowField == 3)) {
    int idx = rowList[rowFocus];
    int accepts = row_accepts_kind(idx);
    int kind = accepts ? row_line_kind(idx) : ROW_KIND_AUTO;
    int size = row_line_size(idx);
    // The strip starts after the instructions column (which takes ~700px) and
    // sets the shapes on a common baseline: it is the baseline that lets one compare
    // height between them, which is half the information.
    // BOTTOM RIGHT CORNER, which is the only free rectangle of the card: the card
    // takes the left just above, and of the four instruction lines the longest
    // ends 788px from the card's left edge. MEASURED on the capture,
    // not estimated — that is how the first two attempts came out on top of
    // the text.
    float px = cx + 850.0f, base = card.y + AJ_ROW_H - 24.0f;
    float esc = 0.19f;   // 322 (the tallest card) x 0.19 = 61px
    int t;
    // ONLY THE CHOSEN ONE IS NAMED. Six labels side by side do not fit without
    // an ellipsis, and an ellipsis on a 9-character label teaches nothing — the
    // shapes explain themselves by the drawing, and the chosen one's name is already in the column.
    if (rowField == 2) {
      float x = px;
      for (t = 0; t < ROW_KIND_N; t++) {
        float w = AJ_ROW_SHAPE[t].w * esc;
        drawShape(x, base, t, esc, t == kind, ar, ag, ab);
        if (t == kind) {
          TxtLine rot = txt_line(TXT_MINI, row_kind_label(t), 236, 238, 243, 255);
          txt_draw(rot, x + (w - rot.w) * 0.5f,
                       base - AJ_ROW_SHAPE[t].h * esc - rot.h - 6.0f);
        }
        x += w + 22.0f;
      }
    } else {
      // SIZE: the SAME shape three times, at the three factors. What changes is the
      // size, so showing three different shapes would be changing two things.
      float x = px;
      int shapeBase = (accepts && kind != ROW_KIND_AUTO) ? kind : ROW_KIND_POSTER;
      for (t = 0; t < ROW_SIZE_N; t++) {
        float e = esc * row_size_scale(t);
        float w = AJ_ROW_SHAPE[shapeBase].w * e;
        drawShape(x, base, shapeBase, e, t == size, ar, ag, ab);
        if (t == size) {
          char rot[48];
          TxtLine lr;
          snprintf(rot, sizeof rot, "%s  %.0f%%", i18n(row_size_label(t)),
                   (double)(row_size_scale(t) * 100.0f));
          lr = txt_line(TXT_MINI, rot, 236, 238, 243, 255);
          txt_draw(lr, x + (w - lr.w) * 0.5f,
                       base - AJ_ROW_SHAPE[shapeBase].h * e - lr.h - 6.0f);
        }
        x += w + 46.0f;
      }
    }
  }

  // THE INSTRUCTION, written on the screen: the pick-up-and-move gesture is not discovered
  // on its own on a D-pad, and it changes with the item in hand and with the tab.
  y = card.y + AJ_ROW_H - 168.0f;
  if (rowTook == 2) {
    txt_block(TXT_CAPTION,
              "↑ ↓  Move the add-on block\n← →  Move just the row\nOK  Drop it here\nBack  Cancel",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 4);
  } else if (rowTook) {
    txt_block(TXT_CAPTION,
              "↑ ↓  Move the row\n← →  Move the add-on block\nOK  Drop it here\nBack  Cancel the move",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 4);
  } else if (rowInBar) {
    txt_block(TXT_CAPTION, "← →  Switch tab\n↓  Back to the list\nBack  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 3);
  } else if (rowFocus >= 0 && rowFocus < n && rowList[rowFocus] == AJ_ROW_HIGHLIGHT) {
    txt_block(TXT_CAPTION,
              "← →  Change what the spotlight shows\n"
              "OK  Next source\n"
              "↑ at the top  Tabs\n"
              "Back  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 4);
  } else if (rowTab == 1 && rowFocus < n) {
    txt_block(TXT_CAPTION,
              "↑ ↓  Pick a row · hold to jump by letter\n"
              "OK  Add to Home (queued if Home is full)\n"
              "↑ at the top  Tabs\n"
              "Back  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 4);
  } else if ((rowTab == 0 && rowFocus == n) || (rowTab == 1 && rowFocus == n + 1)) {
    txt_block(TXT_CAPTION,
              "OK  Sync the account and rebuild Home now (add-ons, collections and rows)\nBack  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 2);
  } else if (rowTab == 1 && rowFocus == n) {
    txt_block(TXT_CAPTION, "OK  Toggle between grouped by add-on and alphabetical\nBack  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 2);
  } else {
    txt_block(TXT_CAPTION,
              "↑ ↓  Pick a row\n"
              "← →  Switch column\n"
              "OK  Grab and move (Row column) · Remove, change card and size in the others\n"
              "Back  Close",
              206, 209, 218, cx + 40.0f, y, AJ_ROW_W - 80.0f, 36, 1, 4);
    if (rowFocus < n && rowField == 2 && !row_accepts_kind(rowList[rowFocus])) {
      // WIDTH UP TO THE STRIP OF SHAPES, and not the card's. The note sits at the same
      // height as the last instruction line ("Voltar Fechar", which is short) and,
      // with the full width, the two overlapped — visible in the album
      // capture. 800 px stop before the strip and after the instruction's text.
      l = txt_line_cut(TXT_MINI, reasonShapePinned(row_key(rowList[rowFocus])),
                          176, 179, 188, 255, 800.0f);
      txt_draw(l, cx + 40.0f, card.y + AJ_ROW_H - 24.0f);
    }
  }

  // NOTICE ("Home cheia...", "Adicionada..."): a pill in the card's footer for
  // a few seconds. It is the visible answer to OK, which on the "Fora" tab changes
  // nothing in the row the person is looking at.
  if (rowNotice[0] && SDL_GetTicks() < rowNoticeUntil) {
    l = txt_line(TXT_CALLOUT, rowNotice, 20, 22, 28, 255);
    { GfxRect pil = { cx + (AJ_ROW_W - l.w - 56.0f) * 0.5f, card.y + AJ_ROW_H - 84.0f, l.w + 56.0f, 48.0f };
      gfx_color(pil, NV_RADIUS_PILL, 0.96f, 0.86f, 0.52f, 0.96f);
      txt_draw(l, pil.x + 28.0f, pil.y + (pil.h - l.h) * 0.5f); }
  }
}

// PANEL OF THE "MEMORIA USADA POR IMAGENS" ROW: the number the row cuts is
// here whole, plus what it does not say on its own — how much the ceiling is, how much of the
// cache is what is ON SCREEN now, whether it has been evicting, and how the ceiling was
// chosen. Owner's request (16/09): "show the real value and not cut off, and
// put a chart and usage statistics beside it". Returns the height used.
//
// The numbers come from the cache itself (tex_stats, tex_budget_info,
// tex_history), not from calculations done here: if the cache changes its rule, the
// panel changes with it.
static float lineStat(float x, float y, float w, const char *rot, const char *val) {
  TxtLine r = txt_line(TXT_CAPTION, rot, 156, 159, 168, 255);
  TxtLine v = txt_line_cut(TXT_CAPTION, val, 226, 228, 236, 255, w - r.w - 16.0f);
  txt_draw(r, x, y);
  txt_draw(v, x + w - v.w, y);
  return 34.0f;
}

// PRESSURE COLOUR of the cache: green with headroom, yellow near the ceiling, red
// pressed against it. Owner's request (16/09): the chart and the bar now say with
// colour what the number says with digits. The bands come from the behaviour measured
// in tex_cache.c: above ~90% the cache evicts on every new art (pressed against it),
// between 70 and 90 it still absorbs a screen of rows without evicting.
static void colorPressure(float t, float *r, float *g, float *b) {
  if (t < 0.70f)      { *r = 0.24f; *g = 0.86f; *b = 0.52f; }   // #3ddc84
  else if (t < 0.90f) { *r = 0.96f; *g = 0.78f; *b = 0.30f; }   // ambar
  else                { *r = 0.93f; *g = 0.30f; *b = 0.30f; }   // vermelho
}

static float drawPanelImages(float x, float y, float w) {
  float y0 = y;
  int items = 0, pend = 0, hot = 0, mb = 0, fixed = 0, slots = 0;
  long bytes = 0, bytesQ = 0, memTotal = 0, ceiling;
  long hist[120]; int nh, i;
  char a[96], b[96];
  tex_stats(&items, &pend, &bytes, &hot, &bytesQ);
  tex_budget_info(&mb, &memTotal, &fixed, &slots);
  ceiling = tex_budget_bytes();
  if (ceiling <= 0) ceiling = 1;

  // 1. THE BAR: used over the ceiling, in the accent colour. The ceiling SHOWN is the
  // effective one (tex_budget_bytes), not the decided `mb`: on the retina Mac the
  // budget is mb x 4 and the row said "139 de 96 MB". On the TV the two are
  // the same.
  snprintf(a, sizeof a, i18n("%.1f of %d MB · %d%%"), bytes / 1048576.0,
           (int)(ceiling / 1048576), (int)(bytes * 100 / ceiling));
  y += lineStat(x, y, w, i18n("In use"), a);
  { GfxRect rail = { x, y, w, 8.0f };
    float t = (float)bytes / (float)ceiling; if (t > 1.0f) t = 1.0f;
    float pr, pg, pb;
    GfxRect full = { x, y, w * t, 8.0f };
    GfxRect inScreen = { x, y, w * ((float)bytesQ / (float)ceiling), 8.0f };
    colorPressure(t, &pr, &pg, &pb);
    gfx_color(rail, 0.5f, 0.94f, 0.94f, 0.96f, 0.16f);
    if (full.w > 0.5f) gfx_color(full, 0.5f, pr, pg, pb, 0.55f);
    // The stretch that is ON SCREEN now, stronger: it is the part that cannot
    // be evicted without flicker (see `quente` in tex_cache.c).
    if (inScreen.w > 0.5f && inScreen.w <= full.w) gfx_color(inScreen, 0.5f, pr, pg, pb, 1.0f);
    y += 8.0f + 22.0f; }

  // 2. THE CHART: occupancy over the last two minutes, one column per second,
  // on the ceiling's scale. A flat line is a cache that has settled; sawtooth is
  // cyclic eviction — the shape of the defect this cache had.
  nh = tex_history(hist, 120);
  { float gh = 84.0f, gx = x, gw = w;
    GfxRect bg = { gx, y, gw, gh };
    gfx_color(bg, 0.0f, 1.0f, 1.0f, 1.0f, 0.06f);
    if (nh > 1) {
      float step = gw / 120.0f;
      for (i = 0; i < nh; i++) {
        float t = (float)hist[i] / (float)ceiling;
        float h = gh * t, pr, pg, pb;
        if (h > gh) h = gh;
        if (h < 1.0f) continue;
        // Each column with the pressure colour of THAT second: a chart that
        // goes green, rises to yellow and turns red is the story of the
        // cache filling — and a continuous red band is it pressed against the ceiling.
        colorPressure(t, &pr, &pg, &pb);
        GfxRect col = { gx + gw - (float)(nh - i) * step, y + gh - h, step + 0.5f, h };
        gfx_color(col, 0.0f, pr, pg, pb, 0.80f);
      }
      // Reference lines at 70% and 90%, so the eye knows where the colour turns.
      { GfxRect l70 = { gx, y + gh * 0.30f, gw, 1.0f };
        GfxRect l90 = { gx, y + gh * 0.10f, gw, 1.0f };
        gfx_color(l70, 0.0f, 1.0f, 1.0f, 1.0f, 0.10f);
        gfx_color(l90, 0.0f, 1.0f, 1.0f, 1.0f, 0.10f); }
    }
    { TxtLine l = txt_line(TXT_MINI, i18n("last 2 min · scale is the ceiling"), 130, 133, 142, 255);
      txt_draw(l, gx, y + gh + 6.0f); }
    y += gh + 34.0f; }

  // 3. AS ESTATISTICAS.
  snprintf(a, sizeof a, i18n("%d images · %.1f MB"), hot, bytesQ / 1048576.0);
  y += lineStat(x, y, w, i18n("On screen now"), a);
  snprintf(a, sizeof a, i18n("%d images · %d loading"), items, pend);
  y += lineStat(x, y, w, i18n("In cache"), a);
  snprintf(a, sizeof a, i18n("%d of %d"), items + pend, slots);
  y += lineStat(x, y, w, i18n("Slots"), a);
  snprintf(a, sizeof a, i18n("%ld · %ld on screen"), tex_dumps_total, tex_dumps_hot_total);
  y += lineStat(x, y, w, i18n("Evicted this session"), a);
  snprintf(a, sizeof a, i18n("%.1f MB"), tex_cache_disk_bytes() / 1048576.0);
  y += lineStat(x, y, w, i18n("Downloaded this session"), a);
  if (fixed == 1)      snprintf(b, sizeof b, "%s", i18n("fixed in this build"));
  else if (fixed == 2) snprintf(b, sizeof b, "%s", "NUVIO_TEX_MB");
  else if (fixed == 3) snprintf(b, sizeof b, "%s", i18n("chosen in Settings"));
  else if (memTotal > 0) snprintf(b, sizeof b, i18n("from the TV RAM (%.1f GB)"), memTotal / 1024.0);
  else snprintf(b, sizeof b, "%s", i18n("default"));
  // The ceiling shown is the effective one (on the retina Mac it is mb x 4; on the TV, the same).
  snprintf(a, sizeof a, "%d MB · %s", (int)(ceiling / 1048576), b);
  y += lineStat(x, y, w, i18n("Ceiling"), a);
  return y - y0;
}


// What the last Trakt read brought: four rows of Services until the settings review.
static float drawPanelTrakt(float x, float y, float w) {
  float y0 = y;
  char v[96];
  TvState e;
  trakt_watched_state(&e);
  if (!e.when) return 0.0f;
  snprintf(v, sizeof v, "%d", e.movies);
  y += lineStat(x, y, w, i18n("Movies watched"), v);
  snprintf(v, sizeof v, i18n("%d · %d caught up"), e.series, e.completed_ones);
  y += lineStat(x, y, w, i18n("Shows"), v);
  snprintf(v, sizeof v, "%d", e.episodes);
  y += lineStat(x, y, w, i18n("Episodes watched"), v);
  snprintf(v, sizeof v, "%d", e.list);
  y += lineStat(x, y, w, i18n("In your watchlist"), v);
  return y - y0;
}

// PREVIEW DRAWN IN THE HELP PANEL (owner, 20/09/2026: "icons and charts on
// the ones that lack them"). It is not an image: it is the same primitives as the screen, with the
// option's CURRENT VALUE — changing the option changes the drawing at once. Only for what has
// a shape: poster size and corner, Continuar assistindo style, row
// limit, home layout, maximum quality. Returns the height taken.
static void previewPoster(float x, float y, float w, float h, float radiusPx, float ar, float ag, float ab, float a) {
  float r = radiusPx / (w < h ? w : h);
  if (r > 0.5f) r = 0.5f;
  gfx_color((GfxRect){ x, y, w, h }, r, 0.30f, 0.32f, 0.38f, a);
  // Um "poster" abstrato: faixa clara em cima, titulo em baixo.
  gfx_color((GfxRect){ x + w * 0.18f, y + h * 0.14f, w * 0.64f, h * 0.10f }, 0.5f, 0.86f, 0.87f, 0.90f, 0.35f * a);
  gfx_color((GfxRect){ x + w * 0.12f, y + h * 0.78f, w * 0.50f, h * 0.06f }, 0.5f, ar, ag, ab, 0.9f * a);
}
static float drawPreview(int op, float x, float y, float w) {
  float ar, ag, ab, y0 = y;
  settings_accent(&ar, &ag, &ab);
  switch (op) {
    case AJ_M_SIZE: case AJ_RADIUS_DP: {
      // Three posters at the size Home really gives them, or as much of it as fits in
      // the column; the middle one focused.
      float ch = settings_one_row() ? 276.0f + settings_one_lift() : (float)value[AJ_WIDTH_DP] * 3.0f;
      float cw = ch / 1.5f, gap = 18.0f, radius = settings_radius_poster_px();
      float esc = (w - 2.0f * gap) / (3.0f * (150.0f * 2.0f));   // the biggest size fills it
      int i;
      cw *= esc; ch *= esc; radius *= esc;
      for (i = 0; i < 3; i++) {
        float px = x + (float)i * (cw + gap);
        if (i == 1) gfx_color((GfxRect){ px - 4.0f, y - 4.0f, cw + 8.0f, ch + 8.0f }, (radius + 4.0f) / (cw + 8.0f), ar, ag, ab, 0.95f);
        previewPoster(px, y, cw, ch, radius, ar, ag, ab, 1.0f);
      }
      return ch + 8.0f;
    }
    case AJ_ROW_LIMIT: {
      // Home as a strip of rows, as many as the limit.
      int n = value[AJ_ROW_LIMIT], i, k;
      float row_i = 22.0f, gap = 8.0f, top = 58.0f, mh = 300.0f;
      gfx_color((GfxRect){ x, y, w, mh }, 12.0f / mh, 0.09f, 0.095f, 0.11f, 1.0f);
      gfx_color((GfxRect){ x + 12.0f, y + 12.0f, w - 24.0f, top }, 8.0f / top, 0.22f, 0.24f, 0.30f, 1.0f);
      for (i = 0; i < n; i++) {
        float fy = y + 12.0f + top + 12.0f + (float)i * (row_i + gap);
        if (fy + row_i > y + mh - 8.0f) break;
        for (k = 0; k < 7; k++)
          gfx_color((GfxRect){ x + 12.0f + (float)k * ((w - 24.0f) / 7.0f), fy, (w - 24.0f) / 7.0f - 6.0f, row_i },
                  4.0f / row_i, 0.28f, 0.30f, 0.36f, 1.0f);
      }
      return mh + 8.0f;
    }
    case AJ_M_CW_SHAPE: {
      int i;
      for (i = 0; i < 2; i++) {
        float h = 150.0f, cw = i ? h / 1.5f : h / 0.5625f, px = i ? x + h / 0.5625f + 18.0f : x;
        float al = (i == value[op]) ? 1.0f : 0.35f;
        if (px + cw > x + w) break;
        if (i == value[op]) gfx_color((GfxRect){ px - 4.0f, y - 4.0f, cw + 8.0f, h + 8.0f }, 12.0f / (cw < h ? cw + 8.0f : h + 8.0f), ar, ag, ab, 0.95f);
        gfx_color((GfxRect){ px, y, cw, h }, 8.0f / (cw < h ? cw : h), 0.30f, 0.32f, 0.38f, al);
        gfx_color((GfxRect){ px + 10.0f, y + h - 14.0f, cw * 0.5f, 4.0f }, 0.5f, ar, ag, ab, 0.9f * al);
      }
      return 158.0f;
    }
    case AJ_LANDSCAPE: case AJ_HERO_FULL: case AJ_HERO: {
      // A small Home: the picture behind everything or in a block on top, and upright
      // or wide posters.
      float mh = w * 0.5625f;
      int one = settings_one_row(), full = one || is_on(AJ_HERO_FULL), landscape = is_on(AJ_LANDSCAPE);
      int spot = settings_hero_on(), n = landscape ? 4 : 6, k;
      float cw = (w - 24.0f) / (float)n - 8.0f, ch = landscape ? cw * 0.5625f : cw * 1.5f;
      float fy = one ? y + mh - ch - 14.0f : y + (!spot ? 14.0f : full ? mh * 0.5f : mh * 0.40f + 12.0f);
      gfx_color((GfxRect){ x, y, w, mh }, 12.0f / mh, 0.09f, 0.095f, 0.11f, 1.0f);
      if (spot && full) gfx_color((GfxRect){ x, y, w, mh }, 12.0f / mh, 0.17f, 0.185f, 0.23f, 1.0f);
      else if (spot) gfx_color((GfxRect){ x + 12.0f, y + 12.0f, w - 24.0f, mh * 0.40f }, 8.0f / (mh * 0.40f), 0.22f, 0.24f, 0.30f, 1.0f);
      if (spot) gfx_color((GfxRect){ x + 24.0f, y + mh * 0.18f, w * 0.30f, 10.0f }, 0.5f, 0.86f, 0.87f, 0.90f, 0.6f);
      for (; fy + ch < y + mh - 6.0f; fy += one ? mh : ch + 8.0f)
        for (k = 0; k < n; k++)
          gfx_color((GfxRect){ x + 12.0f + (float)k * (cw + 8.0f), fy, cw, ch }, 6.0f / (cw < ch ? cw : ch), 0.34f, 0.36f, 0.43f, 1.0f);
      return mh + 8.0f;
    }
    case AJ_QUALITY: {
      // Four bars, one per resolution; the ones the ceiling lets through are lit.
      static const char *R[] = { "720p", "1080p", "4K" };
      int ceiling = value[AJ_QUALITY], i;   // 0 auto, 1 4K, 2 1080p, 3 720p
      float bw = (w - 2.0f * 14.0f) / 3.0f;
      for (i = 0; i < 3; i++) {
        int passes = ceiling == 0 || (ceiling == 1) || (ceiling == 2 && i <= 1) || (ceiling == 3 && i == 0);
        float bh = 40.0f + (float)i * 40.0f, px = x + (float)i * (bw + 14.0f);
        gfx_color((GfxRect){ px, y + 120.0f - bh, bw, bh }, 6.0f / bw, passes ? ar : 0.30f, passes ? ag : 0.32f, passes ? ab : 0.38f, passes ? 0.9f : 0.6f);
        { TxtLine l = txt_line(TXT_MINI, R[i], 200, 203, 210, 255);
          txt_draw(l, px + (bw - l.w) * 0.5f, y + 128.0f); }
      }
      return 128.0f + 30.0f;
    }
    default: return 0.0f;
  }
  (void)y0;
}

// Lines the help may take: the longest one has to fit whole.
#define AJ_HELP_LINES 13
static char infoNow[720], infoWas[720], infoNameNow[160], infoNameWas[160];   // the column on the right
static int infoSecNow, infoSecWas;
static char infoEffNow[500], infoEffWas[500];   // what it depends on, in green
static int infoOpNow = -1, infoOpWas = -1;   // and the row whose drawing is under the words
static float infoDrawY, infoDrawYWas;

// The drawing under the words of a row, for the rows that have one.
static void infoDrawing(int op, float x, float y, float w) {
  if (op == AJ_TEX_MB) drawPanelImages(x, y, w);
  else if (op == AJ_TK_LAST) drawPanelTrakt(x, y, w);
  else drawPreview(op, x, y, w);
}

void settings_draw(Uint32 now) {
  drawnEm = now ? now : 1u;
  // Own opaque background: the screen covers everything and cannot depend on whoever drew
  // before it — without this the home shows between the list rows.
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  // The screen was already cleared with THIS SAME COLOUR by glClearColor/glClear in
  // main.c before app_draw. Painting over it was a full-screen
  // layer thrown away per frame — and the dominant cost on this GPU is fill
  // rate (gfx.c records that TWO full-screen layers dropped the
  // Mali-G71 to ~40fps). Do not restore it without first changing the clear colour.
  (void)screen;
  buildScreen();

  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  settings_bg_blurred();

  int sec = secCurrent;
  const Item *itSec = &SCREEN[secIni[sec]];
  // A category already says what it is on its own row: nothing on the right.
  const char *help = focusIndex || focusOp < 0 ? "" : helpOption(focusOp);
  drawIndex();
  // The glass card behind the options: from the first row to the last one on
  // screen, so a short category gets a short card, like on 1.6.
  { float ini = AJ_TOP - scrollY + AJ_SEC_HEADER - 14.0f;
    float end_pos = AJ_TOP - scrollY + yOfItem(secEnd(sec) - 1) + heightItem(secEnd(sec) - 1) + 6.0f;
    if (ini < AJ_TOP) ini = AJ_TOP;
    if (end_pos > AJ_BASE) end_pos = AJ_BASE;
    if (end_pos > ini + 40.0f) {
      GfxRect card = { AJ_LIST_X - 16.0f, ini, AJ_LIST_W + 32.0f, end_pos - ini };
      if (settings_bg_oled()) {
        // OLED: a solid, slightly lifted surface instead of glass over art.
        gfx_color(card, 26.0f / card.h, 0.075f, 0.078f, 0.086f, 1.0f);
        gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0, 26.0f / card.h, 1.0f, 1.0f, 1.0f, 0.08f);
      } else {
        gfx_color(card, 26.0f / card.h, 0.80f, 0.80f, 0.82f, 0.13f);
        gfx_rect(card, 0, GFX_RING, 0, 0.002f, 0, 26.0f / card.h, 1.0f, 1.0f, 1.0f, 0.16f);
      }
    } }
  // THE COLUMN ON THE RIGHT: what the focused row does, in full, what it depends on in
  // green, and a drawing of it when it has a shape.
  float groupAnt = gfx_opacity_group;
  unsigned long recInfo = txt_refused;
  { int key2 = focusIndex ? -1 - sec : focusItem * 1000 + focusOp + 1;
    if (key2 != infoKey) {
      snprintf(infoWas, sizeof infoWas, "%s", infoNow);
      snprintf(infoNameWas, sizeof infoNameWas, "%s", infoNameNow);
      snprintf(infoEffWas, sizeof infoEffWas, "%s", infoEffNow);
      infoSecWas = infoSecNow; infoOpWas = infoOpNow; infoDrawYWas = infoDrawY;
      infoKey = key2; infoReady = 0; infoSince = now;
    } }
  snprintf(infoNow, sizeof infoNow, "%s", help ? help : "");
  snprintf(infoNameNow, sizeof infoNameNow, "%s",
           focusIndex || focusOp < 0 ? "" : OPTIONS[focusOp].label2);
  infoSecNow = sec;
  infoOpNow = focusIndex ? -1 : focusOp;
  { const char *effect = infoOpNow < 0 ? NULL : effectOption(infoOpNow);
    snprintf(infoEffNow, sizeof infoEffNow, "%s", effect ? effect : ""); }
  // The words of the row before leave while the new ones come in.
  if (infoWas[0] && infoSecWas == sec && !settings_animations_reduced() && now - infoSince < 120u) {
    float k = 1.0f - (float)(now - infoSince) / 120.0f;
    float w = NV_SCREEN_W - AJ_INFO_X - 56.0f, y = AJ_TOP + AJ_SEC_HEADER - 4.0f;
    y += txt_block(TXT_HEADLINE, infoNameWas, 246, 246, 248, AJ_INFO_X, y, w, 43.0f, k, 2) + 14.0f;
    y += txt_block(TXT_CAPTION, infoWas, 218, 218, 222, AJ_INFO_X, y, w, 31.0f, k, AJ_HELP_LINES);
    if (infoEffWas[0]) txt_block(TXT_CAPTION, infoEffWas, 175, 214, 172, AJ_INFO_X, y + 14.0f, w, 31.0f, k, 6);
    if (infoOpWas >= 0) {
      gfx_opacity_group = groupAnt * k;
      infoDrawing(infoOpWas, AJ_INFO_X, infoDrawYWas, w);
      gfx_opacity_group = groupAnt;
    }
  }
  if (!infoReady) { gfx_opacity_group = 0.0f; txt_boost(8); }
  else if (!settings_animations_reduced() && now - infoReadyEm < 140u)
    gfx_opacity_group = groupAnt * (float)(now - infoReadyEm) / 140.0f;
  if (!focusIndex && focusOp >= 0) {
    GfxRect info = { AJ_INFO_X, AJ_TOP + AJ_SEC_HEADER - 14.0f,
                     NV_SCREEN_W - AJ_INFO_X - 56.0f, AJ_BASE - AJ_TOP - AJ_SEC_HEADER };
    const char *name_str = OPTIONS[focusOp].label2;
    float ix = info.x, iw = info.w, iy = info.y + 10.0f;
    gfx_crop(info.x - 4.0f, info.y, info.w + 8.0f, info.h);
    iy += txt_block(TXT_HEADLINE, name_str, 246, 246, 248, ix, iy, iw, 43.0f, 1.0f, 2);
    iy += 14.0f;
    iy += txt_block(TXT_CAPTION, help, 218, 218, 222, ix, iy, iw, 31.0f, 1.0f, AJ_HELP_LINES);
    // THE LOG LINK, big enough to read off the TV and type on a phone.
    if (focusOp == AJ_SEND_LOG && notices_send_state() == 2 &&
        notices_send_link()[0]) {
      TxtLine cab = txt_line(TXT_CAPTION, i18n("Log link:"), 175, 214, 172, 255);
      TxtLine lk = txt_line_cut(TXT_TITLE2, notices_send_link(), 246, 246, 248, 255, iw);
      iy += 22.0f;
      txt_draw(cab, ix, iy); iy += cab.h + 8.0f;
      txt_draw(lk, ix, iy); iy += lk.h;
    }
    { if (infoEffNow[0]) {
        iy += 14.0f;
        iy += txt_block(TXT_CAPTION, infoEffNow, 175, 214, 172, ix, iy, iw, 31.0f, 1.0f, 6);
      }
      iy += 24.0f;
      infoDrawY = iy;
      infoDrawing(focusOp, ix, iy, iw);
    }
    gfx_no_crop();
  }
  gfx_opacity_group = groupAnt;
  if (!infoReady && (txt_refused == recInfo || now - infoSince > AJ_WARMS_MAX_MS)) {
    infoReady = 1;
    infoReadyEm = now;
  }

  gfx_crop(AJ_LIST_X - NV_RING_FOCUS, AJ_TOP,
           AJ_LIST_W + NV_RING_FOCUS * 2, AJ_BASE - AJ_TOP);
  float y = AJ_TOP - scrollY;
  int warmsPage = !pageReady;
  float aPage = warmsPage ? 1.0f : anim_smooth(pageA);
  float dxPage = warmsPage ? 0.0f : (1.0f - aPage) * 28.0f;
  unsigned long recPage = txt_refused;
  if (warmsPage) { gfx_opacity_group = 0.0f; txt_boost(8); }
  { int i;
    // CATEGORY HEADER: title and subtitle, the web's `settings-content-header`.
    // The subtitle is what says what the category covers before
    // going down through it.
    float aC = topFade(y) * aPage;
    if (aC > 0.005f && y < AJ_BASE) {
      TxtLine ts = txt_line(TXT_HEADLINE, itSec->title_text, 236, 238, 242, 255);
      TxtLine tsub = txt_line_cut(TXT_CAPTION, itSec->sub, 160, 163, 172, 255,
                                      AJ_LIST_W - AJ_PAD * 2.0f);
      txt_draw_alpha(ts, AJ_LIST_X + AJ_PAD + dxPage, y, aC);
      txt_draw_alpha(tsub, AJ_LIST_X + AJ_PAD + dxPage, y + ts.h + 8.0f, aC);
    }
    y += AJ_SEC_HEADER;
    for (i = secIni[sec] + 1; i < secEnd(sec); i++) {
      const Item *it = &SCREEN[i];
      if (!visible(i)) continue;
      if (it->kind == IT_ROT) {
        // Block label plus a thin rule: without the rule, a grey label in the middle of
        // dark rows reads as one more disabled row.
        float aS = topFade(y) * aPage;
        if (aS > 0.005f && y < AJ_BASE) {
          TxtLine tsub = txt_line(TXT_CAPTION, it->title_text, 156, 159, 168, 255);
          GfxRect thread = { AJ_LIST_X + AJ_PAD + tsub.w + 18.0f + dxPage,
                          y + AJ_SUB_HEADER - 22.0f,
                          AJ_LIST_W - AJ_PAD * 2.0f - tsub.w - 18.0f, 1.0f };
          txt_draw_alpha(tsub, AJ_LIST_X + AJ_PAD + dxPage,
                             y + AJ_SUB_HEADER - tsub.h - 12.0f, aS);
          if (thread.w > 20.0f)
            gfx_color(thread, 0.5f, 0.60f, 0.62f, 0.68f, 0.20f * aS);
        }
      } else if (it->kind == IT_OPC) {
        drawLine(i, y, animItem[i], dxPage, aPage);
      }
      y += heightItem(i);
    }
  }
  gfx_no_crop();
  if (warmsPage) {
    gfx_opacity_group = groupAnt;
    if (txt_refused == recPage || now - pageSince > AJ_WARMS_MAX_MS)
      pageReady = 1;
    else app_snap_wait();
  }

  float total = yOfItem(secEnd(sec) - 1) + heightItem(secEnd(sec) - 1);
  float window = AJ_BASE - AJ_TOP;
  if (total > window) {
    float height_px = window * window / total;
    float sy = AJ_TOP + (window - height_px) * anim_clamp(scrollY / (total - window), 0, 1);
    gfx_color((GfxRect){ AJ_LIST_X + AJ_LIST_W + 18, AJ_TOP, 3, window },
            1.5f / window, 0.60f, 0.62f, 0.66f, 0.14f);
    gfx_color((GfxRect){ AJ_LIST_X + AJ_LIST_W + 18, sy, 3, height_px },
            1.5f / height_px, 0.80f, 0.82f, 0.86f, 0.8f);
  }

}

int settings_modal_is_open(void) {
  TraState ta = trakt_auth_state();
  SmkState sa = simkl_auth_state();
  return rowIsOpen || choiceIsOpen || favoritesIsOpen || styleIsOpen || searchIsOpen || keyboard_is_open() || field_is_open() || phone_card_is_open() || live_add_is_open() || truehd_card_is_open() || dolby_card_is_open() || nord_card_is_open() || trusted_card_is_open() ||
         ta == TRA_REQUESTING || ta == TRA_WAITING || ta == TRA_ERROR ||
         sa == SMK_REQUESTING || sa == SMK_WAITING || sa == SMK_ERROR;
}

// THE SHEETS FADE. One is closed for everybody the moment Back or OK says so, and what
// is left of it is only a drawing, over the page that already answers to the keys.
static void sheetDraw(Uint32 now, float target) {
  static void (*const DRAW[])(void) = { drawRows, drawChoice, drawFavorites, drawStyle, drawSearch };
  static Uint32 last;
  const float group = gfx_opacity_group;
  float dt = last && now - last < 100u ? (float)(now - last) / 1000.0f : 0.016f;
  last = now;
  if (settings_animations_reduced()) sheetA = target;
  else if (sheetA < target) sheetA = sheetA + dt / 0.18f > 1.0f ? 1.0f : sheetA + dt / 0.18f;
  else if (sheetA > target) sheetA = sheetA - dt / 0.18f < 0.0f ? 0.0f : sheetA - dt / 0.18f;
  if (sheetA > 0.0f) {
    gfx_opacity_group = group * anim_smooth(sheetA);
    DRAW[sheetOn - 1]();
    gfx_opacity_group = group;
  }
  if (sheetA <= 0.0f && target <= 0.0f) sheetOn = 0;
}
void settings_sheet_leaves(Uint32 now) {
  if (sheetOn && !settings_modal_is_open()) sheetDraw(now, 0.0f);
  phone_card_draw(now);
  truehd_card_draw();
  dolby_card_draw();
  nord_card_draw();
  trusted_card_draw();
  live_add_draw(now);
}

// Drawn after the top bar: it belongs to the screen's background and has to
// stay behind the sheet, including when the background is captured for blur.
void settings_modal_draw(Uint32 now) {
  int open = rowIsOpen ? 1 : choiceIsOpen ? 2 : favoritesIsOpen ? 3 : styleIsOpen ? 4 : searchIsOpen ? 5 : 0;
  if (open && open != sheetOn) { sheetOn = open; sheetA = 0.0f; }
  if (open) sheetDraw(now, 1.0f);

  // On top of everything: while a link is in progress, it is the screen's
  // question.
  { TraState ta = trakt_auth_state();
    SmkState sa = simkl_auth_state();
    if (ta == TRA_REQUESTING || ta == TRA_WAITING || ta == TRA_ERROR)
      drawLink("Trakt", trakt_auth_code(), trakt_auth_url(),
                     trakt_auth_error(), ta == TRA_WAITING);
    else if (sa == SMK_REQUESTING || sa == SMK_WAITING || sa == SMK_ERROR)
      drawLink("Simkl", simkl_auth_code(), simkl_auth_url(),
                     simkl_auth_error(), sa == SMK_WAITING); }

  // The typing modal is the last: it is always the screen's most recent question,
  // and has to stay on top even of the link card.
  if (keyboard_is_open()) keyboard_draw(now);
  phone_card_draw(now);
  truehd_card_draw();
  dolby_card_draw();
  nord_card_draw();
  trusted_card_draw();
  live_add_draw(now);
  if (!live_add_is_open()) field_draw(now);
}
