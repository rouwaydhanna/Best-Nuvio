#include "sub_case.h"
#include "sub_case_words.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WORD_MAX 40
#define PAUSE_SECONDS 4.0   // a longer silence ends the sentence, whatever its last mark

/* " word word ": is `w` one of them? */
static int in(const char *list, const char *w) {
  size_t n = strlen(w);
  if (!list || !n) return 0;
  for (const char *p = list; (p = strstr(p, w)); p++)
    if (p > list && p[-1] == ' ' && p[n] == ' ') return 1;
  return 0;
}
static const char TITLES[] = " mr mrs ms dr prof ";
static const char SHORT[] = " mr mrs ms dr prof st vs jr sr ";
/* Family words are names when they stand for the person ("Thanks, Mom"), and not after
 * these ("my mom"). */
static const char FAMILY[] = " mom dad mommy daddy grandma grandpa ";
static const char OWNERS[] = " my your his her our their its a an the this that whose no any every some "
  "new old other another one good best great real bad single proud soccer step cool and or of 's many two "
  "more like fun stay-at-home dead poor worst first being little hot ";
/* Capitals in front of a name ("Uncle Mitch", "Officer Brown"), plain otherwise. */
static const char RANKS[] = " uncle aunt auntie detective agent officer captain sergeant lieutenant colonel major general "
  "doctor professor judge senator governor mayor president king queen prince princess lord lady sir father sister "
  "brother mother nurse chef coach principal grandpa grandma ";
/* First words of places and days that are plain words on their own. */
static const struct { const char *first, *second; } PAIRS[] = {
  {"new"," york jersey orleans zealand england mexico hampshire delhi year's yorker yorkers "},
  {"united"," states kingdom nations airlines "}, {"north"," carolina dakota korea america africa pole korean "},
  {"south"," carolina dakota korea america africa korean "}, {"west"," virginia coast "}, {"east"," coast "},
  {"white"," house "}, {"wall"," street "}, {"supreme"," court "}, {"super"," bowl "}, {"star"," wars trek "},
  {"middle"," east "}, {"hong"," kong "}, {"san"," francisco diego antonio jose "}, {"santa"," claus monica barbara fe "},
  {"los"," angeles "}, {"las"," vegas "}, {"salt"," lake "}, {"great"," britain "}, {"christmas"," eve day "},
  {"mother's"," day "}, {"father's"," day "}, {"valentine's"," day "}, {"year's"," eve day "},
  {"beverly"," hills "}, {"central"," park "}, {"times"," square "}, {"harry"," potter "},
};
/* The usual words of an English sentence that are not usual anywhere else. */
static const char ENGLISH[] = " the you and what that this have your with it's don't i'm of are was for we "
  "you're that's know not just but ";
/* Names that are more often plain words: they only get a capital where somebody is called. */
static const char SOFT[] = " will may hope drew rich guy chance win art summer mark chase faith rob ";
/* Words of a role that are not a name. */
static const char ROLE_WORDS[] = " the and for man men woman women boy girl kid kids child baby teen teenage young old older "
  "little big himself herself self voice uncredited archive footage guest host narrator announcer reporter anchor "
  "news waiter waitress bartender barista server hostess customer client patron cashier clerk salesman saleswoman "
  "salesperson manager owner boss worker employee doctor nurse surgeon patient paramedic dentist therapist teacher "
  "principal student coach professor officer cop police detective sergeant captain lieutenant agent guard security "
  "soldier general colonel private judge lawyer attorney bailiff juror driver cab taxi pilot flight attendant "
  "passenger neighbor friend mother father mom dad brother sister son daughter wife husband uncle aunt cousin "
  "grandma grandpa bride groom priest pastor minister reverend rabbi father nun king queen prince princess lord lady "
  "sir madam miss chef cook maid butler gardener plumber delivery mailman handyman thief robber gangster thug "
  "party guests crowd person people guy dude lady gentleman first second third one two three with from dancer singer "
  "actor actress model producer director assistant secretary receptionist concierge bellhop hotel store shop bar "
  "restaurant radio phone photographer realtor instructor trainer referee umpire player team angry drunk sexy hot "
  "tall fat bald pretty creepy homeless black white red blue green asian female male various additional "
  "you are not can all out her his him she they who how why has had was get got see let say now day way new "
  "our any too use its did yes yet own put run ran ask end far few off per set sit try ago ";

