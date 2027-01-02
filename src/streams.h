// Playback source choice.
//
// Two things live here: the RULE of which stream to play when nobody chooses,
// and the SHEET that lists the sources when the user wants to choose by hand.
//
// The rule comes from the owner, and the order matters: MP4 in 4K with Dolby
// Vision first; if none, the first in the list. "Automatic" must never stall
// for lack of the preferred one — an app that opens the source list every time
// the best format is missing hands the user a job that belongs to the machine.
//
// Real list from the addons. An empty response stays empty, with no example
// sources.
#ifndef NV_STREAMS_H
#define NV_STREAMS_H
#include <SDL2/SDL.h>
#include <stdint.h>
#include "catalog.h"
#include "gfx.h"

// A lista cresce conforme a resposta dos addons; a UI virtualiza as linhas.

// What the names of a source say about its picture and its sound, read once when it
// arrives (source_facts() in source_rank.c). All zero = nothing known.
#define SOURCE_FACTS_LANGS 8
typedef struct {
  unsigned char from, codec, sound;   // where it was copied from, see source_rank.c
  unsigned char again;                // compressed again by somebody: 2 = yes, 1 = maybe
  unsigned char hdr, upscaled, channels;
  unsigned char truehd, unplayable, cam, burned;   // truehd: names the one sound this TV has no decoder for
  unsigned char many, dub, subbed;
  unsigned char nLangs;
  char langs[SOURCE_FACTS_LANGS][4];
} SourceFacts;

typedef struct {
  char label2[192];     // Short source name
  char provider[96];
  char addonName[96];  // Installed addon's name, kept even if the source declares provider
  char title_text[256];    // source's title; may differ from name and description
  // 1024 and not 512. MEASURED: AIOStreams playback links are 525 to 547
  // characters (two signed segments), and with 512 ALL were silently cut. The
  // server then answered with a 120s notice MP4 that PLAYS NORMALLY — the app
  // seemed to work and showed the error card. There's no error to detect on
  // that path, only the field size.
  char url[4096];
  int  height_px;          // 2160, 1080, 720...
  int  dolbyVision;
  int  dolbyAtmos;
  uint64_t badges;     // classified once, never regex in the drawing
  int  mp4;             // 1 = progressive MP4; 0 = HLS or other
  long sizeMB;       // 0 when unknown
  char description[2048];
  char file[512];
  char videoHash[64];
  uint64_t videoSize; // exact bytes supplied by the addon, for subtitle lookup
  // WHAT THE ADDON DECLARES AS "the same source" across episodes:
  // behaviorHints.bingeGroup, the Stremio convention. Whoever sends the field
  // solves the matching across episodes WITHOUT any heuristic — it's the addon
  // itself saying "this stream is the same as that one". Empty is normal: many
  // addons don't send it, and source_pref.c falls back to the audio signature
  // when it's missing.
  //
  // 128 is slack over what the convention produces ("torrentio|1080p",
  // "mediafusion|<service>|<quality>"): they're grouping labels, not free text.
  // Cut equally on both sides still matches, for the same reason as
  // SOURCE_PREF_TRACK.
  char bingeGroup[128];
  // Stream WITHOUT url, only with the torrent hash (Torrentio/Comet without
  // debrid in the URL). Only enters the list when debrid_active(); the url is
  // filled in during verification, by debrid_resolve.
  char infoHash[48];
  int  fileIdx;         // -1 when the addon didn't say
  // HEADERS THE ADDON REQUIRES, from behaviorHints.proxyHeaders.request, one
  // "Name: value" line per header (the same format net.h accepts).
  //
  // It isn't decoration: measured on 17/09 against the report's addon, the CDN
  // answers 403 without Referer/Origin/User-Agent and 200 with them. Until now
  // the parser went into behaviorHints only to get the bingeGroup and threw the
  // rest away, so EVERY addon depending on Referer was broken on both targets.
  //
  // JS providers can send Referer, User-Agent and several extra headers. A real
  // provider went past 490 bytes; keeps the whole line without silently cutting
  // the User-Agent at the end.
  char headers[1024];
  // THE ADDON SAYS THE SOURCE ISN'T CACHED ON DEBRID (TorBox's "P2P"):
  // AIOStreams' "⏳", Torrentio's "[TB download]"/"[RD download]", "⬇" or
  // "uncached" in the name/description. Opening the link tells the service to
  // DOWNLOAD, and what plays before it finishes is a ~8 s notice clip (logs
  // 1136, 2191,
  // 2501). It serves two things: automatic puts these at the end of the queue
  // (source_rank.h), and manual choice warns on screen that the service
  // is downloading. Excludes nothing: picked by hand, it plays as in 1.3.5.
  int  outsideCache;
  // SEEDERS the addon wrote in its text ("👤 152", "Seeders: 9"): see
  // source_seeders in source_badges.c. hasSeeders = 0 when the text names none,
  // so a zeroed Stream (memset) is "unknown" and never "0 seeders".
  int  seeders;
  int  hasSeeders;
  // WHAT IT PLAYED LAST TIME, a while ago, instead of the video: NOTICE_* of source_notice.h.
  int  trouble;
  // The sound, looked at in the file itself: 0 = not looked at, SOURCE_HEARD, SOURCE_MUTE.
  int  mute;
  SourceFacts facts;
} Stream;
enum { SOURCE_HEARD = 1, SOURCE_MUTE = 2 };

