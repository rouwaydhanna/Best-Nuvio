// Ajustes (Settings) screen: a vertical list of options in sections, label on the left and
// value on the right.
//
// The LAYOUT keys are the same as js/data/local/layoutPreferences.js of the web
// app, with the same names, the same factory defaults and — where the port draws
// the screen — the same effect. They are not preferences invented for the port: the owner
// already changes them on the web's Ajustes screen, and his home depends on them.
//
// The values are saved in <dir>/ajustes.txt, one key per line.
#ifndef NV_SETTINGS_H
#define NV_SETTINGS_H
#include <SDL2/SDL.h>

int  settings_start(void);

// Folder where the settings are read and saved. Call once, at the start.
void settings_dir(const char *dir);
void settings_event(const SDL_Event *e);
void settings_update(float dt, Uint32 now);
void settings_draw(Uint32 now);
int  settings_modal_is_open(void);
void settings_modal_draw(Uint32 now);
int  settings_wants_quit(void);
// 1 when the "Addons" row was triggered. Read and zeroed on the call.
int  settings_asked_addons(void);   // 1 when Back should close the screen
int  settings_asked_plugins(void);
int  settings_asked_swap_profile(void);
// Copies the active profile's age-rating limit (restriction.c) into the screen.
void settings_sync_rating(void);
int  settings_asked_diagnostics(void);
// OK on "Teste de velocidade" (Ajustes › Diagnóstico). Read and zeroed by app.c.
int  settings_asked_speed(void);
// The next opening of the screen (settings_start) lands focus on "Cor de
// destaque" instead of the first row. It is the "Experimentar a cor viva" of the
// 1.4.8 card: call BEFORE switching to SCREEN_SETTINGS.
void settings_open_in_color(void);
// The focused row (AJ_* index; -1 with focus on a group), for tests to
// check where the screen opened.
int  settings_option_em_focus(void);
// 1 = focus is on the category column, which is where the screen always opens —
// except right after settings_open_in_color, which lands on the list.
int  settings_focus_no_index(void);
void settings_end(void);

// Read by the rest of the app. "Animacoes reduzidas" is the one that matters most: with
// it on, whoever animates should go straight to the target instead of calling anim_spring —
// it is an accessibility setting, not a taste, and a screen that ignores it is
// no use to whoever turned it on.
int settings_animations_reduced(void);
int settings_dolby_vision(void);
int settings_dolby_atmos(void);
// pauseOverlayEnabled: the fact-sheet panel that comes up a few seconds after
// pausing the video. See pause_screen.h.
int settings_pause_overlay(void);
// 1 = on pressing Play, OPEN THE SOURCES SHEET instead of choosing
// by itself. Default 0: whoever never entered Ajustes keeps the usual
// automatic choice.
//
// A tester's request, with the right argument: the sources of one title
// differ in resolution, video codec and audio track, and that choice belongs to
// whoever is watching. The automatic mode still exists because it is also true that
// asking on EVERY playback is tiring — that is why it is an option, and does not change
// behaviour.
//
// DOES NOT APPLY TO A LIVE CHANNEL: there the sheet would come in between one zap and another, and the
// guide's own flow already chooses by the playlist that answers (see playChannel).
int settings_source_manual(void);

// "Fonte automatica" = "Primeira da lista" (issue #130): the automatic mode plays
// the first source in the addon's order and checks ONLY it. 0 = "Melhor fonte", the
// scoring rule of streams.c. See auto_source.h.
int settings_source_first(void);
// "Hide bad sources": see source_filter.h. Applies to movies and episodes, in the
// Sources sheet, Play and the poster badges.
int settings_hide_bad_sources(void);
// "Outra fonte se falhar": how many OTHER sources the automatic mode tries when the
// chosen one does not open (0..3; 0 = none). Does not apply to a manual choice nor
// to a live channel, which has its own watchdog in app.c.
int settings_source_refill(void);

