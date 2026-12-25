// MEDIA languages: readable name, variant-tolerant comparison, and the
// person's audio/subtitle preference.
//
// WHY THIS EXISTS. The port was born with the languages HARDCODED: addons.c had
// two lists ("pob","pt-br",... and "eng","en",...) and a comment saying "the
// user explicitly asked for these two groups". Every subtitle that was not
// Portuguese or English was DISCARDED silently. That worked for one
// house; for whoever installs the package and speaks Spanish, it means opening the player
// and finding no subtitle at all, with no explanation.
//
// WHERE THE PREFERENCE COMES FROM, in this order:
//   1. This TV's Settings, when the person chose explicitly.
//   2. The ACCOUNT. The settings blob brings, under `player_settings`:
//        subtitle_preferred_language, subtitle_secondary_language,
//        preferred_audio_language, secondary_preferred_audio_language
//      MEASURED in the web app (profileSettingsSyncService.js:1066). The values are
//      lowercase ISO codes ("en", "pt"), plus the sentinels "none"/"off"
//      for subtitles and "DEVICE"/"DEFAULT"/"ORIGINAL" for audio.
//   3. NOTHING. And here is the rule that matters: with no preference, DO NOT FILTER.
//      Showing everything is the honest answer to "I do not know what you want"; a
//      guessed filter hides the subtitle the person was looking for and they have no
//      way of knowing there was a filter.
#ifndef NV_LANGS_H
#define NV_LANGS_H

// Name for the screen ("pob" -> "Português (BR)"). With no match, returns the
// code in UPPERCASE, which at least identifies it.
const char *lang_name(const char *code);

// Code used to group equivalent tracks in the menu. Keeps Brazil,
// Portugal and region-less Portuguese in distinct groups.
const char *lang_group_code(const char *code);

// Optional filter of the subtitle list. -1 shows all; the other values
// are a mask of the languages offered in Ajustes > Reprodução.
int  lang_favorite_n(void);
const char *lang_favorite_code(int i);
void lang_favorites_set(int mask);
int  lang_favorites_mask(void);
int  lang_subtitle_visible(const char *code);

// Does the code match the preference? Tolerates variants and the two ISO families:
// asking for "pt" accepts "por", "pob", "pt-BR", "ptb". An empty preference matches
// EVERYTHING — it is the no-filter mode.
int lang_match(const char *code, const char *pref);

// Preferences in effect. They return "" when there is no preference (no filter) and
// "none" when the person explicitly asked for NO subtitle.
const char *lang_subtitle(void);
const char *lang_subtitle2(void);
const char *lang_audio(void);
// The audio preference for a title whose own language is `original`, for a title that is
// not the one in the player.
const char *lang_audio_for(const char *original);

// Coming from the ACCOUNT (settings blob). They do not override a local choice.
void lang_account_subtitle(const char *v);
void lang_account_subtitle2(const char *v);
void lang_account_audio(const char *v);

// Coming from this TV's SETTINGS. "" goes back to following the account.
void lang_local_subtitle(const char *v);
void lang_local_audio(const char *v);

// Fixed list offered in Settings. Index 0 is "follow the account" and 1 is "no
// filter"; from 2 on they are ISO codes.
// ORIGINAL LANGUAGE OF THE OPEN TITLE. Whoever opens a title says what it is (it comes from
// orig_lang.c, which reads TMDB's `original_language`); the "Original"
// option of the Settings screen resolves to it.
//
// With no notice, or with an empty notice, "Original" behaves as "do not switch
// track" — which is what the app has always done. Guessing a language would be worse: the person
// would hear a dub without knowing the app chose it.
void        lang_set_original(const char *cod);
const char *lang_original(void);
// The title just opened and its language is still being looked up: "Original" has no
// answer YET, which is not the same as having none. lang_set_original ends the wait.
void        lang_original_wait(void);
int         lang_original_awaited(void);
// Does this preference hang on that answer right now?
int         lang_audio_waits(void);
// The audio wanted is the title's own, whichever language that is.
int         lang_audio_is_original(void);
int         lang_subtitle_waits(void);

// Index of "Original do titulo" within the options list. It is the LAST item on
// purpose: ajustes.txt stores an index, not a code, so inserting in the middle
// reinterprets the file of whoever already has a saved setting (see the note in langs.c).
#define LANG_OPC_ORIGINAL 30
int         lang_option_n(void);
const char *lang_option_code(int i);   // "" for account, "*" for no filter

// SUBTITLE THAT TURNS ON BY ITSELF when the video starts (#129).
//
// Before this, the subtitle preference only FILTERED and sorted the addons'
// subtitle list: nothing was turned on, embedded or external. "I chose English and the
// movie does not open with English subtitles" was the code's behavior, not
// a recording defect — and from the sofa the two things look the same.
//
// This is only the DECISION, with no video or network, so the test can reach it. Whoever calls it
// (tracks.c) says what is already known: the language of each embedded track ("" when
// the file does not tag it or the MKV probe has not come back yet) and of each addon
// subtitle, and whether each list is already CLOSED (will not change anymore). It returns the
// index in the combined list of the tracks sheet — embedded first, then
// addon ones — or one of the two marks below.
#define LANG_AUTO_WAIT (-2)   // one that matches may still show up
#define LANG_AUTO_NOTHING   (-1)   // there is nothing to turn on: stays as the file opened
int lang_subtitle_auto(const char *pref,
                      const char *const *emb, int nEmb, int embClosed,
                      const char *const *add, int nAdd, int addClosed);

// THE AUDIO TRACK TO SWITCH TO, by the languages of the file's tracks ("" = not
// tagged). LANG_AUTO_NOTHING when the one playing is already right, when none
// matches or when there is no preference: then the file's own choice stays.
int lang_audio_auto(const char *pref, const char *const *track, int n, int current);

#endif
