#include "langs.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Table WITH ACCENTS — and it is a language name on screen, not an identifier. It carries the
// three-letter codes (ISO 639-2) besides the two-letter ones, because release MKVs
// almost always tag with the three-letter ones. It was inside video.c, private;
// addons.c kept its own version with three languages. Only one now.
static const struct { const char *cod, *name_str; } NAMES[] = {
  { "pt", "Portuguese" },  { "pob", "Portuguese (Brazil)" }, { "por", "Portuguese" },
  { "pt-br", "Portuguese (Brazil)" }, { "pt_br", "Portuguese (Brazil)" },
  { "ptbr", "Portuguese (Brazil)" }, { "ptb", "Portuguese (Brazil)" },
  { "br", "Portuguese (Brazil)" }, { "pt-pt", "Portuguese (Portugal)" },
  { "pt_pt", "Portuguese (Portugal)" }, { "ptpt", "Portuguese (Portugal)" },
  { "en", "English" },     { "eng", "English" },
  { "es", "Spanish" },   { "spa", "Spanish" }, { "esp", "Spanish" },
  { "fr", "French" },    { "fre", "French" },  { "fra", "French" },
  { "de", "German" },     { "ger", "German" },   { "deu", "German" },
  { "it", "Italian" },   { "ita", "Italian" },
  { "ja", "Japanese" },    { "jpn", "Japanese" },
  { "ko", "Korean" },    { "kor", "Korean" },
  { "zh", "Chinese" },     { "chi", "Chinese" },   { "zho", "Chinese" },
  { "ru", "Russian" },      { "rus", "Russian" },
  { "ar", "Arabic" },      { "ara", "Arabic" },
  { "hi", "Hindi" },      { "hin", "Hindi" },
  { "nl", "Dutch" },   { "dut", "Dutch" }, { "nld", "Dutch" },
  { "sv", "Swedish" },      { "swe", "Swedish" },
  { "no", "Norwegian" },  { "nor", "Norwegian" },
  { "da", "Danish" },{ "dan", "Danish" },
  { "fi", "Finnish" },  { "fin", "Finnish" },
  { "pl", "Polish" },    { "pol", "Polish" },
  { "tr", "Turkish" },      { "tur", "Turkish" },
  { "he", "Hebrew" },   { "heb", "Hebrew" },
  { "th", "Thai" },  { "tha", "Thai" },
  { "cs", "Czech" },     { "cze", "Czech" },   { "ces", "Czech" },
  { "el", "Greek" },      { "gre", "Greek" },   { "ell", "Greek" },
  { "hu", "Hungarian" },    { "hun", "Hungarian" },
  { "ro", "Romanian" },     { "rum", "Romanian" },   { "ron", "Romanian" },
  { "uk", "Ukrainian" },  { "ukr", "Ukrainian" },
  { "vi", "Vietnamese" }, { "vie", "Vietnamese" },
  { "id", "Indonesian" },  { "ind", "Indonesian" },
};
#define NAMES_N ((int)(sizeof NAMES / sizeof *NAMES))

const char *lang_name(const char *c) {
  int i;
  if (!c || !*c) return "";
  for (i = 0; i < NAMES_N; i++)
    if (!strcasecmp(c, NAMES[i].cod)) return NAMES[i].name_str;
  // With no name in the table, it returns the CODE IN UPPERCASE — it is what the web app does
  // when it does not know how to name ("ENG", "POR"). Showing the code says something;
  // falling to "Legenda 3" says nothing.
  //
  // BUFFER ROTATION, and not a single `static char`: with only one, two calls
  // in the SAME expression return the same pointer. The test caught this when
  // "glg" == "cat" held, because the comparison happened after both writes.
  // It also affects any printf with two languages.
  { static char cx[4][16]; static int spin;
    char *d = cx[spin++ & 3];
    size_t k;
    for (k = 0; c[k] && k + 1 < 16; k++)
      d[k] = (c[k] >= 'a' && c[k] <= 'z') ? (char)(c[k] - 32) : c[k];
    d[k] = 0;
    return d; }
}