/* ---- letters: ASCII and the accents of Latin-1, both cases with as many bytes ---- */
static int letterAt(const char *s) {   // its bytes, 0 = not a letter
  const unsigned char *p = (const unsigned char *)s;
  if ((*p | 32) >= 'a' && (*p | 32) <= 'z') return 1;
  return *p == 0xc3 && p[1] >= 0x80 && p[1] <= 0xbf && p[1] != 0x97 && p[1] != 0xb7 ? 2 : 0;
}
static int isUpper(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  return *p == 0xc3 ? p[1] < 0x9f : *p >= 'A' && *p <= 'Z';
}
static void toLower(char *s) { if (isUpper(s)) { if ((unsigned char)*s == 0xc3) s[1] += 32; else *s += 32; } }
static void toUpper(char *s) {
  if (!letterAt(s) || isUpper(s)) return;
  if ((unsigned char)*s != 0xc3) *s -= 32;
  else if ((unsigned char)s[1] != 0x9f && (unsigned char)s[1] != 0xbf) s[1] -= 32;   // not ß and ÿ
}
static int apostrophe(const char *s) { return *s == '\'' ? 1 : !strncmp(s, "\xe2\x80\x99", 3) ? 3 : 0; }
/* The end of the word at `s`: letters, with apostrophes only between them. */
static char *wordEnd(char *s) {
  int k;
  for (;;) {
    while ((k = letterAt(s))) s += k;
    if (!(k = apostrophe(s)) || !letterAt(s + k)) return s;
    s += k;
  }
}
/* The word in small letters with a plain apostrophe; 0 when it does not fit. */
static int keyOf(const char *s, const char *e, char *key) {
  size_t n = 0;
  while (s < e) {
    int a = apostrophe(s), k = a ? a : letterAt(s);
    if (n + 3 > WORD_MAX) return 0;
    if (a) key[n++] = '\'';
    else { memcpy(key + n, s, (size_t)k); toLower(key + n); n += (size_t)k; }
    s += k;
  }
  key[n] = 0;
  return 1;
}
/* What is not text: {codes} of ASS and its \N, \n and \h. Bytes to jump, 0 = text. */
static int codeAt(const char *s, int ass, int *newLine) {
  if (!ass) return 0;
  if (*s == '{') { const char *e = strchr(s, '}'); return e ? (int)(e + 1 - s) : 0; }
  if (*s == '\\' && (s[1] == 'N' || s[1] == 'n' || s[1] == 'h')) { if (s[1] != 'h') *newLine = 1; return 2; }
  return 0;
}

void sub_case_count(SubCaseCount *c, const char *text, int ass) {
  int inside = 0, k, line = 0;
  for (char *s = (char *)text; *s;) {
    if ((k = codeAt(s, ass, &line))) { s += k; continue; }
    /* "[laughs]" may be in small letters in a track that shouts everything else. */
    if (*s == '[' || *s == '(') inside = 1;
    else if (*s == ']' || *s == ')') inside = 0;
    if (!letterAt(s)) { s++; continue; }
    char *e = wordEnd(s), key[WORD_MAX];
    if (!inside) {
      for (char *p = s; p < e; p += (k = letterAt(p)) ? k : 1)
        if (letterAt(p)) { if (isUpper(p)) c->upper++; else c->lower++; }
      c->words++;
      if (keyOf(s, e, key) && in(ENGLISH, key)) c->english++;
    }
    s = e;
  }
}
int sub_case_all_caps(const SubCaseCount *c) {
  return c->words >= 12 && c->upper >= 5 * c->lower && c->english * 100 >= c->words * 9;
}

