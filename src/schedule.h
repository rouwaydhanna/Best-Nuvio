// AGENDA: when the next episode of the series the owner follows comes out, and
// the reminder for the day it comes out.
//
// ---------------------------------------------------------------------------
// WHERE THE DATE COMES FROM, and why it costs no new request on the detail page
//
// The /tv/<id> body from TMDB — the SAME one that extras.c already downloads to
// build networks, "more like this" and the season list — always brings three
// fields that the old parse read and threw away:
//
//   "status": "Returning Series" | "Ended" | "Canceled" | "In Production" | ...
//   "next_episode_to_air": { season_number, episode_number, name, air_date }
//   "last_episode_to_air": { ... }
//
// That is: on the title screen the agenda is FREE, by the same argument that
// extras.h already records for the movie's fact sheet ("Nenhum pedido de rede
// novo" — No new network request). The only adjustment was to take the series
// out of the toggles guard: see the note in extras.c.
//
// WHY TMDB AND NOT TRAKT. Trakt has /shows/<id>/next_episode, and the app
// already talks to it by IMDb id with no translation. It loses on three
// measured points:
//   1. It is ONE MORE request — the TMDB body is already in hand.
//   2. Without `?extended=full` it does not return the date; with it, it is two
//      requests (one for the episode, another for the series `status`).
//   3. Trakt's `first_aired` is a UTC instant; the premiere date of an episode
//      is a calendar DATE. Converting UTC->local with the device's time zone
//      (which on a TV is not always right) shifts the premiere by one day.
// Trakt's `status` is still read by extras.c when it exists, and this module
// accepts both spellings (Trakt writes in lowercase).
//
// ---------------------------------------------------------------------------
// THE REMINDER ON A TV WITHOUT PUSH
//
// There is no notification. Neither webOS nor Tizen delivers anything to a
// closed app, and this app has no background service. Saying "we will notify
// you" would be a lie.
//
// EVERYTHING FOLLOWED IS REMINDED ABOUT, WITHOUT ASKING (Roro, 2026-12-31: "by
// default everything Ive saved should have a reminder to it"). A movie's is its
// digital release (arrival.h). A show's is an episode that is NEXT FOR THE PERSON:
//   - the first episode of a season, when the season before it was watched to its end
//     (or when it is the very first of the show);
//   - any other episode, when the one right before it was watched;
//   - a show one has given up on (dropped.h) is not followed;
//   - somebody behind is told nothing: "if I havent watched the first episode and the
//     next comes out then no reminder".
// Episodes that come out on one day are one reminder (AgDrop). The rule is dropState()
// in schedule.c, and show_news() in tools/phone_alerts.py for the phone: change them
// together.
//
// lembretes-p<N>.txt, per profile, keeps only what differs from that:
//   - a show whose reminder was turned OFF;
//   - a show nobody follows, for which one was asked. The first thing that comes out
//     after asking is told whatever was watched; from then on the rule above.
// Whoever opens the app sees the notice (notices.c); on the older looks one that was
// asked for has a card too (schedule_due, schedule_notice.c).
//
// ---------------------------------------------------------------------------
// WHAT LIST IS "THE SERIES I FOLLOW"
//
// Two sources, joined:
//   1. CatItem.inList — the SINGLE mark that the three "want to watch"
//      surfaces already fall into (local saved.h, Trakt watchlist, account
//      library). See the note in saved.h: there is ONE read destination, on purpose.
//   2. progress.h — series with a stored position in the ACTIVE PROFILE.
//      Someone in the middle of season 3 follows the series even without ever
//      having pressed "+".
//   3. Movies on the watchlist (or with a reminder) that have a release still
//      to come: theatrical or streaming (see AgLanc).
// ENDED and CANCELED series stay followed (looked up now and then, in case of
// a revival) but are not on the Schedule; neither is a "returning" series with
// no new episode in two years. See schedule_build.
#ifndef NV_SCHEDULE_H
#define NV_SCHEDULE_H

#include <stddef.h>

#define AG_MAX 200

// Status of the series. The order matters for the screen's grouping.
typedef enum {
  AG_UNKNOWN = 0,
  AG_RETURNING,      // "Returning Series" / "returning series"
  AG_PRODUCTION,      // "In Production", "Planned", "Pilot"
  AG_FINISHED,     // "Ended"
  AG_CANCELLED      // "Canceled" / "Cancelled"
} AgStatus;