int settings_lang_english(void);
// SCREENSAVER (screensaver.h). Minutes of idle before it starts (0 = off), what
// it shows, seconds per picture, clock style, title name on/off.
#define SCREENSAVER_MIX     0
#define SCREENSAVER_RESUME   1
#define SCREENSAVER_LIST       2
#define SCREENSAVER_HOME        3
#define SCREENSAVER_SO_CLOCK  4
#define SCREENSAVER_NIGHT_CLOCK 5   // the two eyes as clock hands (eyes.h)
#define SCREENSAVER_CLOCK_DATA 0
#define SCREENSAVER_CLOCK_SO   1
#define SCREENSAVER_CLOCK_NOT  2
int settings_screensaver_minutes(void);
int settings_screensaver_source(void);
int settings_screensaver_swap_s(void);
int settings_screensaver_clock(void);
int settings_screensaver_info(void);
// Interface font on this TV: 0 Inter, 1 DM Sans, 2 Open Sans.
int settings_source_app(void);
// 1.6 DESIGN (Settings > Appearance). settings_style16: the "1.6" preset is the
// active style. The others are the rows it writes, each switchable on its own:
// condensed (Roboto Condensed) titles instead of the interface font, the soft
// accent glow around the focused card, dimming whatever is not in focus, and
// true-black backgrounds for OLED panels.
int settings_style16(void);
int settings_titles_condensed(void);
int settings_focus_glow(void);
int settings_focus_darkens(void);
int settings_bg_oled(void);
int settings_bar_right(void);
int settings_ep_thin(void);
int settings_page_tabs(void);
int settings_subtitle_hdr_smooth(void);   // 1 = dim text subtitles on HDR/DV video
int settings_subtitle_catch_up(void); // 1 = going back a little turns subtitles on until you catch up
int settings_subtitle_up(void);      // 1 = subtitles rise above the player controls
int settings_controls_hdr(void);     // 1 = dim the player controls on HDR/DV video
int settings_art_drift(void);        // 1 = backdrops zoom and pan slowly (gfx_drift)
int settings_ready_line(void);       // 1 = best source's quality beside Play
int settings_watched_dim(void);      // 1 = watched posters darker on Home
int settings_schedule_art(void);     // 1 = focused title's art behind the Schedule tab
// The three seconds when the app starts (opening.h).
enum { OPENING_SOUND = 0, OPENING_SILENT = 1, OPENING_OFF = 2 };
int settings_opening(void);
// How much of the two eyes there is in daily use (eyes.h).
enum { EYES_ALL = 0, EYES_MENU = 1, EYES_QUIET = 2, EYES_OFF = 3 };
int settings_eyes(void);
int settings_ep_spotlight(void);     // 1 = focused episode big above the row (title page)
// 2.0
int settings_one_row(void);          // 1 = Home and title pages: full picture, one row at a time
int settings_tonight(void);          // 1 = the mixed "Tonight" row first on Home
int settings_three_places(void);     // 1 = top bar with Home, Find and Yours
int settings_corner(void);           // 1 = Back shrinks a movie or episode into a corner
int settings_quiet_badges(void);     // 1 = poster badges coloured only on focus

// FOCUS RING COLOUR, chosen in "Cor de destaque" or inherited from the account
// (selected_theme). A "theme" in this app is only this: see THEME_ACCENT in
// settings.c for why it is not the whole palette. White is the default, which
// is exactly the ring that has always existed.
void settings_accent(float *r, float *g, float *b);
// 0 = fixed theme; LIVE_COLOR_IMMERSIVE: highlight, gradient and ambient light follow the
// art of the title in scene (live_color.h). The choice is LOCAL: it does not go up to the account
// and the account does not undo it (see
// settings_apply_blob / settings_merge_blob).
int  settings_color_live(void);
// With the dynamic theme, the highlight uses the logo's colour automatically.
int  settings_color_logo(void);
// The SAME colour plus the INK that contrasts with it: returns 0.067 (#111) over a
// light accent and 1.0 (white) over a dark accent, Rec.709 luminance with the
// step at 0.55. It is the FOCUS rule of layout.h (fill in the accent
// colour, no ring) in one call, so every button uses the same calculation.
float settings_accent_ink(float *r, float *g, float *b);
// THE SAME INK IN 0..255, for whoever builds txt_line: primary (255 or 20)
// and secondary (one step below: 225 or 60). Every surface painted with
// settings_accent() writes with these two — never with a hard-coded 20.
void  settings_accent_text(int *r, int *g, int *b);   // the accent as text over the art
int   settings_ink_focus(void);
int   settings_ink_focus2(void);
// Same, over a surface that is not the full accent (a dimmed chosen tab).
int   settings_ink_on(float r, float g, float b);
// "Automática", "4K", "1080p" or "720p" — the displayed label, so that whoever selects
// the video source shows exactly what the user chose.
const char *settings_quality(void);