// Canonical FAMILY code, so that a preference for "pt" accepts the track
// tagged "pob", "por" or "pt-BR". Asking for Portuguese and receiving "there is no
// subtitle" because the file says "pob" would be absurd for whoever is watching — the
// regional distinction matters when SORTING, not when accepting.
static const char *family(const char *c) {
  static const struct { const char *cod, *fam; } F[] = {
    { "pob","pt" },{ "por","pt" },{ "ptb","pt" },{ "pt-br","pt" },{ "pt_br","pt" },{ "br","pt" },
    { "eng","en" },{ "en-us","en" },{ "en_us","en" },{ "en-gb","en" },{ "en_gb","en" },
    { "spa","es" },{ "esp","es" },{ "fre","fr" },{ "fra","fr" },{ "ger","de" },{ "deu","de" },
    { "ita","it" },{ "jpn","ja" },{ "kor","ko" },{ "chi","zh" },{ "zho","zh" },
    { "rus","ru" },{ "ara","ar" },{ "hin","hi" },{ "dut","nl" },{ "nld","nl" },
    { "swe","sv" },{ "nor","no" },{ "dan","da" },{ "fin","fi" },{ "pol","pl" },
    { "tur","tr" },{ "heb","he" },{ "tha","th" },{ "cze","cs" },{ "gre","el" },
    { "hun","hu" },{ "rum","ro" },{ "ukr","uk" },{ "vie","vi" },{ "ind","id" },
    // The other three-letter code of the same language (ISO 639-2 has two for
    // some), and what TMDB calls Cantonese and Norwegian films.
    { "ces","cs" },{ "ell","el" },{ "ron","ro" },{ "cn","zh" },{ "yue","zh" },
    { "nb","no" },{ "nob","no" },{ "nn","no" },{ "nno","no" },
    // No name in Settings, but "Original" reaches them: TMDB says "fa", the file "per".
    { "per","fa" },{ "fas","fa" },{ "slo","sk" },{ "slk","sk" },{ "ice","is" },{ "isl","is" },
    { "est","et" },{ "lav","lv" },{ "lit","lt" },{ "srp","sr" },{ "hrv","hr" },{ "bos","bs" },
    { "slv","sl" },{ "bul","bg" },{ "cat","ca" },{ "baq","eu" },{ "eus","eu" },{ "glg","gl" },
    { "geo","ka" },{ "kat","ka" },{ "alb","sq" },{ "sqi","sq" },{ "mac","mk" },{ "mkd","mk" },
    { "tam","ta" },{ "tel","te" },{ "mal","ml" },{ "kan","kn" },{ "ben","bn" },{ "mar","mr" },
    { "pan","pa" },{ "urd","ur" },{ "may","ms" },{ "msa","ms" },{ "tgl","tl" },{ "fil","tl" },
  };
  size_t i;
  for (i = 0; i < sizeof F / sizeof *F; i++)
    if (!strcasecmp(c, F[i].cod)) return F[i].fam;
  // Generic "pt-BR": what comes before the dash is already the family.
  { static char base[4][8]; static int spin;
    char *d = base[spin++ & 3];
    size_t k;
    for (k = 0; c[k] && c[k] != '-' && c[k] != '_' && k + 1 < 8; k++)
      d[k] = (char)(c[k] >= 'A' && c[k] <= 'Z' ? c[k] + 32 : c[k]);
    d[k] = 0;
    return d; }
}

