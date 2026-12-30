// THE SOURCE THE PERSON CHOSE, remembered per title and per profile.
//
// THE DEFECT THIS FIXES is issues #56 and #57, and they are the SAME
// hole seen from two sides: the app never stored which source the person chose
// on the sheet. `stream_auto()` scores the list and returns the best by the
// owner's rule (MP4 4K DV first), and that rule DOES NOT KNOW that the source the person
// chose by hand was the only one with dubbed audio. So:
//
//   #56  on the next episode the scoring picks another source — subtitled,
//        or from another provider — and the person goes back to the sheet and looks for theirs
//        again, among dozens of rows.
//   #57  "Resume" on the title page never resumes on the SAME source, because
//        there is no stored source to resume.
//
// --- THE EQUALITY RULE, AND WHY THIS ONE AND NOT ANOTHER -------------------
//
// "The same source" on the NEXT episode cannot be the url: it changes on every
// episode, and on debrid links it is also signed and expires in minutes
// (see streams.h). It cannot be `arquivo` nor `sizeMB` for the same reason.
// It cannot be the index in the list: the list comes from addons in parallel and the order
// does not repeat.
//
// What remains in `Stream` that does NOT change from one episode to the next:
//
//   provedor  the addon that returned the source (Torrentio, AIOStreams, MediaFusion
//             ...). It is the most stable field of the struct — it comes from the addon
//             registry, not from the response.
//   rotulo    the stream's `name`. In Torrentio it is "Torrentio\n1080p", in
//             AIOStreams it is the service + the quality: it changes little between
//             episodes, but it DOES change (some addons stuff the size in there).
//             That is why it is only a TIEBREAK, never a requirement.
//   altura    the resolution. Stable per release track; also a tiebreak.
//
// It is what issue #56 says in capital letters: "the source I chose has a specific
// dub that the others don't". That data has NO field of its own in the
// struct — it comes written inside `rotulo` and `descricao`, as a flag
// (🇧🇷) or spelled out ("Dual Audio", "Dublado", "Latino"). That is why the key is
// PROVIDER + TRACK, where the track is the language/audio signature extracted from
// those texts (see source_pref_track). Without the track, "same provider" returns
// the first Torrentio source that shows up — which is exactly the subtitled one
// the person does not want.
//
// STRICT MATCH, ON PURPOSE: provider AND track must match. A second
// layer "provider only" was considered and REJECTED — it hands over a source from the
// right addon with the wrong audio, which is the issue's complaint, and does it
// looking like the app remembered. Matched nothing: falls silently to
// stream_auto(), today's behavior.
//
// --- AND BEFORE ALL OF THIS, THE bingeGroup --------------------------------
//
// The signature above was born because the app NEVER READ the field in which the addon already
// says the answer. The Stremio protocol has `behaviorHints.bingeGroup`: a
// label the addon puts on every stream it considers THE SAME SOURCE between
// episodes. Whoever sends the field solves the match with no heuristic at all —
// there is nothing to guess about language, resolution or release group,
// because whoever produced the list has already grouped.
//
// The order, then, is:
//
//   1. EQUAL bingeGroup. The addon declared; end of conversation.
//   2. provider + audio track. For the addons that do not send the field, which
//      are many, and for the episode in which the addon CHANGED the bingeGroup (switch
//      of debrid service, of cache, of addon version). The heuristic was
//      not replaced: it became the net underneath.
//   3. -1, and stream_auto() takes over, as always.
//
// Layer 1 DOES NOT REQUIRE a provider: the bingeGroup is the addon's declaration about
// source identity, and that is how the web app uses it (a `find` by
// bingeGroup, looking at nothing else). Layer 2 still requires both
// things, for the reason in the previous paragraph.
//
// --- WHY THE PREFERENCE WINS ------------------------------------------------
//
// See SOURCE_PREF_VALIDITY_S. A preference from months ago points to a
// provider that may not even be installed anymore.
//
// CORRECTION OF 17/09: this passage said the preference "hides the source
// sheet, because detail.c queries source_pref_has to decide whether to ask or
// play". It does not query it anymore. A short tap on the episode card now PLAYS
// ALWAYS, with or without a preference — the sheet remains on the card's hold (episode
// menu) and on the primary button's hold. Tying "play directly" to having a
// stored preference was the very defect of issue #57: only a manual choice
// stores one, so whoever never opened the sheet never played directly.
//
// ONLY THE MANUAL CHOICE IS STORED. What the automatic one picks does not become a
// preference: whoever never opened the sheet keeps the scoring rule,
// untouched, forever.
//
// WHERE IT STOPS: it does not talk to the network and does not verify any link. Whoever checks
// whether the source resolves is still stream_first_good; this module only says
// WHICH to try first.
#ifndef NV_SOURCE_PREF_H
#define NV_SOURCE_PREF_H

#include "streams.h"

// Table ceiling. 200 titles x ~400 bytes = ~80 KB. Static, like saved.c and
// for the same reason (this TV has already hit WebAssembly's 128 MiB limit).
// When full, the OLDEST preference goes — whoever went back to watching a title
// rewrites its row and goes back to the end of the queue on their own.
#define SOURCE_PREF_MAX 200