// --- LAYOUT: home structure ----------------------------------------------
int   settings_rail_collapsed(void);     // collapseSidebar
int   settings_rail_modern(void);       // modernSidebar
int   settings_rail_modern_blur(void);  // modernSidebarBlur
int   settings_hero_on(void);        // heroSectionEnabled
int   settings_hero_full(void);         // modernHeroFullScreenBackdropEnabled
int   settings_hero_source(void);         // local origin of the hero art (ARTEHERO_*)
// 1 = highlight/detail with a different photo from the card's (rule in hero_art.h).
int   settings_hero_art_different(void);
int   settings_ps_bg_auto(void); // #90: profile selection background (ps_bg.c)
// Memory ceiling for images chosen in Ajustes, in MB; 0 = automatic.
int   settings_tex_mb(void);
int   settings_posters_landscape(void);  // modernLandscapePostersEnabled
int   settings_gradient_focus_classic(void); // classicFocusGradientEnabled
// #95: 1 = on reopening, rows start at the first tile (ignores home-pos.txt).
// x where the content starts. The top bar floats and does not change the inset.
float settings_content_x(void);
// Compatibility for old screens: the top navigation takes 0 px on the left.
float settings_rail_width_pinned(void);
// Usable area between each screen's own insets.
void  settings_area_content(float padLeft, float padDir, float *x, float *w);

// --- LAYOUT: rotulos e metadados --------------------------------------------
int   settings_labels_poster(void);     // posterLabelsEnabled
int   settings_name_addon(void);         // catalogAddonNameEnabled
int   settings_suffix_kind(void);        // catalogTypeSuffixEnabled
int   settings_hide_not_released(void);   // hideUnreleasedContent
void  settings_set_hide_not_released(int on);
int   settings_data_complete(void);      // showFullReleaseDate
// Where the "+" writes. 1 = also on the Trakt watchlist, 0 = only on this TV's
// local list. LOCAL: there is no equivalent field in the account profile, so the
// choice never goes up or down through the blob — but it MUST survive
// closing, and write_out() skips every key starting with "-"; that is why the key in
// ajustes.txt ("salvosDestino") does NOT carry the "-" of the account rows. (The first
// version of this comment said the opposite of the code.) The local list is written
// with BOTH values — see the V_SAVED note in settings.c and the opening of saved.h.
int   settings_saved_no_trakt(void);
void  settings_set_saved_no_trakt(int noTrakt);
// 1 = the "+" also publishes to Simkl's Plan to Watch (#110).
int   settings_saved_no_simkl(void);
// The SAVED INDICES of "Onde o + salva" (salvosDestino) and of the
// "Continuar assistindo" source (cwFonteLocal). They are a contract with the ajustes.txt of whoever
// already uses the app: a new value goes at the end, never in the middle. tests/simkl_cw.sh
// checks each one against the label in settings.c.
enum { AJ_SAVED_LOCAL = 0, AJ_SAVED_TRAKT = 1, AJ_SAVED_SIMKL = 2 };
enum { AJ_CWF_BOTH = 0, AJ_CWF_ACCOUNT = 1, AJ_CWF_TRAKT = 2, AJ_CWF_SIMKL = 3 };
// Automatic sending of the log (Sobre). 1 = on.
int   settings_send_auto(void);
// Strength of the title background's vignette, 0..1 (1 = the web's measure).
float settings_detail_veil(void);
int   settings_trailer_auto(void);      // muted trailer in the title page background
int   settings_trailer_hero(void);      // muted trailer on the home's highlight
int   settings_trailer_quality(void); // teto em linhas (1080/720/480); 0 = a maior
int   settings_trailer_source(void);     // TRF_* de trailer_source.h; 0 = automatico
float settings_trailer_zoom(void);      // ampliacao do trailer (1.0 = quadro inteiro)
void  settings_set_send_auto(int on);
// Highlight source (ARTEHERO_*) and "Spotlight with other art", saved
// immediately.
void  settings_set_highlight(int source2, int different);
// homeImdbRatingsVisibility: 0 SHOW_ALL, 1 HIDE_ALL
int   settings_ratings_home(void);
// discoverLocation: 0 in_search, 1 in_sidebar, 2 off
int   settings_local_discover(void);
int   settings_discover_in_search(void); // searchDiscoverEnabled (derivado)
int   settings_menu_discover(void);     // Explorar button in the top navigation

