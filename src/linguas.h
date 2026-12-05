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
#ifndef NV_LINGUAS_H
#define NV_LINGUAS_H

// Name for the screen ("pob" -> "Português (BR)"). With no match, returns the
// code in UPPERCASE, which at least identifies it.
const char *ling_nome(const char *codigo);

// Code used to group equivalent tracks in the menu. Keeps Brazil,
// Portugal and region-less Portuguese in distinct groups.
const char *ling_grupo_codigo(const char *codigo);

// Optional filter of the subtitle list. -1 shows all; the other values
// are a mask of the languages offered in Ajustes > Reprodução.
int  ling_favorito_n(void);
const char *ling_favorito_codigo(int i);
void ling_favoritos_definir(int mascara);
int  ling_favoritos_mascara(void);
int  ling_legenda_visivel(const char *codigo);

// Does the code match the preference? Tolerates variants and the two ISO families:
// asking for "pt" accepts "por", "pob", "pt-BR", "ptb". An empty preference matches
// EVERYTHING — it is the no-filter mode.
int ling_casa(const char *codigo, const char *pref);

// Preferences in effect. They return "" when there is no preference (no filter) and
// "none" when the person explicitly asked for NO subtitle.
const char *ling_legenda(void);
const char *ling_legenda2(void);
const char *ling_audio(void);

// Coming from the ACCOUNT (settings blob). They do not override a local choice.
void ling_conta_legenda(const char *v);
void ling_conta_legenda2(const char *v);
void ling_conta_audio(const char *v);

// Coming from this TV's SETTINGS. "" goes back to following the account.
void ling_local_legenda(const char *v);
void ling_local_audio(const char *v);

// Fixed list offered in Settings. Index 0 is "follow the account" and 1 is "no
// filter"; from 2 on they are ISO codes.
// ORIGINAL LANGUAGE OF THE OPEN TITLE. Whoever opens a title says what it is (it comes from
// extras_idioma_original, which reads TMDB's `original_language`); the "Original"
// option of the Settings screen resolves to it.
//
// With no notice, or with an empty notice, "Original" behaves as "do not switch
// track" — which is what the app has always done. Guessing a language would be worse: the person
// would hear a dub without knowing the app chose it.
void        ling_definir_original(const char *cod);
const char *ling_original(void);

// Index of "Original do titulo" within the options list. It is the LAST item on
// purpose: ajustes.txt stores an index, not a code, so inserting in the middle
// reinterprets the file of whoever already has a saved setting (see the note in linguas.c).
#define LING_OPC_ORIGINAL 30
int         ling_opcao_n(void);
const char *ling_opcao_codigo(int i);   // "" for account, "*" for no filter

// SUBTITLE THAT TURNS ON BY ITSELF when the video starts (#129).
//
// Before this, the subtitle preference only FILTERED and sorted the addons'
// subtitle list: nothing was turned on, embedded or external. "I chose English and the
// movie does not open with English subtitles" was the code's behavior, not
// a recording defect — and from the sofa the two things look the same.
//
// This is only the DECISION, with no video or network, so the test can reach it. Whoever calls it
// (faixas.c) says what is already known: the language of each embedded track ("" when
// the file does not tag it or the MKV probe has not come back yet) and of each addon
// subtitle, and whether each list is already CLOSED (will not change anymore). It returns the
// index in the combined list of the tracks sheet — embedded first, then
// addon ones — or one of the two marks below.
#define LING_AUTO_ESPERA (-2)   // one that matches may still show up
#define LING_AUTO_NADA   (-1)   // there is nothing to turn on: stays as the file opened
int ling_legenda_auto(const char *pref,
                      const char *const *emb, int nEmb, int embFechado,
                      const char *const *add, int nAdd, int addFechado);

#endif