typedef struct {
  char imdb[24];
  char title_text[160];
  char poster[512];
  int  status;          // AgStatus
  int  season, episode2;
  char nameEp[120];
  char dataNext[12];      // ISO "2026-09-18"; "" = no date
  char dataUlt[12];       // ISO date of the last episode that aired
  int  reminder;          // 1 = what comes out is told (the default for what is followed)
  int  asked;             // 1 = the owner asked for that reminder: it stays on the Schedule
  // --- WHAT CAME IN THE SAME BODY AND WAS THROWN AWAY -----------------------
  //
  // The five fields below come out of the SAME /tv/<id> that this module already
  // downloads to read `status` and `next_episode_to_air`. Zero new requests —
  // the same math the note at the top of this file already does for the date.
  // They were read because the Agenda screen needed more than "title + day"
  // and the alternative was to make things up (news, quotes) or pay for a new
  // lookup.
  //
  // Empty/zero = TMDB does not have the field for this series, and whoever
  // draws OMITS the line. Never a fallback value: see PRODUCT.md.
  char synopsis[400];      // overview of the next episode; of the LAST one when there is no next
  char kindEp[24];        // episode_type cru: "premiere", "finale", "mid_season", "standard"
  char net[64];          // networks[0].name — "Apple TV+", "HBO"
  int  duration;           // minutes of the episode; 0 = none
  int  seasons;        // number_of_seasons
  // First genre (TMDB genres[0].name or Cinemeta genres[0]). The screen only
  // uses it when the catalog does not have the item: with a catalog, its genre wins.
  char genre_name[48];
  // UTC seconds when the next episode airs (Trakt's first_aired), for the Home's
  // Schedule row. 0 = only the day is known. Only filled while it belongs to
  // the same S/E as temporada/episodio.
  long long premiere;
  // A MOVIE on the Schedule (Roro, 12/08/2026: "only shows, not movies"). A
  // followed movie (watchlist or reminder) enters with its next RELEASE:
  // dataNext = the day, `lanc` = which release (AgLanc). temporada/episodio
  // stay 0 and `situacao` is AG_PRODUCTION only for a movie still being made
  // with no date at all.
  int movie;
  int lanc;
  char digital[12];       // a movie's digital release day, passed or not; "" = none known
  // 1 = some source answered for this title (a record exists). The filter that
  // hides "no date, and never will be" needs it: a title nobody has looked up
  // yet is "looking up", not "never".
  int known;
  // 1 = a source proves the owner started the show (Continue watching, local
  // progress, Trakt history). Without Trakt it decides "caught up".
  int started;
  int follow;             // saved or started, and not only on the list for its reminder
  // THE LAST DAY AN EPISODE CAME OUT (dataUlt), for the reminders. 0 = not known.
  int lastT, lastE;       // its last episode
  int firstE;             // its first one: a whole season can come out on one day
  int opens;              // 1 = that one is the first of its season
  int before;             // the last episode number of the season before it
  long long lastAt;       // UTC seconds, when TMDB called it out before its hour; else 0
} AgItem;

// Which release of a movie dataNext is.
typedef enum {
  AG_LANC_NONE = 0,
  AG_LANC_CINEMA,      // theatrical release (TMDB types 2/3, Trakt "theatrical")
  AG_LANC_DIGITAL,     // digital / streaming release (TMDB type 4)
  AG_LANC_EM_POSTER    // in theaters now, no digital date yet (dataNext empty)
} AgLanc;

// Reads the active profile's cache and reminders. Call after data_start.
// Repeating with the same profile costs nothing; with another profile, it reloads.
void schedule_start(void);
void schedule_reload(void);   // the files were put back from a copy (backup.h)

// Classifies the raw `status` from TMDB OR from Trakt. Recognizes both
// spellings because extras.c overwrites the TMDB status with Trakt's when there is a token.
AgStatus schedule_status_of(const char *raw);

// Stores what the parse read. Safe across threads. `titulo`/`poster` may come
// empty: what was already stored is not erased by an empty field.
void schedule_register(const char *imdb, const char *title_text, const char *poster,
                      const char *statusRaw, int season, int episode2,
                      const char *nameEp, const char *dataNext,
                      const char *dataUlt);

// The rest of the /tv/<id> body, stored in the SAME record. Separate from
// schedule_register on purpose: extras.c only calls the first (the title page
// already has this data in other sections) and this module's thread calls
// both. An empty or zero field does not erase what was already there.
void schedule_register_extra(const char *imdb, const char *synopsis,
                            const char *kindEp, const char *net,
                            const char *genre_name, int duration, int seasons);