// Parser without network: the caller frees *saida. Returns -1 if allocation
// fails.
int stream_extract(const char *json, const char *provider, Stream **out2);
void stream_set_current(int idx_);
int stream_current(void);
void stream_sheet_context(const char *text);
void stream_sheet_force(int idx_);
// Identity of the sources route: copies the needed fields of the open title.
void stream_sheet_identity(const CatItem *item);
int stream_sheet_reload(void);

// Replaces the current title's list. Call when the addons answer.
void stream_set_list(const Stream *list, int n);
// The same for what the add-ons answered about a movie or episode: goes through
// "Hide bad sources" (source_filter.h) first. Returns how many are listed.
// `complete` = 0 while plugins are still answering: fewer than SOURCE_MIN_GOOD
// is then "not yet", and nothing is listed.
int  stream_set_found(const Stream *list, int n, int complete);
// Why the list is empty although the add-ons had sources: "Hide bad sources"
// took them all out. 0 when that is not the reason.
int  stream_reason_hidden(char *dst, unsigned size);

// Source i played an add-on's notice (NOTICE_*, source_notice.h) instead of the video: it
// goes behind the others now and in the next searches. NOTICE_NONE = it has just played.
void stream_mark_trouble(int i, int kind);
// The sound of source i, seen in its file or while it played: SOURCE_HEARD, SOURCE_MUTE.
void stream_mark_mute(int i, int mute);
// ASKS WHERE THE LINK OF A SOURCE PICKED BY HAND LEADS, once and by itself, before the player
// gets it; `url` is that link, and comes back as the one to play. BLOCKS, up to half a minute.
// NOTICE_NONE = play it (also when nobody answers: the TV may know better), anything else =
// it leads to that notice, and asking again didn't help. `*waiting` = 1 while it asks again.
int  stream_ask_chosen(int i, unsigned gen, char *url, unsigned size, volatile int *stop, volatile int *waiting);
// When none of the list worked: what the best one that was tried played instead.
int  stream_last_notice(void);
// How long the open list's title runs, in minutes. 0 = not known.
int  stream_minutes(void);