const char *lang_group_code(const char *c) {
  if (!c || !*c) return "und";
  if (!strcasecmp(c, "pob") || !strcasecmp(c, "ptb") ||
      !strcasecmp(c, "br") || !strcasecmp(c, "ptbr") ||
      !strcasecmp(c, "pt-br") || !strcasecmp(c, "pt_br")) return "pt-br";
  if (!strcasecmp(c, "pt-pt") || !strcasecmp(c, "pt_pt") ||
      !strcasecmp(c, "ptpt")) return "pt-pt";
  // The other ISO 639-1/2 pairs (en/eng, es/spa...) and BCP-47 variants
  // share a family. familia uses rotating buffers for unknowns:
  // whoever keeps the result must copy it before the next call.
  return family(c);
}

// Two tags are the SAME language when the family matches. A code that the
// table does not know falls to the raw comparison, without inventing kinship.
int lang_match(const char *code, const char *pref) {
  if (!pref || !*pref) return 1;            // no preference: passes everything
  if (!code || !*code) return 0;
  if (!strcasecmp(code, pref)) return 1;
  return !strcasecmp(family(code), family(pref));
}

// ------------------------------------------------------------ preferencias

static char accountSub[16], accountSub2[16], accountAud[16];
static char localSub[16], localAud[16];

// The web's sentinels become empty (= no filter) or "none" (= none).
// "DEVICE"/"DEFAULT"/"ORIGINAL" say "let the file decide", which on this side is
// exactly not filtering.
static void store(char *dest, size_t n, const char *v) {
  if (!v || !*v) { dest[0] = 0; return; }
  if (!strcasecmp(v, "off") || !strcasecmp(v, "device") ||
      !strcasecmp(v, "default") || !strcasecmp(v, "original") ||
      !strcasecmp(v, "system") || !strcmp(v, "*")) { dest[0] = 0; return; }
  snprintf(dest, n, "%s", v);
}

void lang_account_subtitle(const char *v)  { store(accountSub,  sizeof accountSub,  v); }
void lang_account_subtitle2(const char *v) { store(accountSub2, sizeof accountSub2, v); }
void lang_account_audio(const char *v)    { store(accountAud,  sizeof accountAud,  v); }
// The LOCAL choice preserves the "*": "Todas" is a decision ("do not filter"), not the
// absence of a decision. Treating both as empty made choosing "Todas" fall back
// to the account's preference — that is, the setting did not obey.
static void storeLocal(char *dest, size_t n, const char *v) {
  if (v && !strcmp(v, "*")) { snprintf(dest, n, "*"); return; }
  // "~" for the same reason as the "*": it is a DECISION ("this title's original"), and
  // letting the account override it would make the setting not obey.
  if (v && !strcmp(v, "~")) { snprintf(dest, n, "~"); return; }
  store(dest, n, v);
}
void lang_local_subtitle(const char *v)  { storeLocal(localSub, sizeof localSub, v); }
void lang_local_audio(const char *v)    { storeLocal(localAud, sizeof localAud, v); }

// This TV's choice beats the account's. Whoever touched the device wanted to touch it HERE, and
// seeing the next sync undo that is the kind of behavior that makes the
// person stop trusting the setting.
// THE ORIGINAL LANGUAGE OF THE TITLE THAT IS OPEN RIGHT NOW.
//
// Who knows this is the TMDB record (orig_lang.c), and whoever opens the
// title is who notifies. This file does not query anyone on purpose: it is the
// language policy and not the data source — making langs.c include extras.h
// would tie the language table to the title screen's network request.
static char origCurrent[8];
static int  origAwaited;
void lang_original_wait(void) { origCurrent[0] = 0; origAwaited = 1; }
int  lang_original_awaited(void) { return origAwaited; }
int  lang_audio_waits(void)    { return origAwaited && localAud[0] == '~'; }
int  lang_audio_is_original(void) { return localAud[0] == '~'; }
int  lang_subtitle_waits(void) { return origAwaited && localSub[0] == '~'; }
void lang_set_original(const char *cod) {
  origAwaited = 0;
  if (!cod || !*cod) { origCurrent[0] = 0; return; }
  snprintf(origCurrent, sizeof origCurrent, "%s", cod);
}
const char *lang_original(void) { return origCurrent; }