// --- LAYOUT: continue watching -----------------------------------------------
// 1 = ask for a 3840x2160 surface at window creation. The TV may ignore it,
// and most do — the `janela=... drawable=...` line of the log says what it
// answered. See the note in main.c.
int   settings_4k(void);
int   settings_cw_on(void);          // continueWatchingEnabled
int   settings_cw_ok_plays(void);         // OK no card: 1 = toca direto (cwOkLocal)
int   settings_cw_style(void);          // 0 card, 1 largo (wide), 2 poster
int   settings_cw_thumb_episode(void);  // useEpisodeThumbnailsInCw
// AJ_CWF_*: 0 = all (account first, Trakt and — when linked — Simkl
// filling in), 1 = only the Nuvio account, 2 = only Trakt, 3 = only Simkl. Local: the
// official app does not have this choice.
int   settings_cw_source(void);
int   settings_cw_blur_next(void);// blurContinueWatchingNextUp
int   settings_cw_of_episode_more_high(void); // nextUpFromFurthestEpisode
int   settings_cw_show_not_shown(void);  // showUnairedNextUp
// continueWatchingSortMode: 0 default, 1 streaming_style, 2 split_upcoming
int   settings_cw_order(void);

// --- LAYOUT: pagina de detalhe (efeito vive em detail.c) ---------------------
int   settings_blur_not_watched(void); // blurUnwatchedEpisodes
int   settings_button_trailer(void);           // detailPageTrailerButtonEnabled
int   settings_meta_external(void);            // preferExternalMetaAddonDetail

// --- LAYOUT: foco no poster --------------------------------------------------
int   settings_expand_poster(void);         // focusedPosterBackdropExpandEnabled
float settings_expand_poster_delay(void);  // em segundos
// 1.6: trailer muted inside the expanded poster (needs Expandir pôster ao focar).
int   settings_trailer_poster(void);
// RED on the Home (Roro, 09/12): turns poster trailers on/off without Settings.
void  settings_set_trailer_poster(int on);
int   settings_availability(void);  // availability badge on Home cards
int   settings_next_auto(void);     // next episode starts by itself at the end
int   settings_navigation_horizontal_fast(void); // fastHorizontalNavigationEnabled
// 1 = draw the coloured ring on the focused poster on the Home. Off, focus
// is still told by the poster's SIZE and by the animation; all that goes is the border.
// LOCAL option: the official app has no equivalent, so it neither comes nor goes in the
// account blob (see the salvosDestino note in CHAVE[]).
int   settings_border_focus(void);

// --- LAYOUT: card depth ---------------------------------------
int   settings_depth(void);            // cardDepthEnabled
float settings_depth_border(void);      // 0..1 (cardDepthEdgeStrength/100)
float settings_depth_glow(void);     // 0..1 (cardDepthSheenStrength/100)
float settings_depth_coverage(void);  // 0..1 (cardDepthEdgeCoverage/100)
int   settings_depth_posters(void);
int   settings_depth_cw(void);
int   settings_depth_episodes(void);
int   settings_depth_cast(void);
int   settings_depth_trailers(void);

// --- LAYOUT: item size -------------------------------------------------------
// WARNING, it is the trap that already cost a wrong measurement: in the MODERN layout
// `posterCardWidthDp` does NOT change the poster size. `buildModernHomeSizingStyle`
// generates --home-poster-width: 218px for 120dp, but the modern layout's stylesheet
// redefines the variable as 212px in .home-screen-shell.home-layout-modern
// (components.css:6462) and that is the one that wins — CHECKED in the running app: changing the
// inline variable from 218 to 300 did not move the card by one pixel. What comes out of the
// preference is only the RADIUS.
int   settings_width_poster_dp(void);
int   settings_radius_poster_dp(void);
// IMAGE QUALITY: 0 low, 1 default, 2 high.
//
// Applies to art that COMES IN from now on — what is already decoded
// stays as it is until evicted. The consumers are tex_cache (the decoding
// ceiling of each request) and artehero (which version of the url to ask for).
int   settings_quality_image(void);
float settings_radius_poster_px(void);   // raio em px (dp x 2)

