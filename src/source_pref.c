// The source chosen by hand, remembered per title and per profile. See the long note
// in source_pref.h — in particular the matching order (bingeGroup declared by the
// addon, then provider + audio track), why the key cannot be the
// url, and why the preference wins.
#include "source_pref.h"
#include "data.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static SourcePref table[SOURCE_PREF_MAX];
static int nTab;
static int loaded;
static int profile;

// ONE FILE PER PROFILE (fontepref-p<N>.txt), like fileirasui-p<N>.txt in
// rows.c and for the same reason: without the separation, one profile's audio choice
// would rule over the other's playback — which is the defect the separation of the
// rows existed to fix. p0 is "nobody has chosen a profile yet", which is
// the case of whoever has no account.
//
// SOURCE_PREF_PROFILES is how far source_pref_forget sweeps. ACCOUNT_PROFILE_MAX is 8
// today (profiles.h); 16 covers double at no cost — they are data_erase on a file
// that does not exist.
#define SOURCE_PREF_PROFILES 16

static const char *fileOfProfile(void) {
  static char name_str[48];
  snprintf(name_str, sizeof name_str, "fontepref-p%d.txt", profile);
  return name_str;
}

// --- language/audio signature -----------------------------------------------
//
// A FLAG IS TWO LETTERS, and that is why it is decoded instead of
// compared as text. 🇧🇷 is two "regional indicator" characters: U+1F1E7 U+1F1F7, in
// UTF-8 F0 9F 87 A7 and F0 9F 87 B7. The last byte minus 0xA6 gives the ASCII letter.
// Decoding turns the flag into a comparable code ("BR") instead of
// requiring a table of 250 byte sequences.
#define RI_BASE 0xA6

static int flag(const unsigned char *p, char *dst) {
  if (p[0] != 0xF0 || p[1] != 0x9F || p[2] != 0x87) return 0;
  if (p[3] < 0xA6 || p[3] > 0xBF) return 0;
  if (p[4] != 0xF0 || p[5] != 0x9F || p[6] != 0x87) return 0;
  if (p[7] < 0xA6 || p[7] > 0xBF) return 0;
  dst[0] = (char)('A' + (p[3] - RI_BASE));
  dst[1] = (char)('A' + (p[7] - RI_BASE));
  dst[2] = 0;
  return 1;
}

// WRITTEN TERMS. The list is short on purpose: each extra entry is a
// chance for two sources that were equal to stop matching because of a
// word that only one of them carries. The marks that addons actually write in
// `name`/`description` and that a person would notice swapped go in.
//
// "dublado" becomes DUB and not POR: dublado says that a dub EXISTS, not in what
// language. "nacional", in Portuguese release jargon, says the language.
//
// ALL WITHOUT ACCENTS on purpose: the source text goes through normalize() first,
// which lowers "Portugues"/"Português"/"PORTUGUÊS" to a single form. Without that, the
// same source advertised with and without an accent in two episodes would generate two different
// signatures and the match would fail with nobody understanding why.
static const struct { const char *term; const char *cod; } TERMS[] = {
  { "dual audio",  "DUAL" }, { "dual-audio", "DUAL" }, { "dualaudio", "DUAL" },
  { "multi audio", "MULTI" }, { "multi-audio", "MULTI" }, { "multiaudio", "MULTI" },
  { "multi-subs",  "MULTI" },
  { "dublado",     "DUB"  }, { "dublagem",  "DUB" }, { "dubbed", "DUB" },
  { "nacional",    "POR"  },
  { "portuguese",  "POR"  }, { "portugues", "POR" },
  { "brazilian",   "POR"  }, { "brasileiro", "POR" },
  { "pt-br",       "POR"  }, { "ptbr", "POR" }, { "pt_br", "POR" },
  { "english",     "ENG"  }, { "ingles", "ENG" },
  { "spanish",     "SPA"  }, { "espanol", "SPA" },
  { "latino",      "SPA"  }, { "castellano", "SPA" },
  { "french",      "FRA"  }, { "frances", "FRA" }, { "francais", "FRA" },
  { "german",      "GER"  }, { "deutsch", "GER" }, { "alemao", "GER" },
  { "italian",     "ITA"  }, { "italiano", "ITA" },
  { "japanese",    "JPN"  }, { "japones", "JPN" },
  { "korean",      "KOR"  }, { "coreano", "KOR" },
  { "hindi",       "HIN"  }, { "tamil", "TAM" }, { "telugu", "TEL" },
  { "russian",     "RUS"  }, { "russo", "RUS" },
  { "legendado",   "LEG"  }, { "subbed", "LEG" }
};
#define N_TERMS ((int)(sizeof TERMS / sizeof *TERMS))