static int byWord(const void *a, const void *b) { return strcasecmp(a, *(const char *const *)b); }
static const char *spelt(const char *key) {
  const char *const *w = bsearch(key, WORDS, sizeof WORDS / sizeof *WORDS, sizeof *WORDS, byWord);
  return w ? *w : NULL;
}
static int listed(const char *key) {
  return bsearch(key, PLAIN, sizeof PLAIN / sizeof *PLAIN, sizeof *PLAIN, byWord) != NULL;
}
/* Is it a plain word? The list has roots; these endings and beginnings come off. The same
 * as stem() in tools/subtitles/make-words.py, which leaves out what this finds. */
static const char *const ENDS[][2] = {
  {"s",""},{"es",""},{"ies","y"},{"ied","y"},{"ier","y"},{"iest","y"},{"ily","y"},{"ed",""},{"ed","e"},{"ing",""},
  {"ing","e"},{"in",""},{"in","e"},{"er",""},{"er","e"},{"ers",""},{"ers","e"},{"est",""},{"est","e"},{"ly",""},
  {"ness",""},{"able",""},{"able","e"},{"ment",""},{"y",""},{"ion",""},{"ion","e"},{"ise","ize"},{"ised","ize"},
  {"ising","ize"},{"our","or"},{"ours","ors"},{"",""},
};
static const char *const STARTS[] = { "un", "re", "dis", "in", "mis", "pre", "non", "over", "out", "hyper", "super", "under", "anti" };
static int plain(const char *key) {
  size_t n = strlen(key);
  if (listed(key)) return 1;
  for (size_t i = 0; i < sizeof ENDS / sizeof *ENDS; i++) {
    size_t m = strlen(ENDS[i][0]);
    char root[WORD_MAX + 4];
    if (n < m + 3 || strcmp(key + n - m, ENDS[i][0])) continue;
    snprintf(root, sizeof root, "%.*s%s", (int)(n - m), key, ENDS[i][1]);
    if (m && listed(root)) return 1;
    for (size_t j = 0; j < sizeof STARTS / sizeof *STARTS; j++) {
      size_t b = strlen(STARTS[j]);
      if (!strncmp(root, STARTS[j], b) && strlen(root) > b + 2 && listed(root + b)) return 1;
    }
    /* "running": the doubled letter goes too. */
    size_t r = strlen(root);
    if (m && r > 3 && root[r - 1] == root[r - 2]) { root[r - 1] = 0; if (listed(root)) return 1; }
  }
  return 0;
}
/* A word no list knows is somebody or somewhere (Pritchett, Encino), unless it is a
 * noise ("AAARGH"), half a word ("ADDIC-") or has an accent (another language). */
static int stranger(const char *key, const char *s, const char *e, const char *text) {
  if (strlen(key) < 4 || strchr(key, '\'') || *e == '-' || (s > text && s[-1] == '-') || !strpbrk(key, "aeiouy")) return 0;
  for (const char *p = key; *p; p++)
    if ((unsigned char)*p >= 0x80 || (*p == p[1] && *p == p[2])) return 0;
  return !plain(key);
}
/* "PHIL:" or "MAN ON TV:" at the start of a line: who speaks, and then a sentence begins. */
static int speaker(const char *s) {
  int words = 1;
  for (int n = 0; n < 30; n++, s++) {
    if (*s == ':') return s[1] == ' ' || s[1] == '\n' || !s[1];
    if (*s == ' ' && ++words > 3) return 0;
    if (!*s || !(letterAt(s) || isdigit((unsigned char)*s) || strchr(" .#'", *s) || (unsigned char)*s >= 0x80)) return 0;
  }
  return 0;
}
/* A letter spelt with dots, as in F.B.I. */
static int dotted(const char *text, const char *s, const char *e) {
  return (*e == '.' && letterAt(e + 1) && !letterAt(e + 1 + letterAt(e + 1))) ||
         (*e == '.' && s - text >= 2 && s[-1] == '.' && letterAt(s - 2));
}