static const char *emEffect(const char *local, const char *account) {
  if (!local[0]) return account;      // no local choice: the account rules
  if (local[0] == '*') return "";   // "Todas": no filter, and the account does not come back
  // "Original": THIS title's language applies. Without it — title opened straight from the
  // home, or TMDB that did not answer — it returns "" and the behavior is the
  // usual: do not switch track. Guessing a language here would be worse than not
  // switching, because the person would have no way of knowing the app chose it.
  if (local[0] == '~') return origCurrent;
  return local;
}
const char *lang_subtitle(void)  { return emEffect(localSub, accountSub); }
// The secondary only exists in the account: the screen offers one choice, not two.
const char *lang_subtitle2(void) { return localSub[0] ? "" : accountSub2; }
const char *lang_audio(void)    { return emEffect(localAud, accountAud); }
const char *lang_audio_for(const char *original) { return localAud[0] == '~' ? original : lang_audio(); }

// ------------------------------------------------------------ UI list

// THE LIST COVERS THE WHOLE TABLE OF NAMES, not a cut of twelve languages.
//
// The previous cut stopped at "hi" and left out Swedish, Dutch, Polish,
// Turkish, Czech, Greek, Hebrew and more — all with a name in this same table and
// all accepted by lang_match. The effect is that of the Reddit report: a Swedish
// user opens Settings, does not find "Sueco" to choose, and is stuck with what the
// account brought. There was no technical reason for the cut; the Settings row
// runs through the list with left/right and has no cap of its own (see
// LANG_MAX_OPC in settings.c, which follows this size).
//
// ORDER: the first three are the languages with the most subtitles published in the catalog
// this app queries, and then comes the rest by name. Sorting everything by name
// would put "Alemão" ahead of "Português" in a thirty-item list navigated
// key by key.
static const char *OPTIONS_COD[] = {
  "", "*",
  "pt", "en", "es",
  "de", "ar", "zh", "da", "ko", "fr", "el", "he", "nl", "hi", "hu", "id",
  "it", "ja", "no", "pl", "ro", "ru", "sv", "th", "cs", "tr", "uk", "vi", "fi",
  // "~" = TITLE ORIGINAL. It is not a language: it is "find out which language this
  // movie is in and play that". Who resolves it is lang_set_original(), called
  // by whoever opens the title; only the marker lives here.
  //
  // IT STAYS AT THE END, AND THIS IS NOT AESTHETICS — IT IS COMPATIBILITY. ajustes.txt
  // stores the option's INDEX, not the code ("aud_lingua 2"), so inserting an
  // item in the middle of this list REINTERPRETS the file of whoever already updated:
  // in 1.1.2 the "~" went in at index 2 and everyone who had "Portugues"
  // (2) audio started to have "Original", whoever had "Ingles" (3) started to have
  // "Portugues", and so on through the 28 languages — in audio AND in subtitles,
  // which read the SAME list. It was caught in review before publishing.
  //
  // RULE FOR WHOEVER TOUCHES THIS: a new item goes AT THE END. Reordering or inserting in the
  // middle requires a migration of ajustes.txt, which today has no version mark.
  "~"
};
// If someone adds a language after the "~", the stored index stops matching
// LANG_OPC_ORIGINAL and the audio default silently becomes something else. This
// breaks the build instead of letting it slide.
typedef char nv_checks_index_original[
  (sizeof OPTIONS_COD / sizeof *OPTIONS_COD) == LANG_OPC_ORIGINAL + 1 ? 1 : -1];
int lang_option_n(void) { return (int)(sizeof OPTIONS_COD / sizeof *OPTIONS_COD); }
const char *lang_option_code(int i) {
  return (i >= 0 && i < lang_option_n()) ? OPTIONS_COD[i] : "";
}