// Size of the language/audio signature. Eight marks of 4 bytes plus the
// separators fit with room to spare; what goes past that is cut, and cutting both
// sides the same way still matches.
#define SOURCE_PREF_TRACK 64

// Mirrors Stream.bingeGroup. Stored the same as it came, cut the same on
// both sides — like the track.
#define SOURCE_PREF_BINGE 128

// VALIDITY OF THE PREFERENCE — 180 days.
//
// The web app also expires its own, and the comparison matters because the two
// store DIFFERENT THINGS:
//
//   - there, `getValid(..., streamReuseLastLinkCacheHours * 3600e3)` with a default
//     of 24 h (playerSettingsStore.js) protects a stored LINK. A debrid
//     link is signed and expires in minutes; 24 h is already generous for that.
//   - here no link is stored at all. What is stored is IDENTITY
//     (bingeGroup, provider, audio signature) and the url is always resolved
//     again, in today's list, by stream_first_good. The link's short deadline
//     has nothing to do in this file.
//
// So what 180 days protects is something else: a provider that vanished, an addon
// uninstalled, a debrid subscription that ended. After half a year, the
// preference probably points to nothing, and insisting on it only delays the
// verification — source_pref_choose puts the remembered one at the FRONT of the queue, so a
// dead remembered one is the first to burn a timeout.
//
// (This paragraph used to say the damage was "detail.c NOT ASKING". It no longer is:
// the short tap always plays, regardless of preference. See above.)
//
// WHY NOT LESS: a season of weekly releases with 24 episodes takes
// ~168 days from the first to the last. A shorter deadline would expire IN THE MIDDLE of the
// series, which is exactly the case issue #56 exists to serve.
//
// WHY NOT MORE: six months is already longer than the addon list of this
// TV usually stays unchanged.
#define SOURCE_PREF_VALIDITY_S (180LL * 24LL * 3600LL)

typedef struct {
  char id[24];                      // IMDb of the TITLE, without ":season:episode"
  char provider[96];
  char track[SOURCE_PREF_TRACK];
  char bingeGroup[SOURCE_PREF_BINGE]; // what the addon declared; empty is common
  char label2[192];                 // desempate e log
  int  height_px;
  long long whenS;                // time(NULL) of the choice
} SourcePref;

// Reads the current profile's file. Call at startup, after
// data_start. With no data folder it is a silent no-op (data.c already explained in the
// log why there is no folder) and the table starts empty.
void source_pref_start(void);

// PROFILE SWITCH: drops the table and reads the new profile's file on the next
// query. Same shape as row_set_profile, and for the same reason — on a living-room
// TV the dubbed source that the mother chose is not the one the son wants.
void source_pref_set_profile(int profile);

// Erases from the device. Call from sync_forget_user, alongside saved_forget
// and recommend_forget: what the person watches and with what audio is as personal
// as their list.
void source_pref_forget(void);

// "tt1234567:2:4" -> "tt1234567". The preference belongs to the TITLE and not the episode:
// it is the whole series that must stay on the same audio (issue #56).
void source_pref_id_base(const char *id, char *dst, unsigned size);

// Language/audio signature of the source: the marks found in label,
// description and file, as two- or three-letter codes, SORTED and joined by
// "+" ("BR+DUB+POR"). Empty when the source declares nothing — and two sources with no
// declaration at all match each other, which is right: with no data to tell them apart,
// "same provider" is the best possible answer.
void source_pref_track(const Stream *s, char *dst, unsigned size);

// Stores the choice and WRITES. `id` may come with an episode; it is cut here.
// Returns 1 when the table changed. A source with no provider does not enter.
int source_pref_store(const char *id, const Stream *s);
// Forgets this title's: what was picked doesn't play well here. 1 when there was one.
int source_pref_drop(const char *id);

// This title's preference, or NULL. EXPIRED COUNTS AS NONEXISTENT (see
// SOURCE_PREF_VALIDITY_S): returns NULL and the row stays in the file, to be
// rewritten at the next choice or discarded as the oldest when the
// table fills up. Expiring does not write — a read that writes to disk is how
// one discovers, months later, that the file was rewritten during a shutdown.
const SourcePref *source_pref_of_title(const char *id);
int source_pref_has(const char *id);

// Index, IN THE CURRENT STREAM LIST, of the source that matches this title's
// preference. -1 when there is no preference or when no source of today
// matches — and -1 means "follow the automatic one", never "do not play".
int source_pref_choose(const char *id);

// The languages a source says it has, as codes lang_name() knows ("en", "ita"), in the
// order of the text: from its flags, or, without any, from the words of the file name that
// come after the year or the episode ("The.French.Dispatch.2021.ITALIAN.1080p" is Italian).
// `*many` = 1 for "Multi Audio", 2 for "Dual Audio". Returns how many.
#define SOURCE_LANGS_MAX 10
int source_languages(const Stream *s, char cod[][6], int max, int *many);
// The same, with the words of the file name added to the flags: a file called
// "ITA.ENG" has English although the add-on only shows the Italian flag.
int source_languages_all(const Stream *s, char cod[][6], int max, int *many);
#endif