// LOWERCASE AND WITHOUT ACCENTS. Addons write the same thing three ways
// ("Dual Audio", "DUAL AUDIO", "Dual Áudio") and what the signature needs is for
// the three to become the same text. Only the Latin range of UTF-8 (0xC3 0x80..0xBF) is
// lowered: it is where the accents of Portuguese, Spanish and French live. The
// rest of the bytes pass through intact — including the flags, which are 0xF0 and do not
// fall in this range.
static void normalize(const char *src, char *dst, size_t size) {
  static const char *BASE = "aaaaaaaceeeeiiiidnooooo*ouuuuy";  /* C0..DE */
  size_t k = 0;
  if (!size) return;
  for (; src && *src && k + 1 < size; src++) {
    unsigned char c = (unsigned char)*src;
    if (c == 0xC3 && (unsigned char)src[1] >= 0x80 && (unsigned char)src[1] <= 0xBE) {
      unsigned char d = (unsigned char)src[1];
      // 0x80..0x9E is the uppercase half, 0xA0..0xBE the lowercase: the same
      // index serves both.
      unsigned idx = (d >= 0xA0 ? d - 0xA0 : d - 0x80);
      if (idx < 30) { dst[k++] = BASE[idx]; src++; continue; }
    }
    dst[k++] = (char)tolower(c);
  }
  dst[k] = 0;
}

// Isolated token, the same discipline as stream_parse.c: "dub" must not match
// inside "Dubai", and "leg" must not match inside "legacy". The boundary is
// ASCII alphanumeric.
static int tokenEm(const char *s, const char *t) {
  size_t n = strlen(t);
  const char *p;
  for (p = s; *p; p++)
    if ((p == s || !isalnum((unsigned char)p[-1])) &&
        !strncmp(p, t, n) && !isalnum((unsigned char)p[n])) return 1;
  return 0;
}

#define TRACK_BRANDS 10

static int alreadyHas(char brands[][6], int n, const char *cod) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(brands[i], cod)) return 1;
  return 0;
}