// The multiple selection uses the same languages as the single setting, but separates the
// Portuguese variants. The generic code "pt" of an addon without a region is
// kept when any variant is a favorite: there is no way to infer the region.
// 28 languages (indices 2..29) plus pt-PT fit in a positive int (bits 0..28).
static int favorites = -1;
int lang_favorite_n(void) { return LANG_OPC_ORIGINAL - 2 + 1; }
const char *lang_favorite_code(int i) {
  if (i == lang_favorite_n() - 1) return "pt-pt";
  if (i == 0) return "pt-br";
  return i > 0 && i < lang_favorite_n() - 1 ? OPTIONS_COD[i + 2] : "";
}
void lang_favorites_set(int mask) {
  int valid = (1 << lang_favorite_n()) - 1;
  favorites = mask < 0 ? -1 : (mask & valid);
  if (!favorites) favorites = -1;
}
int lang_favorites_mask(void) { return favorites; }
int lang_subtitle_visible(const char *code) {
  if (favorites < 0) return 1;
  if (!code || !*code) return 0;
  int ptGeneric = !strcasecmp(code, "pt") || !strcasecmp(code, "por");
  for (int i = 0; i < lang_favorite_n(); i++) {
    const char *fav;
    if (!(favorites & (1 << i))) continue;
    fav = lang_favorite_code(i);
    if (!strncasecmp(fav, "pt-", 3)) {
      if (ptGeneric || !strcasecmp(code, fav) ||
          (i == 0 && (!strcasecmp(code, "pob") || !strcasecmp(code, "ptb") ||
                      !strcasecmp(code, "ptbr") || !strcasecmp(code, "pt_br") ||
                      !strcasecmp(code, "br"))) ||
          (i == lang_favorite_n() - 1 &&
           (!strcasecmp(code, "ptpt") || !strcasecmp(code, "pt_pt")))) return 1;
    } else if (lang_match(code, fav)) return 1;
  }
  return 0;
}

// ------------------------------------------------------------ legenda automatica

int lang_subtitle_auto(const char *pref,
                      const char *const *emb, int nEmb, int embClosed,
                      const char *const *add, int nAdd, int addClosed) {
  int i;
  // With no preference there is nothing to turn on: "no filter" is not "turn on any
  // one". And "none" is the person asking for NONE — turning one on would be disobeying.
  if (!pref || !*pref || !strcasecmp(pref, "none")) return LANG_AUTO_NOTHING;
  // EMBEDDED FIRST: it comes from the file itself, so the timing of the lines matches
  // this cut. The addon's is someone else's file for another release.
  // A track with no tag ("") never matches: lang_match only accepts everything when the
  // PREFERENCE is empty, and here it is not.
  for (i = 0; i < nEmb; i++)
    if (emb[i] && emb[i][0] && lang_subtitle_visible(emb[i]) && lang_match(emb[i], pref)) return i;
  // The embedded languages may still arrive (the MKV probe has not come back): jumping
  // to the addon now would swap the file's right subtitle for an outside one.
  if (!embClosed) return LANG_AUTO_WAIT;
  for (i = 0; i < nAdd; i++)
    if (add[i] && add[i][0] && lang_subtitle_visible(add[i]) && lang_match(add[i], pref)) return nEmb + i;
  return addClosed ? LANG_AUTO_NOTHING : LANG_AUTO_WAIT;
}

// ------------------------------------------------------------ automatic audio

int lang_audio_auto(const char *pref, const char *const *track, int n, int current) {
  if (!pref || !*pref) return LANG_AUTO_NOTHING;
  if (current >= 0 && current < n && track[current] && track[current][0] &&
      lang_match(track[current], pref)) return LANG_AUTO_NOTHING;
  for (int i = 0; i < n; i++)
    if (track[i] && track[i][0] && lang_match(track[i], pref)) return i;
  return LANG_AUTO_NOTHING;
}