// WHOSE LIST IS IN MEMORY — issue #101.
//
// Up to 1.3.12 the list here was global AND ANONYMOUS: a vector of sources with
// no record of the episode it was requested for. Whoever used it (automatic
// choice in app.c and the sources sheet) could only trust that whoever changed
// episode also asked to redo the search. ONE path not asking was enough for E6
// to play E5's source — without any error in the log, because there is no
// error: the list was there, valid, for the wrong episode.
//
// The target is the same id that goes to the addons
// ("tt1234567:season:episode", or the channel id). stream_set_target stamps the
// NEXT request; the list that arrives inherits the stamp, because whoever
// publishes (addons.c) doesn't know the target the app is on — it knows its
// own, which may already be obsolete.
//
// stream_list_of_target also returns 0 when the list is empty or without a
// stamp: in doubt the answer is "it's not yours", and the cost of erring on
// this side is one more search.
void stream_set_target(const char *id);
int  stream_list_of_target(const char *id);
// The source Play would start for the title whose base id is `idBase` ("tt123"
// also matches the list of "tt123:1:2"), or -1 while there is no finished list
// for the target last asked. No network: nothing here is checked.
int  stream_would_play(const char *idBase);
// 1 = that title's finished list has nothing in it.
int  stream_none_for(const char *idBase);
// Discards the list because it's for another target. `porque` only goes to the
// log.
void stream_invalidate(const char *because);
int  stream_n(void);
const Stream *stream_item(int i);

// Index of the stream automatic mode chooses, or -1 if the list is empty.
int  stream_auto(void);
// Excludes a candidate already handed to the player that stalled in the
// pipeline. The exclusion only applies to the current list; a new response
// clears the memory.
int  stream_auto_delete(int idx_);
void stream_auto_restore(int idx_);
int  stream_auto_speaks(int but);
int  stream_auto_fine(void);
void stream_about_current(char *dst, size_t size);
// Takes a source out of the list: it was found to be a fake.
void stream_remove(int i);

// THIS TITLE'S REMEMBERED SOURCE, when it exists in this list. Who decides
// which one it is (provider + audio track) is source_pref.c; here it's an index
// stream_first_good puts AT THE FRONT of the verification queue, and that the
// sheet marks on screen. -1 turns it off.
//
// Doesn't replace stream_auto(): the preferred one is a CANDIDATE, verified
// like the others. Gone from the list, or the link doesn't resolve, and the
// score takes over without anyone needing to choose anything.
//
// The new list resets this (stream_set_list): yesterday's list index points to
// another source today.
void stream_prefer(int idx_);
int  stream_preferred(void);

// How many ms ago the list arrived. Debrid services' playback links are SIGNED
// AND EXPIRE: using a link from minutes ago makes the server redirect to a
// notice video ("This playback link couldn't be verified", 120s, 720p) that
// PLAYS NORMALLY — that is, failure looking like success. Renewing before
// playing is what avoids that.
Uint32 stream_age_ms(void);

// Walks the sources in the rule's order and returns the first whose link
// resolves to REAL content, testing up to `tentativas`. -1 if none works.
// BLOCKS — call from its own thread.
//
// IN SERIES, ONE URL AT A TIME, and stops at the first that works (issue #130):
// each checked debrid candidate becomes a file on the person's account. With
// "Automatic source" on "First in list" `tentativas` becomes 1 — only the
// source that will play is checked. Those that fail leave this list's queue
// (stream_auto_delete) and aren't checked again.
int  stream_first_good(int attempts);
// 1 = whoever asked left: the check above ends within a second, without marking any
// source as failed. 0 before the next one starts.
void stream_check_stop(int yes);

// 1 when the source's text says "uncached" (see Stream.outsideCache). Public
// for the parser and the test; the list already comes with the field filled.
int  stream_text_outside_of_cache(const char *text);

// THE AUTOMATIC SOURCE'S SCORE ("Best source" mode, source_rank.h) and the "Maximum
// quality" ceiling, for whoever needs to sort a list that ISN'T the
// open title's: the diagnostics speed test first measures the source automatic
// would choose, with the same rule, without copying it.
long stream_points(const Stream *s);
// The most the speed test found this connection carries. Kept on the disk: a source that
// needs more is not the best one.
void stream_set_speed(int kbps);
int  stream_speed(void);               // 0 = never measured
// What films have shown since: one of this weight kept stopping to load, or played for ten
// minutes without a stop (stall_watch.h). Kept as well.
void stream_weight_stopped(int kbps);
void stream_weight_played(int kbps);
int  stream_fits_no_ceiling(const Stream *s);