void source_pref_track(const Stream *s, char *dst, unsigned size) {
  char text[6000];
  char brands[TRACK_BRANDS][6];
  int n = 0, i, j, len;
  unsigned k = 0;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!s) return;
  // LABEL + DESCRIPTION + FILE, in this order, because each addon writes the
  // language in a different place: Torrentio sends the flags in `title` (which becomes
  // description), AIOStreams writes "Dual Audio" in `name`, and some groups only
  // leave the mark in the file name.
  { char raw[6000];
    snprintf(raw, sizeof raw, "%s %s %s", s->label2, s->description, s->file);
    normalize(raw, text, sizeof text); }
  len = (int)strlen(text);

  for (i = 0; i < len && n < TRACK_BRANDS; i++) {
    char cod[4];
    // 8 bytes ahead: flag() reads the whole pair. Without this guard it would read
    // past the NUL on the last flag of the string. The length is measured ONCE:
    // strlen inside the loop on a 6 KB text is quadratic work in a
    // function called per source of the list.
    if ((unsigned char)text[i] == 0xF0 && i + 8 <= len &&
        flag((const unsigned char *)text + i, cod)) {
      if (!alreadyHas(brands, n, cod)) snprintf(brands[n++], 6, "%s", cod);
      i += 7;
    }
  }
  for (j = 0; j < N_TERMS && n < TRACK_BRANDS; j++)
    if (tokenEm(text, TERMS[j].term) && !alreadyHas(brands, n, TERMS[j].cod))
      snprintf(brands[n++], 6, "%s", TERMS[j].cod);

  // SORTED: the signature must be the same when the marks arrive in a different
  // order, and they do — the same group writes "🇧🇷 / 🇺🇸" in one episode and
  // "🇺🇸 / 🇧🇷" in the next. Insertion, because there are at most ten.
  for (i = 1; i < n; i++) {
    char tmp[6];
    snprintf(tmp, sizeof tmp, "%s", brands[i]);
    for (j = i; j > 0 && strcmp(brands[j - 1], tmp) > 0; j--)
      snprintf(brands[j], 6, "%s", brands[j - 1]);
    snprintf(brands[j], 6, "%s", tmp);
  }
  for (i = 0; i < n && k + 1 < size; i++)
    k += (unsigned)snprintf(dst + k, size - k, "%s%s", i ? "+" : "", brands[i]);
}

// A flag is a country, and a card names languages.
static const char *langOfCountry(const char *c) {
  static const char *MAP[][2] = {
    { "GB", "en" }, { "US", "en" }, { "AU", "en" }, { "CA", "en" }, { "IT", "it" }, { "FR", "fr" }, { "DE", "de" },
    { "AT", "de" }, { "ES", "es" }, { "MX", "es" }, { "AR", "es" }, { "BR", "pob" }, { "PT", "pt" }, { "RU", "ru" },
    { "JP", "ja" }, { "KR", "ko" }, { "CN", "zh" }, { "TW", "zh" }, { "HK", "zh" }, { "IN", "hi" }, { "PL", "pl" },
    { "NL", "nl" }, { "SE", "sv" }, { "NO", "no" }, { "DK", "da" }, { "FI", "fi" }, { "TR", "tr" }, { "UA", "uk" },
    { "CZ", "cs" }, { "HU", "hu" }, { "GR", "el" }, { "RO", "ro" }, { "TH", "th" }, { "VN", "vi" }, { "IL", "he" },
    { "SA", "ar" }, { "ID", "id" } };
  for (size_t i = 0; i < sizeof MAP / sizeof *MAP; i++) if (!strcmp(c, MAP[i][0])) return MAP[i][1];
  return NULL;
}
// Where the title ends in a release name: behind the last year, or behind "s01e02".
static const char *afterTitle(const char *s) {
  const char *at = NULL;
  for (const char *p = s; *p; p++) {
    if (p > s && isalnum((unsigned char)p[-1])) continue;
    if (((p[0] == '1' && p[1] == '9') || (p[0] == '2' && p[1] == '0')) && isdigit((unsigned char)p[2]) &&
        isdigit((unsigned char)p[3]) && !isalnum((unsigned char)p[4])) at = p + 4;
    if (p[0] == 's' && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2])) { at = p + 3; break; }
  }
  return at;
}
static int languagesOf(const Stream *s, char cod[][6], int max, int *many, int all) {
  char raw[6000], text[6000];
  int n = 0, len;
  const char *tail;
  *many = 0;
  snprintf(raw, sizeof raw, "%s %s %s", s->label2, s->description, s->file);
  normalize(raw, text, sizeof text);
  len = (int)strlen(text);
  for (int i = 0; i + 8 <= len && n < max; i++) {
    char c[4];
    const char *l;
    if ((unsigned char)text[i] != 0xF0 || !flag((const unsigned char *)text + i, c)) continue;
    if ((l = langOfCountry(c)) != NULL && !alreadyHas(cod, n, l)) snprintf(cod[n++], 6, "%s", l);
    i += 7;
  }
  for (int j = 0; j < N_TERMS; j++) {
    int dual = !strcmp(TERMS[j].cod, "DUAL");
    if ((dual || (!strcmp(TERMS[j].cod, "MULTI") && strcmp(TERMS[j].term, "multi-subs"))) && tokenEm(text, TERMS[j].term))
      if (!*many || !dual) *many = dual ? 2 : 1;
  }
  if (n && !all) return n;
  snprintf(raw, sizeof raw, "%.*s", (int)strcspn(s->file[0] ? s->file : s->description, "\n"), s->file[0] ? s->file : s->description);
  normalize(raw, text, sizeof text);
  if ((tail = afterTitle(text)) == NULL) return n;
  if (!*many && tokenEm(tail, "multi")) *many = 1;
  for (int j = 0; j < N_TERMS && n < max; j++) {
    const char *k = TERMS[j].cod;
    char abbr[6];
    normalize(k, abbr, sizeof abbr);                  // "ITA.ENG" says it too
    if (!strcmp(k, "DUAL") || !strcmp(k, "MULTI") || !strcmp(k, "DUB") || !strcmp(k, "LEG")) continue;
    if ((tokenEm(tail, TERMS[j].term) || tokenEm(tail, abbr)) && !alreadyHas(cod, n, k)) snprintf(cod[n++], 6, "%s", k);
  }
  return n;
}
int source_languages(const Stream *s, char cod[][6], int max, int *many) { return languagesOf(s, cod, max, many, 0); }
int source_languages_all(const Stream *s, char cod[][6], int max, int *many) { return languagesOf(s, cod, max, many, 1); }