void sub_case_fix(SubCaseState *st, char *text, int ass, double start, double end, const char *names) {
  int fresh = !st->going || start - st->end > PAUSE_SECONDS || start < st->end - 60;
  int lineStart = 1, begin = 1, kept = 0, sayer = 0, k;
  char last = 0;   // the last mark or letter that is not a space
  for (char *s = text; *s;) {
    int line = 0;
    if ((k = codeAt(s, ass, &line))) { s += k; if (line) { lineStart = 1; } continue; }
    if (*s == '\n') { lineStart = 1; s++; continue; }
    if (*s == ' ') { s++; continue; }
    if (letterAt(s)) {
      char *e = wordEnd(s), key[WORD_MAX], base[WORD_MAX];
      int up = 0, down = 0;
      if (lineStart) { sayer = speaker(s); if (sayer) fresh = 1; }
      for (char *p = s; p < e; p += (k = letterAt(p)) ? k : 1)
        if (letterAt(p)) { if (isUpper(p)) up++; else down++; }
      /* Already written as people do, or too long to be a word. */
      if ((down && up < 2) || !keyOf(s, e, key)) {
        snprintf(st->before, sizeof st->before, "%s", "?");
      } else {
        int one = letterAt(s) == e - s, digit = s > text && isdigit((unsigned char)s[-1]);
        const char *form = NULL, *tail = "";
        char next[WORD_MAX] = "";
        char *q = e;
        for (char *p = s; p < e; p += (k = letterAt(p)) ? k : 1) if (letterAt(p)) toLower(p);
        strcpy(base, key);
        { char *a = strrchr(base, '\'');
          if (a && (!strcmp(a, "'s") || !strcmp(a, "'ll") || !strcmp(a, "'d") || !strcmp(a, "'ve") || !strcmp(a, "'re"))) {
            *a = 0; tail = key + (a - base); } }
        while (*q == ' ' || *q == '\n') q++;
        if (letterAt(q) && !keyOf(q, wordEnd(q), next)) next[0] = 0;
        int nameNext = *e == ' ' && next[0] && strcmp(next, "god") && strncmp(next, "i'", 2) &&
                       ((in(names, next) && !in(SOFT, next)) || spelt(next) || stranger(next, q, wordEnd(q), text));
        if (s - text > 1 && s[-1] == '.' && letterAt(s - 2) && !one) {   // "www.site.com"
          fresh = 0;
        } else if (one) {
          /* The stammer in "B-BUT" follows the word it belongs to. */
          int stammer = *e == '-' && letterAt(e + 1) && (e[1] | 32) == key[0];
          if (dotted(text, s, e)) toUpper(s);
          else if (!stammer && !digit && *s != 'a' && *s != 'o' && !(last == '\'' && s[-1] == '\'')) toUpper(s);
          else if (stammer && key[0] == 'i') toUpper(s);
        } else if (!strncmp(key, "i'", 2)) toUpper(s);
        else if (digit) { if (!strcmp(key, "am") || !strcmp(key, "pm")) { toUpper(s); toUpper(s + 1); } }
        else if ((!strcmp(key, "am") || !strcmp(key, "pm")) && isdigit((unsigned char)last)) { toUpper(s); toUpper(s + 1); }
        else if ((form = spelt(key)) || (form = spelt(base))) {
          const char *f = form;
          for (char *p = s; p < e && *f; p++, f++) if (*f >= 'A' && *f <= 'Z') toUpper(p);
        } else if (!strncmp(base, "o'", 2) && strlen(base) > 4 && strcmp(base, "o'clock")) { toUpper(s); toUpper(s + 1 + apostrophe(s + 1)); }
        else if (!strncmp(base, "mc", 2) && strlen(base) > 4) { toUpper(s); toUpper(s + 2); }
        else if (in(names, base)) {
          int called = last == ',' && strchr(".,!?", *e) != NULL;
          if (!in(SOFT, base) || called || nameNext || in(" hey hi hello thanks bye ", st->before)) toUpper(s);
        } else if (in(RANKS, key) && nameNext) toUpper(s);
        else if (in(FAMILY, base) && !in(OWNERS, st->before)) toUpper(s);
        else if (stranger(base, s, e, text)) toUpper(s);
        else if (st->titled && !in(ENGLISH, key)) toUpper(s);
        for (size_t i = 0; i < sizeof PAIRS / sizeof *PAIRS; i++)
          if ((!strcmp(key, PAIRS[i].first) && in(PAIRS[i].second, next)) ||
              (!strcmp(st->before, PAIRS[i].first) && in(PAIRS[i].second, key))) toUpper(s);
        if (fresh && !(form && islower((unsigned char)form[0]))) toUpper(s);
        st->titled = in(TITLES, key);
        /* "Phil's mom" has an owner like "my mom". */
        snprintf(st->before, sizeof st->before, "%s", !strcmp(tail, "'s") && !in(" it that what he she there here who let where how ", base) ? "'s" : key);
      }
      fresh = 0; lineStart = 0; begin = 0;
      last = 'a';
      s = e;
      if (*s == '.' && (in(SHORT, st->before) || dotted(text, s - 1, s)) && s[1] != '.') { last = 'a'; s++; }
      continue;
    }
    /* Marks. */
    if (*s == '.' && s[1] == '.') {
      while (*s == '.') s++;
      /* "WELL... I" goes on; at the end of the cue the next one begins again. */
      if (begin) fresh = 0;
      last = '~'; begin = 0; lineStart = 0;
      continue;
    }
    if (!strncmp(s, "\xe2\x80\xa6", 3)) { if (begin) fresh = 0; last = '~'; s += 3; begin = lineStart = 0; continue; }
    if (!strncmp(s, "\xe2\x99", 2) && s[2]) { fresh = 1; last = '~'; s += 3; continue; }   // a song
    /* "ISN'T IT-" was cut off: what comes next is a new sentence. */
    if (*s == '-' && last == 'a' && s > text && s[-1] != ' ' && strchr(" \n", s[1])) { fresh = 1; s++; continue; }
    if (*s == '#' && lineStart) fresh = 1;
    else if (*s == '.' || *s == '!' || *s == '?') fresh = 1;
    else if (*s == '[' || *s == '(') { kept = fresh; fresh = 1; }
    else if (*s == ']' || *s == ')') fresh = kept;
    else if (*s == ':' && sayer) { fresh = 1; sayer = 0; }
    else if ((*s == '-' && lineStart && s[1] != '-') || *s == '>') fresh = 1;
    else if (*s == '"' && letterAt(s + 1) && (last == ',' || last == ':')) fresh = 1;
    else if (isdigit((unsigned char)*s)) { fresh = 0; begin = 0; st->before[0] = 0; }
    if (*s != '"' && *s != '-') { last = *s; }
    if (!strchr("->\"#", *s)) lineStart = 0;
    if (*s == ',' || *s == '.' || *s == '!' || *s == '?') { st->before[0] = 0; st->titled = 0; }
    s++;
  }
  st->going = !(fresh || last == '~' || !last);
  st->end = end;
}