// Stored record, or NULL. The pointer is valid until the next write — copy
// it if it will cross a frame.
const AgItem *schedule_log(const char *imdb);

// ONE LINE for the title page, already translated and ready to draw.
// Returns 0 and writes "" when there is nothing honest to say (series with no
// record, or a record with no date and no known status) — the line then
// DISAPPEARS, instead of showing a fallback value. See PRODUCT.md.
int schedule_phrase(const char *imdb, char *dst, size_t size);

// 1 when there is a FUTURE (or today's) date to remind about. It is the
// condition for the "Lembrar-me" (Remind me) button: an ended series or one with no date gets no button.
int schedule_can_remember(const char *imdb);

// THE SAME QUESTION FOR A MOVIE (Roro, 2026-12-25: "in the title page there is no way
// for me to set a reminder for when the movie has a digital release"). 1 while it is
// not out digitally; `day` (may be NULL) gets the day, "" when nobody knows it yet.
//
// A movie's reminder has no record here: it IS being saved. Saved movies are what the
// phone alerts (tools/phone_alerts.py) and the bell (arrival.h) follow, so a second
// mark could only disagree with them.
int schedule_digital_to_come(const char *imdb, char day[12]);
// Asks about one movie nobody follows, for its title page: once, when there is no
// record or an old one, and only when it is recent enough to matter (`year`, 0 =
// unknown). MAIN THREAD; the answer lands in the record.
void schedule_look_up_movie(const char *imdb, const char *title_text, long tmdb, int year);

// 1 = on, which is what everything followed is until it is turned off.
int schedule_reminder(const char *imdb);
// Turns on/off and STORES. Returns the new state. Ignores whoever cannot be reminded.
int schedule_toggle_reminder(const char *imdb);
// The Schedule was opened: a title whose reminder is taken off from here on stays on the list,
// also one that was there only because of it. Off by mistake is one OK away from on.
void schedule_keep(int on);

// --- calendar ---------------------------------------------------------------
// Rebuilds the list of followed series from the catalog, the progress and the
// cache. Returns how many. MAIN THREAD.
int schedule_build(void);
int schedule_n(void);
const AgItem *schedule_list(int i);
// Goes up on every schedule_build. The Home's Schedule row rebuilds when it moves.
unsigned schedule_list_revision(void);

// --- dates ------------------------------------------------------------------
// "today" in ISO ("2026-09-16"). Replaceable for testing; passing NULL or ""
// returns the system clock.
void schedule_set_today(const char *iso);
const char *schedule_today(void);

#define AG_NO_DATA (-100000)
// Days from today to `iso`. 0 = today, 1 = tomorrow, negative = already passed.
// AG_NO_DATA when the input is not an ISO date.
int schedule_days(const char *iso);

// "hoje", "amanhã", "em 6 dias", "18 de setembro de 2026" — the short form when
// it is near, the full date (desc_data_long, the same as the rest of the
// app) when it is far. Empty for invalid input.
void schedule_when(const char *iso, char *dst, size_t size);

// --- the calendar pieces ----------------------------------------------------
// The Agenda screen draws a TIMELINE: day as a numeral, month as a section
// header and day of the week as support. None of these three pieces comes out
// of schedule_when (which returns the whole phrase), and formatting a date in
// two places is how this repository has already lost an afternoon: see the
// note about desc_data_long right above. So the pieces come from here.
int schedule_day(const char *iso);      // 1..31; 0 = entrada invalida
int schedule_month(const char *iso);      // 1..12; 0 = invalida
int schedule_year(const char *iso);      // 2026; 0 = invalida
// 0 = Sunday ... 6 = Saturday. -1 when the input is not a date.
int schedule_week(const char *iso);
// Month name and abbreviation of the day of the week, already as a translation
// KEY — whoever draws passes it straight to txt_line, which translates (see
// lang.h). The month names are the SAME as desc_data_long, on purpose: two
// month tables diverge on the first translation review.
const char *schedule_month_name(int month);
const char *schedule_week_name(int day);

// How much is LEFT, always in short form, for any distance: "hoje",
// "amanhã", "em 6 dias", "em 7 semanas", "em 5 meses". Different from
// schedule_when, which from one week on returns the full date — on the
// timeline the date is already drawn in the numeral beside it, and repeating
// it in full is ink that this redesign was spending without saying anything new.
void schedule_missing(const char *iso, char *dst, size_t size);