// --- INTEGRACOES --------------------------------------------------------------
// snake_case keys identical to those of tmdb_settings / mdblist_settings in the
// account blob (the web's profileSettingsSyncService.js) — settings_apply_blob
// applies them on its own. Each accessor already combines the master: with the integration
// off, ALL the ajustes_tmdb_* / settings_mdblist_source() return 0.
int         settings_tmdb_on(void);          // tmdb_enabled
const char *settings_tmdb_lang(void);          // "pt-BR", "en-US"… (TMDB)
int         settings_tmdb_art(void);            // tmdb_use_artwork
int         settings_tmdb_basic(void);          // tmdb_use_basic_info
int         settings_tmdb_sheet(void);           // tmdb_use_details
int         settings_tmdb_dates(void);           // tmdb_use_release_dates
int         settings_tmdb_cast(void);          // tmdb_use_credits
int         settings_tmdb_prod(void);            // tmdb_use_productions
int         settings_tmdb_networks(void);           // tmdb_use_networks
int         settings_tmdb_eps(void);             // tmdb_use_episodes
int         settings_tmdb_trailers(void);        // tmdb_use_trailers
int         settings_tmdb_more(void);            // tmdb_use_more_like_this
int         settings_tmdb_col(void);             // tmdb_use_collections
int         settings_tmdb_cw(void);              // tmdb_enrich_continue_watching

int         settings_mdblist_on(void);       // mdblist_enabled
// `fonte` is an ExSource from extras.h (trakt, imdb, tmdb, tomatoes, audience,
// metacritic, letterboxd). 0 = hide that source's rating on the row.
int         settings_mdblist_source(int source2);   // mdblist_show_*
// 1 = the title page's episode-rating grid and Quality arc use IMDb (default).
int         settings_ratings_chart_imdb(void);
// 1 = the expanded Home card shows the row-movement chip (off by default).
int         settings_trend_row(void);
// 1 = the Home spotlight advances by itself (default); 0 = arrows only.
int         settings_hero_rotation(void);

// --- SETTINGS THAT COME FROM THE ACCOUNT -------------------------------------
// Applies the blob from `sync_pull_profile_settings_blob` (the `settings_json` object,
// as raw JSON text) over the local values. Returns how many options changed.
//
// WHY THIS EXISTS: the ~40 keys of this file (`heroSectionEnabled`,
// `continueWatchingCardStyle`, `cardDepthEnabled`, `posterCardWidthDp`...) are
// the SAME as the web app's, and the defaults here were transcribed by hand from the profile of
// whoever put the package together. Without applying the blob, whoever installs gets someone
// else's layout and not their own — the same defect that art/addons.txt had.
//
// A key absent from the blob does NOT touch the option, and a text value that this app does not
// recognise does not either: swapping for a default would be inventing a choice the
// user never made.
int settings_apply_blob(const char *json);

// THE RETURN PATH (#85): returns in *saida a copy of the blob `base` (the same
// `settings_json` object that settings_apply_blob reads) with THIS TV's values
// written over it. Returns how many keys were rewritten; 0 when there was
// nothing to change, and in that case *saida stays NULL. The caller frees with free().
//
// WHAT IT DOES NOT DO, and this is the point: it does not INVENT a key. Only what already exists in the blob
// is rewritten, and only the value. Rebuilding the object here would send back a blob
// with only the keys this app knows — and the server keeps whatever comes,
// so the TV would erase from the account everything that only the web app uses.
//
// The DEVICE settings do not go up (4K surface, image memory ceiling,
// art quality, interface language, reduced animations, log
// sending, row limit/order, focus reset, focus border, manual
// source, saved-items destination): they describe this TV, not the person's taste, and
// the account is only one for the living-room TV and the bedroom one. See onlyOfThisDevice.
int settings_merge_blob(const char *base, char **out2);

// 1.6 look: the art the home hero last showed, blurred, as the full-screen
// background of Settings and Search. Draw it first; one full-screen layer.
void settings_bg_blurred(void);

#endif
