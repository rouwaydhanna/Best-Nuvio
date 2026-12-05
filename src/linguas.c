#include "linguas.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Table WITH ACCENTS — and it is a language name on screen, not an identifier. It carries the
// three-letter codes (ISO 639-2) besides the two-letter ones, because release MKVs
// almost always tag with the three-letter ones. It was inside video.c, private;
// addons.c kept its own version with three languages. Only one now.
static const struct { const char *cod, *nome; } NOMES[] = {
  { "pt", "Português" },  { "pob", "Português (Brasil)" }, { "por", "Português" },
  { "pt-br", "Português (Brasil)" }, { "pt_br", "Português (Brasil)" },
  { "ptbr", "Português (Brasil)" }, { "ptb", "Português (Brasil)" },
  { "br", "Português (Brasil)" }, { "pt-pt", "Português (Portugal)" },
  { "pt_pt", "Português (Portugal)" }, { "ptpt", "Português (Portugal)" },
  { "en", "Inglês" },     { "eng", "Inglês" },
  { "es", "Espanhol" },   { "spa", "Espanhol" }, { "esp", "Espanhol" },
  { "fr", "Francês" },    { "fre", "Francês" },  { "fra", "Francês" },
  { "de", "Alemão" },     { "ger", "Alemão" },   { "deu", "Alemão" },
  { "it", "Italiano" },   { "ita", "Italiano" },
  { "ja", "Japonês" },    { "jpn", "Japonês" },
  { "ko", "Coreano" },    { "kor", "Coreano" },
  { "zh", "Chinês" },     { "chi", "Chinês" },   { "zho", "Chinês" },
  { "ru", "Russo" },      { "rus", "Russo" },
  { "ar", "Árabe" },      { "ara", "Árabe" },
  { "hi", "Hindi" },      { "hin", "Hindi" },
  { "nl", "Holandês" },   { "dut", "Holandês" }, { "nld", "Holandês" },
  { "sv", "Sueco" },      { "swe", "Sueco" },
  { "no", "Norueguês" },  { "nor", "Norueguês" },
  { "da", "Dinamarquês" },{ "dan", "Dinamarquês" },
  { "fi", "Finlandês" },  { "fin", "Finlandês" },
  { "pl", "Polonês" },    { "pol", "Polonês" },
  { "tr", "Turco" },      { "tur", "Turco" },
  { "he", "Hebraico" },   { "heb", "Hebraico" },
  { "th", "Tailandês" },  { "tha", "Tailandês" },
  { "cs", "Tcheco" },     { "cze", "Tcheco" },
  { "el", "Grego" },      { "gre", "Grego" },
  { "hu", "Húngaro" },    { "hun", "Húngaro" },
  { "ro", "Romeno" },     { "rum", "Romeno" },
  { "uk", "Ucraniano" },  { "ukr", "Ucraniano" },
  { "vi", "Vietnamita" }, { "vie", "Vietnamita" },
  { "id", "Indonésio" },  { "ind", "Indonésio" },
};
#define NOMES_N ((int)(sizeof NOMES / sizeof *NOMES))