// A TORRENT WITHOUT URL PICKED BY HAND IN THE SHEET. Manual choice called
// player_set_source(s->url) with an EMPTY url — and player_set_source returns
// silently with an empty url: the player stayed "loading" forever. Only
// automatic went through debrid_resolve (logs 1739, 2325: "source
// chosen: Torrentio 1080p" and no "[video] URL" line after).
//
// BLOCKS (debrid network) — call from its own thread. Resolves with
// debrid_resolve_chosen, which MAY tell the service to download an uncached
// torrent, because the person chose it. `geracao` is stream_list_gen()'s at the
// moment of choice: a list swapped midway returns
// -1 without saving anything.
// 1  -> `url` ready (and saved in the line, for next time) 2  ->
// DEBRID_DOWNLOADING: `servico` and `pct` say who's downloading and how much is
// left 0  -> didn't work; -1 -> list swapped
unsigned stream_list_gen(void);
// The same, and it also rises when only what is said about the sources changed.
unsigned stream_shown_gen(void);
int  stream_resolve_chosen(int i, unsigned gen, char *url, unsigned nu,
                               char *service, unsigned ns, int *pct);

// LIVE CHANNEL: the first source in the list whose PLAYLIST has a segment, with
// the candidates checked in parallel. It exists because movie verification
// (stream_first_good) costs a 10 s net_url_final per candidate, and because
// handing over the first without checking cost 12 s of watchdog PER DEAD SOURCE
// — measured at almost two minutes on a channel with six dead. See the long
// note in the definition. Returns -1 when none answered with a segment.
int  stream_channel_first_live(int attempts);

// Class of the source stream_channel_first_live just chose:
// 1 = LIVE (playlist with segment), 3 = MUTE (didn't answer in time), 0 = none.
// Lets the caller give a shorter deadline to whoever already proved bad.
int  stream_channel_class_chosen(void);

// The next source to try after `atual`, in the queue the probe built (live,
// uncertain, mute, dead; ceiling before above it). -1 = done. Without a valid
// queue for the current list, the addon's order (atual + 1).
int  stream_channel_next(int current);
// 1 when source `idx` deserves the full opening deadline: live, uncertain, or a
// probe that found no live one (reported nothing). 0 = mute/dead in a list
// where others answered, short deadline.
int  stream_channel_deadline_long(int idx);

// --- sources sheet (the list that rises over the player/detail) ---
// Where it opens out of: the word that was pressed. Said before stream_sheet_open.
void stream_sheet_from(GfxRect r);
void stream_sheet_open(void);
int  stream_sheet_is_open(void);
// HOW MANY LINES THE SHEET SHOWS NOW — issue #132 ("only 1 source listed"). The
// sheet lists the WHOLE list from stream_set_list (which "Hide bad sources"
// already went over, see stream_set_found); only the filters the person
// turns on IN THE SHEET ITSELF (provider, "MP4") remove lines. Automatic
// verification, "Automatic source" (Best/First in list), the candidates that
// failed (stream_auto_delete) and the uncached source DON'T hide anything.
// tests/sources_list.sh pins this; opening the sheet writes the count to the log
// ("[source] sheet: N of M in the list"), so the next report says where it
// dropped.
int  stream_sheet_n(void);
// The whole list in the sheet's order, best for this TV first, whatever the sheet is
// filtered by. Returns how many indexes were written.
int  stream_order(int *out2, int max);
void stream_sheet_event(const SDL_Event *e);
void stream_sheet_update(float dt, Uint32 now);
void stream_sheet_draw(Uint32 now);
// Returns 1 once when the user chose, with the index in *escolhido.
int  stream_sheet_chose(int *chosen);

#endif