int sub_case_names(const char *roles, char *out, size_t cap) {
  size_t n = 0;
  int k, count = 0;
  if (!out || cap < 2) return 0;
  out[n++] = ' '; out[n] = 0;
  for (char *s = (char *)(roles ? roles : ""); *s;) {
    char *e, key[WORD_MAX];
    if (!(k = letterAt(s))) { s++; continue; }
    e = wordEnd(s);
    /* Initials and two-letter words are left alone ("Al" is in the table). */
    if (keyOf(s, e, key) && strlen(key) > 2 && !strchr(key, '\'') && isUpper(s) && !in(ROLE_WORDS, key) && !in(out, key)
        && n + strlen(key) + 2 < cap) {
      n += (size_t)snprintf(out + n, cap - n, "%s ", key); count++;
    }
    s = e;
  }
  return count;
}
void sub_case_name_again(char *text, const char *names) {
  for (char *s = text; *s;) {
    char *e, key[WORD_MAX], *a;
    if (!letterAt(s)) { s++; continue; }
    e = wordEnd(s);
    if (!isUpper(s) && keyOf(s, e, key)) {
      if ((a = strstr(key, "'s")) && !a[2]) *a = 0;
      if (in(names, key) && !in(SOFT, key)) toUpper(s);
    }
    s = e;
  }
}