// --- tabela -----------------------------------------------------------------

void source_pref_id_base(const char *id, char *dst, unsigned size) {
  if (!dst || !size) return;
  dst[0] = 0;
  if (!id) return;
  snprintf(dst, size, "%.*s", (int)strcspn(id, ":"), id);
}

static int find(const char *base) {
  int i;
  if (!base || !base[0]) return -1;
  for (i = 0; i < nTab; i++) if (!strcmp(table[i].id, base)) return i;
  return -1;
}

// Strips TAB and control characters. Torrentio's label is "Torrentio\n1080p" — with the
// line break inside, the one-line-per-title file would become two and the next
// read would lose half the table in silence.
static void clear(char *s) {
  for (; *s; s++) if ((unsigned char)*s < 32) *s = ' ';
}

static char *field(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// The bingeGroup WENT AT THE END OF THE LINE, after the label, and not in the middle.
//
// The 1.0.55 file has six fields. Wedging the seventh in before the label would make
// reading the already-existing file land the LABEL inside the bingeGroup —
// silently, because a missing field becomes empty and the line stays
// valid. At the end, the old file reads exactly the same and just has no bingeGroup, which is
// the truth: 1.0.55 did not know what that was.
//
// The label stops being "the field that may contain anything" and is now
// separated by TAB like the others. It can: clear() already replaces EVERY byte below
// 32 with a space before writing, and TAB is one of them. The last field is now the
// bingeGroup, which goes through the same clear().
static void write_out(void) {
  size_t cap = (size_t)SOURCE_PREF_MAX * 560u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio fontes v1\n");
  for (i = 0; i < nTab && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%lld\t%d\t%s\t%s\t%s\t%s\n",
                          table[i].id, table[i].whenS, table[i].height_px,
                          table[i].track, table[i].provider, table[i].label2,
                          table[i].bingeGroup);
  data_write(fileOfProfile(), buf);
  free(buf);
}

void source_pref_start(void) {
  char *b, *line, *next;
  if (loaded) return;
  loaded = 1;
  nTab = 0;
  b = data_read(fileOfProfile());
  if (!b) return;
  for (line = b; line && *line && nTab < SOURCE_PREF_MAX; line = next) {
    char *p, *id, *when, *height_px, *track, *provider, *label2, *binge;
    char *end_pos = strchr(line, '\n');
    next = end_pos ? end_pos + 1 : NULL;
    if (end_pos) *end_pos = 0;
    if (line[0] == '#' || !line[0]) continue;
    p = line;
    id       = field(&p);
    when   = field(&p);
    height_px   = field(&p);
    track   = field(&p);
    provider = field(&p);
    label2   = field(&p);
    // The bingeGroup IS THE LAST field, like the title in salvos.txt: being the
    // last it needs no separator after it. A missing field becomes empty
    // and the line stays valid — which is exactly what happens when reading the
    // six-field file written by 1.0.55, and is right: that version
    // read no bingeGroup at all.
    binge = p ? p : (char *)"";
    if (strncmp(id, "tt", 2)) continue;
    if (!provider[0]) continue;      // with no provider the line matches nothing
    { SourcePref *f = &table[nTab++];
      memset(f, 0, sizeof *f);
      snprintf(f->id, sizeof f->id, "%s", id);
      snprintf(f->track, sizeof f->track, "%s", track);
      snprintf(f->provider, sizeof f->provider, "%s", provider);
      snprintf(f->label2, sizeof f->label2, "%s", label2);
      snprintf(f->bingeGroup, sizeof f->bingeGroup, "%s", binge);
      f->whenS = atoll(when);
      f->height_px = atoi(height_px); }
  }
  free(b);
  printf("[source] %d source preference(s) in profile %d\n", nTab, profile);
  fflush(stdout);
}

void source_pref_set_profile(int p) {
  if (p < 0) p = 0;
  if (p == profile && loaded) return;
  profile = p;
  nTab = 0;
  loaded = 0;
}

void source_pref_forget(void) {
  int p;
  // DELETES THE FILE OF ALL PROFILES, and not only the current profile's. When
  // signing out of the account the profiles go away with it (profiles_forget), so a
  // profile-3 file left behind would be read by the next person who
  // ended up as profile 3 of their account.
  for (p = 0; p <= SOURCE_PREF_PROFILES; p++) {
    char name_str[48];
    snprintf(name_str, sizeof name_str, "fontepref-p%d.txt", p);
    data_erase(name_str);
  }
  nTab = 0;
  loaded = 1;   // we already know what is on disk: nothing
}

// EXPIRED? See SOURCE_PREF_VALIDITY_S in source_pref.h for the deadline and the why.
// Here are the two edges, which are the ones that bite on a TV:
//
//   whenS <= 0  valid forever. A row without a stamp is a row that came from
//                 a file that did not have the column, or from an atoll that failed.
//                 Treating a missing date as "very old" would erase everyone's
//                 choice on the first startup of the next version — the
//                 wrong side to err on.
//   agora < whenS  (preference "from the future") ALSO valid. The web app refuses
//                 that case; here it does not, on purpose: this TV starts up with the
//                 wrong clock and only gets it right when the network comes up, so "from
//                 the future" is the NORMAL state of the first seconds of use. One
//                 preference honored too many costs one source; expiring the whole
//                 table every time the plug is pulled from the wall costs the feature.
static int won(const SourcePref *f) {
  long long now = (long long)time(NULL);
  if (!f || f->whenS <= 0) return 0;
  if (now <= f->whenS) return 0;
  return now - f->whenS > SOURCE_PREF_VALIDITY_S;
}

const SourcePref *source_pref_of_title(const char *id) {
  char base[24];
  int k;
  if (!loaded) source_pref_start();
  source_pref_id_base(id, base, sizeof base);
  k = find(base);
  if (k < 0) return NULL;
  if (won(&table[k])) {
    // Does not erase and does not write: see the note in source_pref.h. The row dies on its own
    // at the next choice (rewrite) or when the table fills up (the oldest
    // goes first, and an expired one is old by definition).
    printf("[source] preference for %s expired (%lld days); asking again\n",
           table[k].id,
           ((long long)time(NULL) - table[k].whenS) / (24LL * 3600LL));
    fflush(stdout);
    return NULL;
  }
  return &table[k];
}

int source_pref_has(const char *id) { return source_pref_of_title(id) != NULL; }

int source_pref_drop(const char *id) {
  char base[24];
  int k;
  if (!loaded) source_pref_start();
  source_pref_id_base(id, base, sizeof base);
  if (!base[0] || (k = find(base)) < 0) return 0;
  memmove(&table[k], &table[k + 1], sizeof table[0] * (size_t)(nTab - k - 1));
  nTab--;
  write_out();
  return 1;
}

int source_pref_store(const char *id, const Stream *s) {
  char base[24];
  int k;
  SourcePref new_one;
  if (!s || !s->provider[0]) return 0;
  // Load on demand, for the same reason as saved_set: writing over
  // a table that was not read would ERASE the whole file.
  if (!loaded) source_pref_start();
  source_pref_id_base(id, base, sizeof base);
  if (!base[0]) return 0;

  memset(&new_one, 0, sizeof new_one);
  snprintf(new_one.id, sizeof new_one.id, "%s", base);
  snprintf(new_one.provider, sizeof new_one.provider, "%s", s->provider);
  snprintf(new_one.label2, sizeof new_one.label2, "%s", s->label2);
  snprintf(new_one.bingeGroup, sizeof new_one.bingeGroup, "%s", s->bingeGroup);
  source_pref_track(s, new_one.track, sizeof new_one.track);
  new_one.height_px = s->height_px;
  new_one.whenS = (long long)time(NULL);
  clear(new_one.provider);
  clear(new_one.label2);
  clear(new_one.track);
  clear(new_one.bingeGroup);

  k = find(base);
  if (k < 0) {
    if (nTab >= SOURCE_PREF_MAX) {
      // Full: the oldest goes. Never fail to store — the alternative is
      // a table that stops learning at title 200 and nobody finds out.
      int i, old = 0;
      for (i = 1; i < nTab; i++)
        if (table[i].whenS < table[old].whenS) old = i;
      k = old;
    } else {
      k = nTab++;
    }
  } else if (!strcmp(table[k].provider, new_one.provider) &&
             !strcmp(table[k].track, new_one.track) &&
             !strcmp(table[k].bingeGroup, new_one.bingeGroup) &&
             !strcmp(table[k].label2, new_one.label2) &&
             table[k].height_px == new_one.height_px &&
             !won(&table[k])) {
    // The same choice again: do not rewrite the file over a timestamp.
    // EXCEPT when it expired — then the stamp IS the news, and without rewriting the
    // person would re-choose the same source on every open until the end of time.
    return 0;
  }
  table[k] = new_one;
  write_out();
  printf("[source] preference for %s: %s / %s / binge=%s\n", base, new_one.provider,
         new_one.track[0] ? new_one.track : "(no language tag)",
         new_one.bingeGroup[0] ? new_one.bingeGroup : "(the addon didn't declare)");
  fflush(stdout);
  return 1;
}

// TIEBREAK, the same in both layers. Several sources may share the same
// bingeGroup (the addon groups by service/quality, not by file), and several
// may share provider + track. Equal resolution is worth 2, equal label is worth 4
// — the label is the strongest signal because it is the text the person read on the sheet
// when they chose.
static int rating(const Stream *s, const SourcePref *p) {
  int n = 0;
  if (s->height_px == p->height_px) n += 2;
  if (!strcmp(s->label2, p->label2)) n += 4;
  return n;
}

// LAYER 1: the bingeGroup the addon declared. No provider in the condition, as
// in the web app (a `find` by bingeGroup and nothing else): the field IS ALREADY the
// declaration of source identity, and requiring a provider on top would only create a new way
// of not matching.
static int byBinge(const SourcePref *p) {
  int i, best = -1, bestRating = -1, total = stream_n();
  if (!p->bingeGroup[0]) return -1;
  for (i = 0; i < total; i++) {
    const Stream *s = stream_item(i);
    int n;
    if (!s || !s->bingeGroup[0]) continue;
    if (strcmp(s->bingeGroup, p->bingeGroup)) continue;
    n = rating(s, p);
    // `>` and not `>=`, the same discipline as stream_auto: on a tie
    // the FIRST of the list stays, which is the order the addon returned.
    if (n > bestRating) { bestRating = n; best = i; }
  }
  return best;
}

// LAYER 2: the 1.0.55 heuristic, intact. It serves the addons that do not
// send bingeGroup — which are many — and the episode in which the addon CHANGED the
// grouping label.
// Does today's track `t` CONTAIN all the remembered marks? "BR+DUB" contains
// "DUB"; "" contains nothing and is contained by everything.
static int containsBrands(const char *t, const char *remembered) {
  const char *p = remembered;
  while (*p) {
    const char *f = strchr(p, '+');
    size_t n = f ? (size_t)(f - p) : strlen(p);
    const char *q = t;
    int found = 0;
    while (*q) {
      const char *g = strchr(q, '+');
      size_t m = g ? (size_t)(g - q) : strlen(q);
      if (m == n && !strncmp(q, p, n)) { found = 1; break; }
      if (!g) break;
      q = g + 1;
    }
    if (!found) return 0;
    if (!f) break;
    p = f + 1;
  }
  return 1;
}

static int byTrack(const SourcePref *p) {
  int i, best = -1, bestRating = -1, total = stream_n(), step;
  // TWO PASSES. 1: provider AND track equal (the strict match of
  // always). 2: same provider and today's track CONTAINS the remembered
  // marks — the next episode from the same addon usually comes with one more mark
  // in the label ("Dual Audio" today, "BR DUB" tomorrow), and the strict one
  // failed; with "choose the source on playback" turned on that reopened the sheet
  // on Resume (rawldon, #72 in rc1: "sometimes pressing Resume opens the
  // source list"). The rule in source_pref.h still holds: no remembered mark
  // disappears — whoever chose DUB does not fall on an ORIGINAL.
  for (step = 0; step < 2 && best < 0; step++) {
    for (i = 0; i < total; i++) {
      const Stream *s = stream_item(i);
      char t[SOURCE_PREF_TRACK];
      int n;
      if (!s || !s->provider[0]) continue;
      if (strcasecmp(s->provider, p->provider)) continue;
      source_pref_track(s, t, sizeof t);
      if (step == 0 ? strcmp(t, p->track) != 0 : !containsBrands(t, p->track)) continue;
      n = rating(s, p);
      if (n > bestRating) { bestRating = n; best = i; }
    }
    if (best >= 0 && step == 1) {
      printf("[source] preferred for %s matched by provider with an approximate track\n", p->id);
      fflush(stdout);
    }
  }
  return best;
}

int source_pref_choose(const char *id) {
  const SourcePref *p = source_pref_of_title(id);
  int best;
  if (!p) return -1;

  best = byBinge(p);
  if (best >= 0) {
    printf("[source] preferred for %s at position %d by bingeGroup (%s)\n",
           p->id, best, p->bingeGroup);
    fflush(stdout);
    return best;
  }
  // A STORED BINGEGROUP THAT DID NOT MATCH DOES NOT END THE SEARCH. The web app has a
  // mode (`bingeGroupOnly`) in which failure opens the sheet; here there is no such
  // mode, and falling back to the heuristic is right: an addon that switches debrid
  // service switches the whole bingeGroup without changing any source.
  best = byTrack(p);

  if (best >= 0)
    printf("[source] preferred for %s at position %d (%s)\n", p->id, best,
           p->track[0] ? p->track : "no language tag");
  else
    printf("[source] preferred for %s (%s / %s) isn't in today's list, going auto\n",
           p->id, p->provider, p->track[0] ? p->track : "no tag");
  fflush(stdout);
  return best;
}