const char *ling_nome(const char *c) {
  int i;
  if (!c || !*c) return "";
  for (i = 0; i < NOMES_N; i++)
    if (!strcasecmp(c, NOMES[i].cod)) return NOMES[i].nome;
  // With no name in the table, it returns the CODE IN UPPERCASE — it is what the web app does
  // when it does not know how to name ("ENG", "POR"). Showing the code says something;
  // falling to "Legenda 3" says nothing.
  //
  // BUFFER ROTATION, and not a single `static char`: with only one, two calls
  // in the SAME expression return the same pointer. The test caught this when
  // "glg" == "cat" held, because the comparison happened after both writes.
  // It also affects any printf with two languages.
  { static char cx[4][16]; static int giro;
    char *d = cx[giro++ & 3];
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
static const char *familia(const char *c) {
  static const struct { const char *cod, *fam; } F[] = {
    { "pob","pt" },{ "por","pt" },{ "ptb","pt" },{ "pt-br","pt" },{ "pt_br","pt" },{ "br","pt" },
    { "eng","en" },{ "en-us","en" },{ "en_us","en" },{ "en-gb","en" },{ "en_gb","en" },
    { "spa","es" },{ "esp","es" },{ "fre","fr" },{ "fra","fr" },{ "ger","de" },{ "deu","de" },
    { "ita","it" },{ "jpn","ja" },{ "kor","ko" },{ "chi","zh" },{ "zho","zh" },
    { "rus","ru" },{ "ara","ar" },{ "hin","hi" },{ "dut","nl" },{ "nld","nl" },
    { "swe","sv" },{ "nor","no" },{ "dan","da" },{ "fin","fi" },{ "pol","pl" },
    { "tur","tr" },{ "heb","he" },{ "tha","th" },{ "cze","cs" },{ "gre","el" },
    { "hun","hu" },{ "rum","ro" },{ "ukr","uk" },{ "vie","vi" },{ "ind","id" },
  };
  size_t i;
  for (i = 0; i < sizeof F / sizeof *F; i++)
    if (!strcasecmp(c, F[i].cod)) return F[i].fam;
  // Generic "pt-BR": what comes before the dash is already the family.
  { static char base[4][8]; static int giro;
    char *d = base[giro++ & 3];
    size_t k;
    for (k = 0; c[k] && c[k] != '-' && c[k] != '_' && k + 1 < 8; k++)
      d[k] = (char)(c[k] >= 'A' && c[k] <= 'Z' ? c[k] + 32 : c[k]);
    d[k] = 0;
    return d; }
}

const char *ling_grupo_codigo(const char *c) {
  if (!c || !*c) return "und";
  if (!strcasecmp(c, "pob") || !strcasecmp(c, "ptb") ||
      !strcasecmp(c, "br") || !strcasecmp(c, "ptbr") ||
      !strcasecmp(c, "pt-br") || !strcasecmp(c, "pt_br")) return "pt-br";
  if (!strcasecmp(c, "pt-pt") || !strcasecmp(c, "pt_pt") ||
      !strcasecmp(c, "ptpt")) return "pt-pt";
  // The other ISO 639-1/2 pairs (en/eng, es/spa...) and BCP-47 variants
  // share a family. familia uses rotating buffers for unknowns:
  // whoever keeps the result must copy it before the next call.
  return familia(c);
}

// Two tags are the SAME language when the family matches. A code that the
// table does not know falls to the raw comparison, without inventing kinship.
int ling_casa(const char *codigo, const char *pref) {
  if (!pref || !*pref) return 1;            // sem preferencia: passa tudo
  if (!codigo || !*codigo) return 0;
  if (!strcasecmp(codigo, pref)) return 1;
  return !strcasecmp(familia(codigo), familia(pref));
}

// ------------------------------------------------------------ preferencias

static char contaLeg[16], contaLeg2[16], contaAud[16];
static char localLeg[16], localAud[16];

// The web's sentinels become empty (= no filter) or "none" (= none).
// "DEVICE"/"DEFAULT"/"ORIGINAL" say "let the file decide", which on this side is
// exactly not filtering.
static void guardar(char *dest, size_t n, const char *v) {
  if (!v || !*v) { dest[0] = 0; return; }
  if (!strcasecmp(v, "off") || !strcasecmp(v, "device") ||
      !strcasecmp(v, "default") || !strcasecmp(v, "original") ||
      !strcasecmp(v, "system") || !strcmp(v, "*")) { dest[0] = 0; return; }
  snprintf(dest, n, "%s", v);
}

void ling_conta_legenda(const char *v)  { guardar(contaLeg,  sizeof contaLeg,  v); }
void ling_conta_legenda2(const char *v) { guardar(contaLeg2, sizeof contaLeg2, v); }
void ling_conta_audio(const char *v)    { guardar(contaAud,  sizeof contaAud,  v); }
// The LOCAL choice preserves the "*": "Todas" is a decision ("do not filter"), not the
// absence of a decision. Treating both as empty made choosing "Todas" fall back
// to the account's preference — that is, the setting did not obey.
static void guardarLocal(char *dest, size_t n, const char *v) {
  if (v && !strcmp(v, "*")) { snprintf(dest, n, "*"); return; }
  // "~" for the same reason as the "*": it is a DECISION ("this title's original"), and
  // letting the account override it would make the setting not obey.
  if (v && !strcmp(v, "~")) { snprintf(dest, n, "~"); return; }
  guardar(dest, n, v);
}
void ling_local_legenda(const char *v)  { guardarLocal(localLeg, sizeof localLeg, v); }
void ling_local_audio(const char *v)    { guardarLocal(localAud, sizeof localAud, v); }

// This TV's choice beats the account's. Whoever touched the device wanted to touch it HERE, and
// seeing the next sync undo that is the kind of behavior that makes the
// person stop trusting the setting.
// THE ORIGINAL LANGUAGE OF THE TITLE THAT IS OPEN RIGHT NOW.
//
// Who knows this is the TMDB record (extras_idioma_original), and whoever opens the
// title is who notifies. This file does not query anyone on purpose: it is the
// language policy and not the data source — making linguas.c include extras.h
// would tie the language table to the title screen's network request.
static char origAtual[8];
void ling_definir_original(const char *cod) {
  if (!cod || !*cod) { origAtual[0] = 0; return; }
  snprintf(origAtual, sizeof origAtual, "%s", cod);
}
const char *ling_original(void) { return origAtual; }

static const char *emVigor(const char *local, const char *conta) {
  if (!local[0]) return conta;      // no local choice: the account rules
  if (local[0] == '*') return "";   // "Todas": no filter, and the account does not come back
  // "Original": THIS title's language applies. Without it — title opened straight from the
  // home, or TMDB that did not answer — it returns "" and the behavior is the
  // usual: do not switch track. Guessing a language here would be worse than not
  // switching, because the person would have no way of knowing the app chose it.
  if (local[0] == '~') return origAtual;
  return local;
}
const char *ling_legenda(void)  { return emVigor(localLeg, contaLeg); }
// The secondary only exists in the account: the screen offers one choice, not two.
const char *ling_legenda2(void) { return localLeg[0] ? "" : contaLeg2; }
const char *ling_audio(void)    { return emVigor(localAud, contaAud); }

// ------------------------------------------------------------ lista da UI

// THE LIST COVERS THE WHOLE TABLE OF NAMES, not a cut of twelve languages.
//
// The previous cut stopped at "hi" and left out Swedish, Dutch, Polish,
// Turkish, Czech, Greek, Hebrew and more — all with a name in this same table and
// all accepted by ling_casa. The effect is that of the Reddit report: a Swedish
// user opens Settings, does not find "Sueco" to choose, and is stuck with what the
// account brought. There was no technical reason for the cut; the Settings row
// runs through the list with left/right and has no cap of its own (see
// LING_MAX_OPC in ajustes.c, which follows this size).
//
// ORDER: the first three are the languages with the most subtitles published in the catalog
// this app queries, and then comes the rest by name. Sorting everything by name
// would put "Alemão" ahead of "Português" in a thirty-item list navigated
// key by key.
static const char *OPCOES_COD[] = {
  "", "*",
  "pt", "en", "es",
  "de", "ar", "zh", "da", "ko", "fr", "el", "he", "nl", "hi", "hu", "id",
  "it", "ja", "no", "pl", "ro", "ru", "sv", "th", "cs", "tr", "uk", "vi", "fi",
  // "~" = TITLE ORIGINAL. It is not a language: it is "find out which language this
  // movie is in and play that". Who resolves it is ling_definir_original(), called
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
// LING_OPC_ORIGINAL and the audio default silently becomes something else. This
// breaks the build instead of letting it slide.
typedef char nv_checa_indice_original[
  (sizeof OPCOES_COD / sizeof *OPCOES_COD) == LING_OPC_ORIGINAL + 1 ? 1 : -1];
int ling_opcao_n(void) { return (int)(sizeof OPCOES_COD / sizeof *OPCOES_COD); }
const char *ling_opcao_codigo(int i) {
  return (i >= 0 && i < ling_opcao_n()) ? OPCOES_COD[i] : "";
}

// The multiple selection uses the same languages as the single setting, but separates the
// Portuguese variants. The generic code "pt" of an addon without a region is
// kept when any variant is a favorite: there is no way to infer the region.
// 28 languages (indices 2..29) plus pt-PT fit in a positive int (bits 0..28).
static int favoritos = -1;
int ling_favorito_n(void) { return LING_OPC_ORIGINAL - 2 + 1; }
const char *ling_favorito_codigo(int i) {
  if (i == ling_favorito_n() - 1) return "pt-pt";
  if (i == 0) return "pt-br";
  return i > 0 && i < ling_favorito_n() - 1 ? OPCOES_COD[i + 2] : "";
}
void ling_favoritos_definir(int mascara) {
  int valido = (1 << ling_favorito_n()) - 1;
  favoritos = mascara < 0 ? -1 : (mascara & valido);
  if (!favoritos) favoritos = -1;
}
int ling_favoritos_mascara(void) { return favoritos; }
int ling_legenda_visivel(const char *codigo) {
  if (favoritos < 0) return 1;
  if (!codigo || !*codigo) return 0;
  int ptGenerico = !strcasecmp(codigo, "pt") || !strcasecmp(codigo, "por");
  for (int i = 0; i < ling_favorito_n(); i++) {
    const char *fav;
    if (!(favoritos & (1 << i))) continue;
    fav = ling_favorito_codigo(i);
    if (!strncasecmp(fav, "pt-", 3)) {
      if (ptGenerico || !strcasecmp(codigo, fav) ||
          (i == 0 && (!strcasecmp(codigo, "pob") || !strcasecmp(codigo, "ptb") ||
                      !strcasecmp(codigo, "ptbr") || !strcasecmp(codigo, "pt_br") ||
                      !strcasecmp(codigo, "br"))) ||
          (i == ling_favorito_n() - 1 &&
           (!strcasecmp(codigo, "ptpt") || !strcasecmp(codigo, "pt_pt")))) return 1;
    } else if (ling_casa(codigo, fav)) return 1;
  }
  return 0;
}

// ------------------------------------------------------------ legenda automatica

int ling_legenda_auto(const char *pref,
                      const char *const *emb, int nEmb, int embFechado,
                      const char *const *add, int nAdd, int addFechado) {
  int i;
  // With no preference there is nothing to turn on: "no filter" is not "turn on any
  // one". And "none" is the person asking for NONE — turning one on would be disobeying.
  if (!pref || !*pref || !strcasecmp(pref, "none")) return LING_AUTO_NADA;
  // EMBEDDED FIRST: it comes from the file itself, so the timing of the lines matches
  // this cut. The addon's is someone else's file for another release.
  // A track with no tag ("") never matches: ling_casa only accepts everything when the
  // PREFERENCE is empty, and here it is not.
  for (i = 0; i < nEmb; i++)
    if (emb[i] && emb[i][0] && ling_legenda_visivel(emb[i]) && ling_casa(emb[i], pref)) return i;
  // The embedded languages may still arrive (the MKV probe has not come back): jumping
  // to the addon now would swap the file's right subtitle for an outside one.
  if (!embFechado) return LING_AUTO_ESPERA;
  for (i = 0; i < nAdd; i++)
    if (add[i] && add[i][0] && ling_legenda_visivel(add[i]) && ling_casa(add[i], pref)) return nEmb + i;
  return addFechado ? LING_AUTO_NADA : LING_AUTO_ESPERA;
}