// The episode's MILESTONE: "Estreia da temporada" (Season premiere), "Final da
// temporada" (Season finale), "Final da meia temporada" (Mid-season finale).
// It comes from TMDB's `episode_type`, which is a field of the same body and
// says exactly this — it is not inferred from the episode number, which would
// be wrong for every series with irregular season sizes.
// Returns 0 and writes "" when the type is "standard" or unknown: an ordinary
// episode has no milestone, and writing "episodio" (episode) there would be noise.
int schedule_milestone(const AgItem *it, char *dst, size_t size);

// The Agenda screen's SUPPORT LINE: network, duration and number of seasons, in
// that order, separated by "·", skipping what does not exist. "" when none of
// the three exists — and then the line disappears, instead of showing empty separators.
void schedule_support(const AgItem *it, char *dst, size_t size);

// --- due reminders ----------------------------------------------------------
// The reminders somebody ASKED for whose episode came out and that were not given yet
// (a movie's day is arrival.c's). Fills `out2` with pointers into the followed list. Call
// schedule_build first.
int schedule_due(const AgItem **out2, int max);
// Marks as given and STORES: what came out that day is not told twice.
void schedule_mark_notified(const char *imdb);

// WHAT CAME OUT of the shows with a reminder in the last `days` days, one entry per show
// (its latest day), and whether it is next for the person. A show about which that isn't
// known yet (Trakt still answering) is left out. Call schedule_build first; telling each
// one once is the caller's part.
typedef enum {
  AG_DROP_BEHIND = 0,     // something before it wasn't watched: not a word
  AG_DROP_DUE,            // up to date until it came out: this is the reminder
  AG_DROP_SEEN            // already watched
} AgDropState;
typedef struct {
  const AgItem *it;
  const char *when;       // ISO day, inside the item
  int season, first, last;   // which episodes; 0 = the source gave no numbers
  int opens;              // 1 = `first` is the first of its season
  int state;              // AgDropState
  int told;               // said already, by the card or by a version before 2.23.0
} AgDrop;
#define AG_DROP_DAYS 14   // as long as a movie's release is news (CH_WINDOW_DAYS)
int schedule_drops(AgDrop *out2, int max, int days);
// The same for today and yesterday, of every show on the Schedule, its reminder on or off:
// the pictures of what is coming keep an episode until its day is over (coming_up.h).
int schedule_out_now(AgDrop *out2, int max);

// Season/episode of the last aired episode, stored with the record (the three
// sources all give it). Called by the background update; 0/0 is ignored.
void schedule_register_ult(const char *imdb, int season, int episode2);
// The episode of `imdb` that aired in the last `dias` days (today included),
// or 0. Reads the cache only, so it is cheap and needs no schedule_build. For
// the Home's "New episode" tag (new_episode.c).
int schedule_ep_recent(const char *imdb, int days, int *season, int *episode2);

// --- update of the followed series -----------------------------------------
// Starts a thread that fetches the followed series whose record is missing or
// old (> 12 h). THIS IS A NEW NETWORK REQUEST, and it is the module's only one:
// without it the calendar only knows the series the owner opened.
//
// THREE SOURCES, in this order, and each following one only fills in what the
// previous left empty (see the note in schedule.c, "AS TRES FONTES"):
//   1. TMDB /tv/<id>             — only with the key (TMDB setting on);
//   2. Trakt next/last_episode   — only with Trakt linked (trakt_active);
//   3. Cinemeta /meta/series     — always: no key, and it is what is left for
//                                  whoever arrives from the web app with TMDB off.
// Before this revision it was TMDB only, and without a key the function returned immediately.
void schedule_update_consecutive(void);
int  schedule_updating(void);
// How many series of the built list still have no record or a stale one
// (what schedule_update_consecutive would fetch). MAIN THREAD.
int  schedule_pending(void);
// Goes up by 1 on every thread that FINISHES. The screen stores the number it
// saw and rebuilds when it changes — a counter and not an edge of
// schedule_updating(), because a thread that ends before the first frame
// (everything in the network cache, or everything failed fast) would leave no
// edge to see.
int  schedule_version(void);

// FOR TESTING ONLY: swaps the thread's GET. Same shape as net_download_st (body +
// HTTP code in *status). NULL goes back to the real network. It exists because
// tests/schedule_shot.c compiles all of src/schedule.c and opens the screen, which
// fires the thread — without this the capture would go out to the internet.
typedef char *(*AgDownload)(const char *url, int seconds,
                          const char *const *cab, int *status);
void schedule_net_test(AgDownload f);

// Erases the cache and reminders of all profiles. For logout.
void schedule_forget(void);

#endif
