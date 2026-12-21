// Quotes (Wikiquote) and production sheet (Wikidata). See series_quotes.h for WHAT
// exists and what was measured and discarded; here are the cost and the parse.
//
// --- NETWORK BUDGET -----------------------------------------------------------
//
//   WHEN — only in series_quotes_open(), called when the person ENTERS the section.
//     Opening the title's page triggers nothing.
//
//   HOW MUCH — 2 requests per title, at most:
//     1) ONE query to Wikidata (SPARQL) that brings at once the facts ALREADY WITH
//        a Portuguese label AND the address of the Wikiquote page. MEASURED:
//        0.7 to 1.5 KB of response and ~750 ms. The obvious alternative
//        (wbgetentities of the whole item) returns 252 KB for the same title —
//        it was measured and refused for that reason, and would still need a second
//        request just to translate the Q-ids into names.
//     2) ONE parse=wikitext of the Wikiquote page, when it exists.
//     A title without a Wikiquote page costs 1 request; a title without an item in
//     Wikidata costs 1 and ends there.
//
//   CACHE — `frases-<imdb>.txt` in data_dir(), valid for 30 DAYS. Wikiquote and
//     Wikidata change on a scale of months, and the most expensive thing here is the trip,
//     not the data. THE NEGATIVE CACHE IS WRITTEN TOO: without it, every title that
//     has nothing (most series, see the measurement in series_quotes.h) would pay
//     two requests on every visit to rediscover that it has nothing.
//
//   ABANDONMENT — series_quotes_close() is checked between the two requests.
//
// --- DRAWING ------------------------------------------------------------------
// Only gfx_* and text, for the same reason as series_audio.c: the texture budget already
// lives pressed against the ceiling on the reporter's TV.
#include "series_quotes.h"
#include "net.h"
#include "js.h"
#include "data.h"
#include "text.h"
#include "layout.h"
#include "lang.h"
#include "settings.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SF_TEXT 260
#define SF_WHO   56
#define SF_VALIDITY_DAYS 30
#define SF_FILE_V "# nuvio seriefrases v1"

typedef struct { char who[SF_WHO]; char text[SF_TEXT]; } SfPhrase;
typedef struct { char label2[40]; char value[200]; } SfFact;

static SfPhrase phrases[SF_PHRASE_MAX];
static SfFact  facts[SF_FACT_MAX];
static int     nPhrases, nFacts, selected;
static char    pageWq[200];
static int     emPortuguese;
static char    imdbCurrent[24];

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char imdbRequest[24], imdbEmProgress[24];
static int  threadLive, abandon;
static pthread_t thread;

// --- UTIL --------------------------------------------------------------------

static void soImdb(char *dst, unsigned size, const char *s) {
  unsigned k = 0;
  if (!s) { if (size) dst[0] = 0; return; }
  while (s[k] && s[k] != ':' && k + 1 < size) { dst[k] = s[k]; k++; }
  dst[k] = 0;
}

// Percent-encoding. It exists because the query goes IN THE URL and has quotes, braces,
// brackets and accents — none of that survives raw in a GET.
static void urlenc(char *dst, size_t size, const char *s) {
  static const char HEX[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s && k + 4 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      dst[k++] = (char)c;
    } else {
      dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15];
    }
  }
  dst[k] = 0;
}

// Value of a variable of the SPARQL result. The body is
//   {"head":…,"results":{"bindings":[{"qe":{"type":"uri","value":"…"},…}]}}
// and a js_text(corpo, NULL, "value") would pick the FIRST "value" of the document,
// which is another variable's. Here the span is cut at the requested variable's
// object before searching.
// THE SPACE MATTERS: the endpoint responds with PRETTY-PRINTED JSON — `"qe" : {` with
// spaces on both sides of the colon. The first version here looked for the raw
// `"qe":{` and found NOTHING, on any title, against the real server; the
// test passed because the fixture had been generated compact. That is why
// the search here skips whitespace, and the test's fixture is now the response as
// it arrives on the wire.
static int sparqlField(const char *body_text, const char *var, char *dst, size_t size) {
  char key2[24];
  const char *p = body_text;
  size_t n;
  if (size) dst[0] = 0;
  if (!body_text) return 0;
  snprintf(key2, sizeof key2, "\"%s\"", var);
  n = strlen(key2);
  while ((p = strstr(p, key2)) != NULL) {
    const char *q = p + n;
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
    if (*q != ':') { p += n; continue; }
    q++;
    while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
    if (*q != '{') { p += n; continue; }
    return js_text(q, js_end(q), "value", dst, size) && dst[0];
  }
  return 0;
}

// "185000000" -> "185 mi". No decimal place above 100 million: the third
// decimal of a box office says nothing at 3 m of distance.
static void money(char *dst, size_t size, double v, const char *symbol) {
  if (v >= 1000000000.0) snprintf(dst, size, i18n("%s %.2fB"), symbol, v / 1e9);
  else if (v >= 1000000.0) snprintf(dst, size, i18n("%s %.0fM"), symbol, v / 1e6);
  else snprintf(dst, size, i18n("%s %.0fk"), symbol, v / 1e3);
}

// Currency symbol by the unit's Q-id. Only the three that actually appear; for
// any other the FACT IS OMITTED instead of coming out as a number without a unit —
// "185.000.000" without a currency is worse than showing nothing.
static const char *currency(const char *unit) {
  if (strstr(unit, "Q4917"))  return "US$";
  if (strstr(unit, "Q4916"))  return "€";
  if (strstr(unit, "Q25224")) return "£";
  return NULL;
}

// Leaves at most `max` items of a list separated by " · ". Wikidata's lists are
// long (Breaking Bad has eleven awards with a Portuguese label) and
// the panel has four lines: without this cut, txt_block's line limit
// swallowed the LAST item halfway. That is what the first capture showed —
// "vencedores do MTV Movie Award" without the rest of the award's name.
static void firstItems(char *s, int max) {
  char *p = s;
  int n = 1;
  while ((p = strstr(p, " \xc2\xb7 ")) != NULL) {
    if (++n > max) { *p = 0; return; }
    p += 3;
  }
}

// When the value still doesn't fit in the field, CUT AT THE SEPARATOR — never
// in the middle of a word. A list with fewer items remains true; half an
// award name doesn't.
static void addFact(const char *label2, const char *value) {
  char *d;
  size_t size;
  if (nFacts >= SF_FACT_MAX || !value || !value[0]) return;
  snprintf(facts[nFacts].label2, sizeof facts[nFacts].label2, "%s", label2);
  d = facts[nFacts].value;
  size = sizeof facts[nFacts].value;
  if (strlen(value) >= size) {
    char *sep;
    memcpy(d, value, size - 1);
    d[size - 1] = 0;
    sep = strstr(d, " \xc2\xb7 ");
    if (sep) {
      char *next = sep;
      while ((next = strstr(next + 1, " \xc2\xb7 ")) != NULL) sep = next;
      *sep = 0;
    }
  } else {
    snprintf(d, size, "%s", value);
  }
  nFacts++;
}

// --- WIKITEXT CLEANUP --------------------------------------------------------
//
// It is not a MediaWiki parser and doesn't pretend to be. The target is a line of
// dialogue, and what ruins a line of dialogue is always the same half dozen
// markups: [[link|text]], {{template}}, ''italic''/'''bold''',
// <ref>…</ref> and the bracketed stage directions ([pause]).
// `tam` is the size of `s`, and there is NO silent cut: the caller compares the
// length afterwards and discards the too-long line instead of showing half a
// sentence. The first version truncated in here and the result showed up on screen
// as "…os que est o f" — a sentence cut in the middle of a word.
static void clearWiki(char *s, size_t size) {
  char out2[1400];
  size_t k = 0, i = 0, n = strlen(s);
  while (i < n && k + 1 < sizeof out2) {
    if (s[i] == '[' && s[i + 1] == '[') {
      // [[target|text]] keeps the text; [[target]] keeps the target.
      const char *end_pos = strstr(s + i, "]]");
      const char *bar = NULL, *q;
      size_t ini;
      if (!end_pos) break;
      for (q = s + i + 2; q < end_pos; q++) if (*q == '|') bar = q;
      ini = (size_t)((bar ? bar + 1 : s + i + 2) - s);
      while (ini < (size_t)(end_pos - s) && k + 1 < sizeof out2) out2[k++] = s[ini++];
      i = (size_t)(end_pos - s) + 2;
      continue;
    }
    if (s[i] == '{' && s[i + 1] == '{') {
      const char *end_pos = strstr(s + i, "}}");
      if (!end_pos) break;
      i = (size_t)(end_pos - s) + 2;
      continue;
    }
    if (s[i] == '<') {
      const char *end_pos;
      // <ref>…</ref> goes WHOLE, content included. Removing only the tags leaves the
      // note's text glued to the line ("…agora" + "x" = "agorax"), which was
      // exactly what the test caught.
      if (!strncmp(s + i, "<ref", 4)) {
        end_pos = strstr(s + i, "</ref>");
        if (end_pos) { i = (size_t)(end_pos - s) + 6; continue; }
      }
      end_pos = strchr(s + i, '>');
      if (!end_pos) break;
      i = (size_t)(end_pos - s) + 1;
      continue;
    }
    if (s[i] == '[') {                 // stage direction: [pause], [to Gordon]
      const char *end_pos = strchr(s + i, ']');
      if (!end_pos) break;
      i = (size_t)(end_pos - s) + 1;
      continue;
    }
    if (s[i] == '\'' && s[i + 1] == '\'') {
      while (i < n && s[i] == '\'') i++;
      continue;
    }
    out2[k++] = s[i++];
  }
  out2[k] = 0;
  // Colapsa espaco e apara.
  { size_t j = 0, w = 0;
    while (out2[j] == ' ') j++;
    for (; out2[j]; j++) {
      if (out2[j] == ' ' && w > 0 && out2[j - 1] == ' ') continue;
      out2[w++] = out2[j];
    }
    while (w > 0 && (out2[w - 1] == ' ' || out2[w - 1] == '\t')) w--;
    out2[w] = 0; }
  // Quotes around the whole sentence: the Portuguese page wraps every line in
  // quotes, and the card already presents the sentence as a sentence. Two layers of quotes
  // come out on screen as ""assim"".
  { char *a = out2;
    size_t w = strlen(a);
    if (w >= 2 && a[0] == '"' && a[w - 1] == '"') { a[w - 1] = 0; a++; }
    snprintf(s, size, "%s", a); }
}

// The wikitext comes as ONE giant JSON string in parse.wikitext.* — tens of
// KB. It doesn't fit in a stack buffer and js_text won't do (it copies to a fixed
// size), so the string is UNESCAPED IN THE RESPONSE'S OWN BUFFER: the escaped \n
// become real breaks and the text is ready to be read line
// by line. Returns the start of the wikitext inside `corpo`, or NULL.
//
// The key search skips whitespace instead of pinning `"*":"`. MediaWiki responds
// compact today, but that is server configuration, and the Wikidata endpoint
// already proved the opposite: there the response comes pretty-printed, and the first version of the
// SPARQL reader, which pinned the format, found NOTHING against the real server
// while passing the test.
static char *unescape(char *body_text) {
  char *w = strstr(body_text, "\"wikitext\"");
  char *le, *es;
  if (w) w = strstr(w, "\"*\"");
  if (!w) return NULL;
  w += 3;
  while (*w == ' ' || *w == '\n' || *w == '\r' || *w == '\t') w++;
  if (*w != ':') return NULL;
  w++;
  while (*w == ' ' || *w == '\n' || *w == '\r' || *w == '\t') w++;
  if (*w != '"') return NULL;
  le = es = ++w;
  while (*le) {
    if (*le == '\\' && le[1] == 'n') { *es++ = '\n'; le += 2; continue; }
    if (*le == '\\' && le[1] == '"') { *es++ = '"';  le += 2; continue; }
    if (*le == '\\' && le[1] == '\\') { *es++ = '\\'; le += 2; continue; }
    if (*le == '\\' && le[1] == 't') { *es++ = ' ';  le += 2; continue; }
    // \uXXXX BECOMES REAL UTF-8, and not a space. js.h swaps \u for a space
    // on purpose (there the texts are for display and come full of emoji), but
    // here that ERASED ALL THE ACCENTS: the Portuguese Matrix page came out
    // as "Eu sei que voc esta ai fora". MediaWiki escapes every character
    // outside ASCII, so without this conversion pt-wikiquote is unreadable.
    //
    // The encoding is done IN THE BUFFER ITSELF: \uXXXX takes 6 bytes and the UTF-8
    // of a BMP character takes at most 3, so the text only shrinks.
    // The surrogate pair (emoji, outside the BMP) becomes a space — there is no movie
    // line that depends on that, and joining the two halves would require looking ahead.
    if (*le == '\\' && le[1] == 'u') {
      unsigned v = 0;
      int d;
      for (d = 0; d < 4; d++) {
        char c = le[2 + d];
        if (c >= '0' && c <= '9') v = v * 16 + (unsigned)(c - '0');
        else if ((c | 32) >= 'a' && (c | 32) <= 'f') v = v * 16 + (unsigned)((c | 32) - 'a' + 10);
        else { v = 0xFFFF; break; }
      }
      le += 6;
      if (v >= 0xD800 && v <= 0xDFFF) { *es++ = ' '; continue; }
      if (v < 0x80) { *es++ = (char)v; }
      else if (v < 0x800) {
        *es++ = (char)(0xC0 | (v >> 6));
        *es++ = (char)(0x80 | (v & 0x3F));
      } else {
        *es++ = (char)(0xE0 | (v >> 12));
        *es++ = (char)(0x80 | ((v >> 6) & 0x3F));
        *es++ = (char)(0x80 | (v & 0x3F));
      }
      continue;
    }
    if (*le == '"') break;
    *es++ = *le++;
  }
  *es = 0;
  return w;
}

// Sections that are NOT a character. Without this list, the "who" of half the
// movie quotes would come out as "Taglines" or "Cast".
static int sectionOfSpeech(const char *t) {
  static const char *NOT[] = { "Taglines", "Cast", "External links", "See also",
                               "About", "Quotes about", "Songs", "Contents",
                               "Main", "Seasons", NULL };
  int k;
  if (!t[0]) return 0;
  for (k = 0; NOT[k]; k++) if (!strncmp(t, NOT[k], strlen(NOT[k]))) return 0;
  return 1;
}

// Extracts up to `max` candidates from the wikitext. Two formats coexist on Wikiquote
// and both appear in the measured titles:
//   MOVIE   `== Character ==` followed by `* line`   (Dark Knight, Matrix)
//   SERIES  `: '''Character''': line`               (Severance, The Bear)
// Returns how many it found.
static int extractLines(const char *wikitext, SfPhrase *out2, int max) {
  const char *p = wikitext;
  char section[SF_WHO] = "";
  // sectionValid follows the LEVEL 2 header, and a subsection does NOT
  // rewrite it. MEASURED on the Breaking Bad page: it is an index, and the only
  // thing resembling dialogue is in `=== Dialogue ===` INSIDE
  // `== About ''{{PAGENAME}}'' ==` — they are interview quotes from Rolling
  // Stone, not lines from the series. Without the level, "Dialogue" reopened the section and the
  // panel filled with Vince Gilligan's statements as if they were Walter's lines.
  int sectionValid = 1;
  int n = 0;
  while (p && *p && n < max) {
    const char *end_pos = strchr(p, '\n');
    size_t len = end_pos ? (size_t)(end_pos - p) : strlen(p);
    char line[1200];
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, p, len);
    line[len] = 0;
    p = end_pos ? end_pos + 1 : NULL;

    if (line[0] == '=') {
      char *q = line;
      size_t j;
      int level = 0;
      while (*q == '=') { level++; q++; }
      while (*q == ' ') q++;
      j = strlen(q);
      while (j > 0 && (q[j - 1] == '=' || q[j - 1] == ' ')) q[--j] = 0;
      clearWiki(q, SF_WHO);
      if (level <= 2) {
        snprintf(section, sizeof section, "%s", q);
        sectionValid = sectionOfSpeech(section);
      }
      continue;
    }
    if (line[0] != '*' && line[0] != ':') continue;
    // A SECTION THAT IS NOT A CHARACTER YIELDS NO LINES, even with a declared "who".
    // "Taglines" brings advertising, "Cast" brings the cast sheet and
    // "About ''X''" brings interviews — all three with the same line markup.
    if (!sectionValid) continue;
    { char *q = line + 1;
      char who[SF_WHO] = "";
      while (*q == ' ' || *q == '*' || *q == ':') q++;
      // `'''Character''': line` — bold followed by a colon is the only
      // reliable sign of who is speaking.
      if (!strncmp(q, "'''", 3)) {
        char *f = strstr(q + 3, "''':");
        if (f) {
          size_t t = (size_t)(f - (q + 3));
          if (t >= sizeof who) t = sizeof who - 1;
          memcpy(who, q + 3, t);
          who[t] = 0;
          clearWiki(who, sizeof who);
          q = f + 4;
          while (*q == ' ') q++;
        }
      }
      // A line entirely in italics is a credit or stage direction ("''Directed by
      // …''"), not a line. Discard BEFORE cleaning, which is when the italics
      // can still be seen.
      if (!who[0] && q[0] == '\'' && q[1] == '\'') continue;
      // A SECTION THAT IS NOT A CHARACTER ONLY COUNTS WITH A DECLARED SPEAKER. Without this
      // line, the "Taglines" items (poster phrases, advertising) came in
      // as if they were lines — the test caught "Uma frase de cartaz…" in the list.
      if (!who[0] && section[0]) snprintf(who, sizeof who, "%s", section);
      clearWiki(q, sizeof line - (size_t)(q - line));
      // A TOO-LONG LINE IS DISCARDED, never cut: a card that ends in the
      // middle of a word looks like a defect, and "…" at the end of a quote suggests
      // that the sentence goes on being theirs when nobody knows.
      if (strlen(q) < 25 || strlen(q) > SF_TEXT - 1) continue;
      if (strchr(q, '|') || !strncmp(q, "File:", 5)) continue;
      snprintf(out2[n].text, SF_TEXT, "%s", q);
      snprintf(out2[n].who, SF_WHO, "%s", who);
      n++;
    }
  }
  return n;
}

// --- CACHE -------------------------------------------------------------------

static void nameFile(char *dst, unsigned size, const char *imdb) {
  char clean[24];
  unsigned k = 0, j = 0;
  while (imdb[k] && j + 1 < sizeof clean) {
    char c = imdb[k++];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      clean[j++] = c;
  }
  clean[j] = 0;
  snprintf(dst, size, "frases-%s.txt", clean);
}

// One line per record, with the type in front. Fields separated by TAB, and so
// TAB and line break are replaced by a space when writing: a dialogue
// quote with a TAB inside would split the record in two.
static void writeCache(void) {
  char name_str[64];
  char *buf;
  size_t cap = 8192, k = 0;
  int i;
  if (!imdbCurrent[0]) return;
  buf = (char *)malloc(cap);
  if (!buf) return;
  nameFile(name_str, sizeof name_str, imdbCurrent);
  k += (size_t)snprintf(buf + k, cap - k, "%s\n%lld\t%s\t%d\n", SF_FILE_V,
                        (long long)time(NULL), pageWq, emPortuguese);
  for (i = 0; i < nFacts && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "F\t%s\t%s\n", facts[i].label2,
                          facts[i].value);
  for (i = 0; i < nPhrases && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "Q\t%s\t%s\n", phrases[i].who,
                          phrases[i].text);
  data_write_light(name_str, buf);
  free(buf);
}

// 1 when there was a VALID cache (including the negative cache, which is a file with
// a header and no records).
//
// THE DISK READ BELONGS TO THE CALLER, and happens WITHOUT the module lock: for the
// same reason noted in series_audio.c, holding the lock during I/O would make the
// draw loop wait for a file in the next series_quotes_loading().
static int applyCache(char *b, const char *imdb) {
  char *p;
  long long when = 0;
  (void)imdb;
  if (!b) return 0;
  if (strncmp(b, SF_FILE_V, strlen(SF_FILE_V))) return 0;
  p = strchr(b, '\n');
  if (!p) return 0;
  p++;
  pageWq[0] = 0;
  emPortuguese = 0;
  if (sscanf(p, "%lld", &when) != 1) return 0;
  if ((long long)time(NULL) - when > (long long)SF_VALIDITY_DAYS * 86400)
    return 0;
  { const char *t1 = strchr(p, '\t');
    if (t1) {
      const char *t2 = strchr(t1 + 1, '\t');
      size_t n = t2 ? (size_t)(t2 - t1 - 1) : 0;
      if (n && n < sizeof pageWq) { memcpy(pageWq, t1 + 1, n); pageWq[n] = 0; }
      if (t2) emPortuguese = atoi(t2 + 1);
    } }
  p = strchr(p, '\n');
  nPhrases = nFacts = 0;
  while (p) {
    char kind;
    const char *a, *bb, *endLine;
    p++;
    endLine = strchr(p, '\n');
    if (!endLine || !*p) break;
    kind = *p;
    a = strchr(p, '\t');
    bb = a ? strchr(a + 1, '\t') : NULL;
    if (a && bb && bb < endLine) {
      size_t in = (size_t)(bb - a - 1), nb = (size_t)(endLine - bb - 1);
      if (kind == 'F' && nFacts < SF_FACT_MAX) {
        if (in >= sizeof facts[0].label2) in = sizeof facts[0].label2 - 1;
        if (nb >= sizeof facts[0].value) nb = sizeof facts[0].value - 1;
        memcpy(facts[nFacts].label2, a + 1, in); facts[nFacts].label2[in] = 0;
        memcpy(facts[nFacts].value, bb + 1, nb); facts[nFacts].value[nb] = 0;
        nFacts++;
      } else if (kind == 'Q' && nPhrases < SF_PHRASE_MAX) {
        if (in >= SF_WHO) in = SF_WHO - 1;
        if (nb >= SF_TEXT) nb = SF_TEXT - 1;
        memcpy(phrases[nPhrases].who, a + 1, in); phrases[nPhrases].who[in] = 0;
        memcpy(phrases[nPhrases].text, bb + 1, nb); phrases[nPhrases].text[nb] = 0;
        nPhrases++;
      }
    }
    p = (char *)endLine;
  }
  return 1;
}

// --- THE QUERY ---------------------------------------------------------------
//
// ONE query brings everything. The `wdt:P345 "<imdb>"` is the only honest link between the
// id this app has and the Wikimedia world: it is Wikidata itself asserting
// "this item IS this IMDb film", not a match by name (which fails on a
// remake, on a title translation and on a homonymous series).
//
// MAX(?bil) is the WORLDWIDE box office: Wikidata also stores the domestic and the
// international as sibling statements, and the largest of the three is the worldwide one. The
// unit comes by SAMPLE and not by MAX — they are all the same currency in the same
// title; if one day they aren't, the worst case is the wrong symbol, and that is why
// currency() only accepts three known Q-ids and omits the rest.
static const char *QUERY =
  "SELECT (SAMPLE(?wqE) AS ?qe)(SAMPLE(?wqP) AS ?qp)(MAX(?orc) AS ?o)"
  "(SAMPLE(?orcU) AS ?ou)(MAX(?bil) AS ?b)(SAMPLE(?bilU) AS ?bu)"
  "(SAMPLE(?nEp) AS ?n)(SAMPLE(?dur) AS ?d)"
  "(GROUP_CONCAT(DISTINCT ?locL;separator=\" \xc2\xb7 \") AS ?loc)"
  "(GROUP_CONCAT(DISTINCT ?preL;separator=\" \xc2\xb7 \") AS ?pr)"
  "(SAMPLE(?emiL) AS ?em)(SAMPLE(?basL) AS ?ba) WHERE {"
  "?f wdt:P345 \"%s\"."
  "OPTIONAL{?wqE schema:about ?f;schema:isPartOf <https://en.wikiquote.org/>}"
  "OPTIONAL{?wqP schema:about ?f;schema:isPartOf <https://pt.wikiquote.org/>}"
  "OPTIONAL{?f p:P2130/psv:P2130 [wikibase:quantityAmount ?orc;wikibase:quantityUnit ?orcU]}"
  "OPTIONAL{?f p:P2142/psv:P2142 [wikibase:quantityAmount ?bil;wikibase:quantityUnit ?bilU]}"
  "OPTIONAL{?f wdt:P1113 ?nEp}OPTIONAL{?f wdt:P2047 ?dur}"
  "OPTIONAL{?f wdt:P915 ?lo. ?lo rdfs:label ?locL FILTER(lang(?locL)=\"pt\")}"
  "OPTIONAL{?f wdt:P166 ?pre. ?pre rdfs:label ?preL FILTER(lang(?preL)=\"pt\")}"
  "OPTIONAL{?f wdt:P449 ?emi. ?emi rdfs:label ?emiL FILTER(lang(?emiL)=\"pt\")}"
  "OPTIONAL{?f wdt:P144 ?bas. ?bas rdfs:label ?basL FILTER(lang(?basL)=\"pt\")}}";

// The User-Agent is not a courtesy: Wikimedia refuses an unidentified client, and
// a 403 here would arrive as "the title has nothing". It stays IN ENGLISH on
// purpose — it is a protocol header, not screen text, and in Portuguese
// tests/i18n.sh flagged it as a string without i18n().
static const char *const CAB[] = {
  "User-Agent: NuvioTV/1.0 (TV app; contact via the project repository)",
  "Accept: application/sparql-results+json",
  NULL
};
static const char *const CAB_WQ[] = {
  "User-Agent: NuvioTV/1.0 (TV app; contact via the project repository)",
  NULL
};

// Same reason as series_audio.c's finalize(): without this continuation, switching
// title while the search is in flight leaves the next page empty forever.
static void *fetch(void *arg);
static void finalize(const char *imdb) {
  int resume = 0;
  pthread_mutex_lock(&lock);
  if (strcmp(imdbRequest, imdb)) {
    snprintf(imdbEmProgress, sizeof imdbEmProgress, "%s", imdbRequest);
    abandon = 0;
    resume = 1;
  } else {
    threadLive = 0;
  }
  pthread_mutex_unlock(&lock);
  if (resume) {
    if (pthread_create(&thread, NULL, fetch, NULL) != 0) {
      pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    } else pthread_detach(thread);
  }
}

static int shouldStop(void) {
  int p;
  pthread_mutex_lock(&lock);
  p = abandon;
  pthread_mutex_unlock(&lock);
  return p;
}

// "https://en.wikiquote.org/wiki/The_Dark_Knight_(film)" -> the page title.
static void titleDaUrl(const char *url, char *dst, size_t size) {
  const char *p = strstr(url, "/wiki/");
  size_t k = 0;
  if (size) dst[0] = 0;
  if (!p) return;
  p += 6;
  // The sitelink comes percent-encoded; undoes it so the page can be requested by name.
  while (*p && k + 1 < size) {
    if (*p == '%' && p[1] && p[2]) {
      int hi = p[1] <= '9' ? p[1] - '0' : (p[1] | 32) - 'a' + 10;
      int lo = p[2] <= '9' ? p[2] - '0' : (p[2] | 32) - 'a' + 10;
      dst[k++] = (char)((hi << 4) | lo);
      p += 3;
      continue;
    }
    dst[k++] = *p == '_' ? ' ' : *p;
    p++;
  }
  dst[k] = 0;
}

static void *fetch(void *arg) {
  char imdb[24], query[2200], cod[6000], url[6400];
  char *body_text;
  char wqE[300] = "", wqP[300] = "";
  int answered = 0;
  (void)arg;

  pthread_mutex_lock(&lock);
  snprintf(imdb, sizeof imdb, "%s", imdbEmProgress);
  pthread_mutex_unlock(&lock);

  // 1. CACHE — inclusive o negativo.
  { int found;
    char nameC[64], *raw;
    nameFile(nameC, sizeof nameC, imdb);
    raw = data_read(nameC);            /* I/O OUTSIDE the module lock */
    pthread_mutex_lock(&lock);
    found = applyCache(raw, imdb);
    pthread_mutex_unlock(&lock);
    free(raw);
    if (found) {
      printf("[quotes] %s: cache (%d quotes, %d facts), 0 requests\n",
             imdb, nPhrases, nFacts);
      fflush(stdout);
      finalize(imdb);
      return NULL;
    } }

  // 2. WIKIDATA: facts + Wikiquote address, in a single request.
  snprintf(query, sizeof query, QUERY, imdb);
  urlenc(cod, sizeof cod, query);
  snprintf(url, sizeof url, "https://query.wikidata.org/sparql?query=%s", cod);
  body_text = shouldStop() ? NULL : net_download_with(url, 20, CAB);
  answered = body_text != NULL;
  if (body_text) {
    char v[300], u[120];
    pthread_mutex_lock(&lock);
    if (!strcmp(imdb, imdbRequest)) {
      nFacts = 0;
      if (sparqlField(body_text, "o", v, sizeof v) &&
          sparqlField(body_text, "ou", u, sizeof u) && currency(u)) {
        char d[80];
        money(d, sizeof d, atof(v), currency(u));
        addFact(i18n("Budget"), d);
      }
      if (sparqlField(body_text, "b", v, sizeof v) &&
          sparqlField(body_text, "bu", u, sizeof u) && currency(u)) {
        char d[80];
        money(d, sizeof d, atof(v), currency(u));
        addFact(i18n("Box office"), d);
      }
      if (sparqlField(body_text, "loc", v, sizeof v)) {
        firstItems(v, 4);
        addFact(i18n("Filmed in"), v);
      }
      if (sparqlField(body_text, "em", v, sizeof v)) addFact(i18n("Network"), v);
      if (sparqlField(body_text, "ba", v, sizeof v)) addFact(i18n("Based on"), v);
      if (sparqlField(body_text, "n", v, sizeof v)) {
        char d[60];
        snprintf(d, sizeof d, i18n("%d episodes"), atoi(v));
        addFact(i18n("In total"), d);
      }
      // AWARDS ARE LISTED, NEVER COUNTED. MEASURED: the query only sees
      // the award that has a Portuguese name in Wikidata, so "3" in the Dark Knight's
      // awards would be "3 awards with a pt label", and writing "won 3
      // awards" would be false. The list doesn't promise completeness; a number
      // would.
      if (sparqlField(body_text, "pr", v, sizeof v)) {
        firstItems(v, 3);
        addFact(i18n("Awards"), v);
      }
      if (sparqlField(body_text, "qp", wqP, sizeof wqP)) { /* prefere o portugues */ }
      sparqlField(body_text, "qe", wqE, sizeof wqE);
    }
    pthread_mutex_unlock(&lock);
    free(body_text);
  }

  // 3. WIKIQUOTE, only if there is a page.
  if (!shouldStop() && (wqP[0] || wqE[0])) {
    char page[220], cod2[700];
    int pt = wqP[0] != 0;
    titleDaUrl(pt ? wqP : wqE, page, sizeof page);
    urlenc(cod2, sizeof cod2, page);
    snprintf(url, sizeof url,
             "https://%s.wikiquote.org/w/api.php?action=parse&format=json"
             "&prop=wikitext&page=%s", pt ? "pt" : "en", cod2);
    body_text = net_download_with(url, 20, CAB_WQ);
    if (body_text) {
      // The wikitext comes as ONE giant JSON string in parse.wikitext.*. It doesn't
      // fit in a stack buffer, and js_text won't do: it copies to a fixed
      // size. What matters are the LINES, so the escaped \n become real
      // breaks in the buffer itself and the rest is read directly.
      char *w = unescape(body_text);
      if (w) {
        SfPhrase cand[64];
        int n = extractLines(w, cand, 64);
        int k;
        pthread_mutex_lock(&lock);
        if (!strcmp(imdb, imdbRequest)) {
          nPhrases = 0;
          // SPREAD OUT across the document, and not the first ones: a movie's page
          // is organized by character, so the first six would all be
          // from the same one. A uniform step crosses the whole list and brings
          // different people.
          for (k = 0; k < SF_PHRASE_MAX && n > 0; k++) {
            int idx = n <= SF_PHRASE_MAX ? k : (k * n) / SF_PHRASE_MAX;
            if (idx >= n) break;
            phrases[nPhrases++] = cand[idx];
          }
          snprintf(pageWq, sizeof pageWq, "%s", page);
          emPortuguese = pt;
        }
        pthread_mutex_unlock(&lock);
      }
      free(body_text);
    }
  }

  pthread_mutex_lock(&lock);
  // WRITES EVEN IF EMPTY — but ONLY IF THE SERVER RESPONDED. The difference is not
  // a detail: "this title has nothing" is a fact worth 30 days of cache;
  // "the endpoint didn't respond" is worth nothing, and writing the second as if it were
  // the first leaves the title EMPTY FOR A MONTH because of a single
  // timeout.
  //
  // IT HAPPENED IN THE LIVE CHECK (16/09/2026): query.wikidata.org
  // responded with failure 28 (timeout) for tt0468569, and the previous version
  // wrote the empty result. Wikidata is a public service with a usage limit; this will
  // happen again.
  if (!strcmp(imdb, imdbRequest) && answered) writeCache();
  printf("[quotes] %s: %d quotes, %d facts\n", imdb, nPhrases, nFacts);
  fflush(stdout);
  pthread_mutex_unlock(&lock);
  finalize(imdb);
  return NULL;
}

// --- API ---------------------------------------------------------------------

void series_quotes_open(const char *imdb) {
  char id[24];
  int needs = 0;
  soImdb(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&lock);
  if (!strcmp(id, imdbCurrent)) { pthread_mutex_unlock(&lock); return; }
  nPhrases = nFacts = selected = 0;
  pageWq[0] = 0;
  emPortuguese = 0;
  snprintf(imdbCurrent, sizeof imdbCurrent, "%s", id);
  snprintf(imdbRequest, sizeof imdbRequest, "%s", id);
  abandon = 0;
  if (!threadLive) {
    snprintf(imdbEmProgress, sizeof imdbEmProgress, "%s", id);
    threadLive = 1;
    needs = 1;
  }
  pthread_mutex_unlock(&lock);
  if (needs) {
    if (pthread_create(&thread, NULL, fetch, NULL) != 0) {
      pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    } else pthread_detach(thread);
  }
}

void series_quotes_close(void) {
  pthread_mutex_lock(&lock);
  abandon = 1;
  pthread_mutex_unlock(&lock);
}

int series_quotes_loading(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = threadLive;
  pthread_mutex_unlock(&lock);
  return v;
}

int series_quotes_n(void) { return nPhrases; }
const char *series_quotes_who(int i) {
  return (i >= 0 && i < nPhrases) ? phrases[i].who : "";
}
const char *series_quotes_text(int i) {
  return (i >= 0 && i < nPhrases) ? phrases[i].text : "";
}
const char *series_quotes_page(void) { return pageWq; }
int series_quotes_em_portuguese(void) { return emPortuguese; }
int series_quotes_n_facts(void) { return nFacts; }
const char *series_quotes_fact_label(int i) {
  return (i >= 0 && i < nFacts) ? facts[i].label2 : "";
}
const char *series_quotes_fact_value(int i) {
  return (i >= 0 && i < nFacts) ? facts[i].value : "";
}
void series_quotes_select(int i) {
  if (i < 0) i = 0;
  if (i >= nPhrases) i = nPhrases - 1;
  selected = i < 0 ? 0 : i;
}
int series_quotes_selected(void) { return selected; }

// --- DRAWING -----------------------------------------------------------------
//
// WHY THESE ARE NO LONGER CARDS.
//
// The first version stacked one rounded gray box per line, with the character's
// name in smaller gray right below. In the capture, at 3 m, what you read
// was SIX IDENTICAL BUBBLES, one under the other — a messaging-app
// conversation, not a quotation. The owner looked at the same capture and asked in one line:
// "make the writing look like a quotation". The problem is typographic, and the fix
// too: there is no new data here, nor a new network request.
//
// WHAT MAKES A TEXT READ AS A QUOTATION, and where each choice came from:
//
//   LARGE OPENING QUOTE MARK, in a fixed gutter on the left (SF_WILL). It is the only
//     signal that says "this is another person's line" BEFORE the first word is
//     read. It sits in TXT_TITLE1 (76) at low alpha because it is FURNITURE, not
//     punctuation: a quote mark in the body text disappears at 3 m, and an opaque quote mark would
//     compete with the sentence itself. The gutter is FIXED and doesn't follow the quote mark, so
//     that every line starts in the same column — several Wikiquote lines already
//     start with dialogue quote marks inside the text, and a column that danced
//     with that would misalign the vertical reading.
//
//     THE 76 WAS CHOSEN BY LOOKING, and the 56 that was here before was REJECTED
//     by looking. In the capture, the quote mark at 56 came out with about 18 px of ink inside
//     a 56 column and read as an INCH SYMBOL lost in the margin — the
//     drawing had the right shape and the wrong scale, which is the worst of both
//     worlds, because it looks like carelessness instead of a choice. 76 is the largest size
//     this codebase has (TXT_TITLE1, the movie title on the detail screen) and is
//     Bold, and the Bold quote mark withstands low alpha without turning into a sliver. There is no
//     step between 56 and 76.
//
//     AND IT REPEATS ON EVERY LINE, on purpose. A lone quote mark is
//     ambiguous in Inter, whose glyph “ is made of two nearly straight blocks; five
//     in the same column stop being read one by one and become the column of
//     quotations. The repetition is what resolves the ambiguity of the glyph's design.
//
//   THE LINE IS THE HEROINE OF THE ROW: TXT_CALLOUT (28/500) in place of the
//     TXT_DET_SIN (26/400) from before, with leading 38 (1.36 of the body) in place of 34
//     (1.31). It did NOT go up to TXT_HEADLINE (38/500), which was the next step,
//     for a concrete reason: TXT_HEADLINE is the style of the panel's own title ("Frases"),
//     and line and header at the same size and weight
//     erase the hierarchy — the header stops being a header. Between 26 and 38
//     only 28 exists, and that is it.
//
//   ATTRIBUTION WITH A DASH, on its own smaller line: "— <name>" is how a
//     quotation is signed; the bare name underneath is a photo caption. The dash
//     is NOT a screen string — it is a typographic mark, and the i18n scan
//     classifies it as a pure format (only the "%s" remains). Checked: bash
//     tests/i18n.sh passes clean with it, in all three scans.
//
//   NO BOX. The separator is white space plus a RULE, the same lesson that the
//     Agenda learned when it swapped the rows' boxes for an axis. The rule
//     copies the Agenda's `ruler()`, not its axis — the exact numbers and the
//     one remaining difference are in sfFillet().
//
//     AND THE RULE DOES NOT TOUCH THE FOCUSED QUOTATION, on either side; the reason (an
//     asymmetry that the capture showed) is at the end of the draw loop.
//
// WHAT WAS MEASURED AND REFUSED:
//
//   ITALIC. Checked in the file, not assumed: deploy/app/fonts/ has
//     Inter Regular, Medium, SemiBold and Bold and NO italic, and the TV's
//     fallback families (LG_Display-Light/Regular, DroidSans) don't have one either. All that
//     would remain is TTF_SetFontStyle(TTF_STYLE_ITALIC), which is shearing — and
//     text.c itself only accepts synthetic for the fallbacks' BOLD, and already notes
//     why (it thickens the stroke without redrawing anything). A fake oblique at 3 m
//     doesn't read as voice, it reads as a rendering defect. So: no italic.
//
//   CLOSING QUOTE MARK. A quotation opened and closed with big quote marks becomes
//     a greeting card, and the closing one would have to float at the end of a
//     line of unpredictable length (the line breaks into 1, 2 or 3 lines).
//     The opening one alone, in the column, marks the nature of the text and stays put.
//
// FOCUS — the vocabulary has not changed and cannot change: FILLED light surface
// with dark text, without an outline, in a STEP (`sel`, no middle ground), as in
// streams.c and saved_panel.c. What changed is that the light surface is now the
// ONLY surface in the list: before, it competed with five gray boxes at 5%
// alpha and focus was "the lightest box"; now it is "the only box".

#define SF_WILL     56.0f   // opening quote mark column
#define SF_QUOTE_Y  -22.0f  // how far the quote mark rises to match the 1st line
#define SF_LEAD    38.0f   // line spacing of the speech (TXT_CALLOUT 28 * 1.36)
#define SF_ATTR   12.0f   // gap between the last line of the quote and the attribution
#define SF_PAD_V   16.0f   // slack of the focus surface above and below
#define SF_GAP     30.0f   // gap between one quotation and the next
// 16, and not 22, for TWO measurements that came to the same number. (a) It is the same
// advance that the Agenda row uses (the `x - 16.0f` of drawContent in
// schedule_ui.c) — the two screens come to cut out the focus at the same distance. (b)
// The side safe area is NV_MARGIN_X = 80 and the panel starts at NV_CONTENT_PAD =
// 104: with 22 the focus surface landed at x = 82, two pixels INSIDE the overscan
// band, and the selected item's rounded corner would be the first thing
// the TV trimmed. With 16 it stops at 88.
#define SF_PAD_H   16.0f   // how far the focus surface advances to the left
#define SF_LINES  3       // maximo de linhas por fala

// Breaks `s` into up to `maxLines` lines of width `larg`, CLOSING WITH
// AN ELLIPSIS when text was left over, and returns the height used. With `desenhar` = 0
// it only measures.
//
// WHY NOT txt_block. It cuts DEAD at the line limit, without an ellipsis — a real
// defect of this codebase, already noted in schedule_ui.h. In a quotation that is worse
// than in a synopsis: the sentence ends in the middle and the reader has no way of knowing whether
// it was Wikiquote that trimmed it (the header WARNS that this happens) or whether it was the
// app. With "…" the answer is ours and is stated.
//
// WHY NOT schedule_ui_synopsis(). It is the same shape — fill word by word
// measuring with txt_line ITSELF and hand the rest to txt_line_cut, which already
// knows how to close with "…" — but it is fixed at TWO lines and returns no height, and
// here the focus box needs the height that came out of this same break.
//
// MEASURING AND DRAWING ARE THE SAME CODE, with a switch. The previous version
// measured by calling txt_block with alpha 0 and drew with alpha 1 — the same function,
// so it didn't diverge. Keeping that property is the only way for the focus
// surface to never be off by one line: two implementations of the same break
// diverge, and diverge silently.
//
// TRANSLATES BEFORE BREAKING, for the same reason written in txt_block and in
// txt_line_cut: the break happens on the FINAL text. If the sentence were split
// in Portuguese and each piece handed to txt_line, no piece would match a
// table key and the empty state would stay in Portuguese under the app in English.
static float sfBlock(TxtStyle est, const char *s, int r, int g, int b,
                     float x, float y, float larg, float lead,
                     int maxLines, int draw) {
  const char *p;
  int line = 0;
  s = i18n(s);
  if (!s || !s[0] || larg <= 0.0f || maxLines <= 0) return 0.0f;
  p = s;
  while (*p && line < maxLines) {
    if (line == maxLines - 1) {
      // LAST LINE: txt_line_cut measures, cuts by word and closes with "…"
      // — and does none of that when the rest already fits.
      if (draw)
        txt_draw(txt_line_cut(est, p, r, g, b, 255, larg),
                     x, y + lead * (float)line);
      line++;
      break;
    }
    { char l[SF_TEXT + 16];
      size_t nl = 0;
      l[0] = 0;
      while (*p) {
        const char *ini = p;
        char try[SF_TEXT + 16];
        size_t np, k;
        while (*p && *p != ' ' && *p != '\n') p++;
        np = (size_t)(p - ini);
        if (nl + np + 2 >= sizeof try) { p = ini; break; }
        memcpy(try, l, nl);
        k = nl;
        if (k) try[k++] = ' ';
        memcpy(try + k, ini, np);
        try[k + np] = 0;
        // THE MEASURE IS THE SAME ONE THAT WILL DRAW. Estimating by average glyph
        // width is wrong on proper names and capitals, and the error comes out as a
        // line overflowing the column — the defect this cut exists to
        // avoid.
        if ((float)txt_line(est, try, r, g, b, 255).w > larg && l[0]) {
          p = ini;
          break;
        }
        memcpy(l, try, k + np + 1);
        nl = k + np;
        while (*p == ' ' || *p == '\n') p++;
      }
      if (!l[0]) break;
      if (draw)
        txt_draw(txt_line(est, l, r, g, b, 255), x, y + lead * (float)line);
      line++; }
  }
  return (float)line * lead;
}

// THE RULE that separates two quotations (and two fields of the sheet).
//
// WHERE EACH NUMBER COMES FROM, checked in the file and not from memory. The reference
// is the Agenda's `ruler()` (schedule_ui.c), which is that screen's neutral
// horizontal line: `ruler(xAxis, xDir, yl, 0.62f, 0.14f)`, 1 px tall. It is NOT
// the vertical axis — that one is 3 px at 0.30 alpha, structural furniture, too strong
// for a separator. An earlier version of this comment said "same alpha as the
// axis" and was wrong on both values; whoever matched the two screens by that text
// would be off by more than double.
//
// THE REMAINING DIFFERENCE is the height, 2 px here against 1 px there, and it is
// deliberate: the Agenda's line runs beside a 3 px axis that already gives the screen
// structure, and here the rule is the ONLY line drawn between two
// quotations. The alpha drops from 0.14 to 0.13 in the same calculation — double the height
// with about the same mass of ink. In the 1920 capture it shows up from
// up close and vanishes at a distance, which is what a rule has to do: what separates the
// quotations at 3 m is the white space, not the stroke.
static void sfFillet(float x, float y, float larg) {
  GfxRect f;
  f.x = x; f.y = y; f.w = larg; f.h = 2.0f;
  gfx_color(f, 0.0f, 0.70f, 0.71f, 0.76f, 0.13f);
}

// Header common to the two panels. The provenance line GOT TWO LINES
// of space instead of one with an ellipsis: what it says at the END ("podem estar
// aparadas") is the honest part of the sentence, and a cut by width would erase
// precisely that part. With sfBlock it wraps; only if it doesn't fit in two does it
// lose something, and then with "…" saying so.
//
// THE BOTTOM GAP IS 26 + SF_PAD_V, and SF_PAD_V is not decoration. The gap has to be
// measured against the TALLEST thing that can be born right below it, and that
// thing is not the first quotation's text: it is its FOCUS SURFACE, which
// starts SF_PAD_V above the text. With a plain 26, the capture with the first quotation
// in focus showed the light surface rising to 10 px from the provenance
// line, almost touching its descenders — the panel looked like it had
// two things glued together. Adding SF_PAD_V, the surface stops 26 px from the line,
// which is exactly the gap that the text would have if the quotation weren't in focus:
// the header stops moving as focus moves.
static float header(GfxRect r, const char *title_text, const char *source2) {
  TxtLine t = txt_line(TXT_HEADLINE, i18n(title_text), 255, 255, 255, 255);
  float hf;
  txt_draw(t, r.x, r.y);
  hf = sfBlock(TXT_DET_META2, source2, 150, 153, 162,
               r.x, r.y + (float)t.h + 6.0f, r.w, 30.0f, 2, 1);
  return (float)t.h + 6.0f + hf + 26.0f + SF_PAD_V;
}

float series_quotes_draw(GfxRect r) {
  char source2[300];
  float y;
  int i;
  // THE PROVENANCE AND THE LANGUAGE go in the header. An English line under an app in
  // Portuguese without a notice looks like a translation defect; and Wikiquote is transcribed
  // by people, so "may be trimmed" is not modesty, it is the state of the source.
  if (pageWq[0])
    snprintf(source2, sizeof source2,
             i18n("Wikiquote (%s) · “%s” — transcribed by contributors, may be trimmed"),
             emPortuguese ? "pt" : "en", pageWq);
  else
    snprintf(source2, sizeof source2, "%s", i18n("Wikiquote"));
  y = r.y + header(r, "Quotes", source2);

  if (nPhrases == 0) {
    // TWO DIFFERENT STATES, stated differently. "There is no page on Wikiquote" is
    // a fact about the source; "loading" is a state of ours.
    //
    // The empty state is the COMMON one in series (see the coverage measured in
    // series_quotes.h), so it cannot look like a failure: it breaks into two
    // lines instead of ending in an ellipsis.
    //
    // IT STARTS FLUSH WITH THE MARGIN (r.x), and not in the lines' column. Before it came
    // with the SF_WILL gutter "to land in the same column that the lines would land in", and the
    // empty-state capture refuted the argument: there is NO line on
    // screen to align with, and what is left is a line indented 56 px under a
    // header flush with the margin, beside a sheet panel whose empty
    // sentence is flush with the margin. The indent only read as misalignment. The quote mark
    // column exists to make room for the quote mark; without a quote mark, it doesn't exist.
    const char *s = series_quotes_loading()
                      ? "Loading…"
                      : "This title has no quotes page on Wikiquote";
    return y - r.y + sfBlock(TXT_BODY, s, 150, 153, 162,
                             r.x, y, r.w, 34.0f, 2, 1);
  }

  for (i = 0; i < nPhrases; i++) {
    int sel = (i == selected);
    // Almost white text outside focus, almost black inside it. The attribution
    // stays one step fainter on both sides: it is credit, not a line.
    //
    // THE ATTRIBUTION GRAY ON FOCUS IS 62, and not 86. Since the surface
    // became settings_accent(), it can be the violet #ab47bc, which is the
    // darkest in the theme table (6.6:1 against the background, says settings.c): an
    // 86 on top of it nearly merges with the surface itself. 62 is the same value
    // that the Agenda uses on the focused row's secondary line (AG_TEXTO_ESCURO is
    // 20, its secondary is 62) — it withstands the darkest theme and remains
    // a step lighter below the 18 of the line.
    int cr = sel ? settings_ink_focus() : 232, cg = sel ? settings_ink_focus() : 234, cb = sel ? settings_ink_focus() : 240;
    int ar = sel ? settings_ink_focus2() : 150, ag = sel ? settings_ink_focus2() : 153, ab = sel ? settings_ink_focus2() : 162;
    float largText = r.w - SF_WILL - 24.0f;
    float heightText, contentH;
    float xText = r.x + SF_WILL;
    TxtLine attr = { 0, 0, 0 };
    char signature[SF_WHO + 8];

    // MEASURES BEFORE PAINTING: the focus surface follows the text, and not the
    // other way around — a one-line quote inside a three-line surface reads
    // as a layout error. The measure comes from the SAME sfBlock that draws.
    heightText = sfBlock(TXT_CALLOUT, phrases[i].text, cr, cg, cb,
                          xText, y, largText, SF_LEAD, SF_LINES, 0);
    contentH = heightText;
    // A MISSING ATTRIBUTION LEAVES NO HOLE: half of Wikiquote's lines
    // don't say who spoke (series_quotes_who() returns ""), and here that reserves no
    // space nor shifts the next quotation — the height is added only when it exists.
    if (phrases[i].who[0]) {
      snprintf(signature, sizeof signature, "— %s", phrases[i].who);
      attr = txt_line_cut(TXT_DET_META2, signature, ar, ag, ab, 255,
                              largText);
      contentH += SF_ATTR + (float)attr.h;
    }

    // FOCUS: FILLED light surface with dark text, without an outline, in a
    // STEP. It is the vocabulary decided on 16/09 and written in layout.h. It
    // advances SF_PAD_H to the left to swallow the quote mark column: a
    // surface that started at the text column would leave the selected line's quote mark
    // light on light, invisible.
    //
    // OUTSIDE FOCUS THERE IS NO SURFACE AT ALL. The 0.05 alpha of the previous version
    // was what made the six lines read as six conversation bubbles.
    //
    // THE SURFACE COLOR IS settings_accent(), and NOT a hard-coded white. It was
    // hard-coded at (0.94 0.94 0.96) and went unnoticed because the factory
    // theme IS white — the defect would only appear on the TV of someone who changed the theme,
    // where this would be the only focus surface in the entire app
    // that ignores the choice. layout.h states the rule in so many words in the comment
    // of NV_COR_FOCO ("FOCO = preenchimento na COR DE REALCE (settings_accent,
    // branco por padrao) com texto escuro, SEM anel"), and streams.c, schedule_ui.c,
    // saved_panel.c and settings.c all call settings_accent here.
    if (sel) {
      GfxRect box;
      float ar_, ag_, ab_;
      settings_accent(&ar_, &ag_, &ab_);
      box.x = r.x - SF_PAD_H;
      box.y = y - SF_PAD_V;
      box.w = r.w + SF_PAD_H;
      box.h = contentH + SF_PAD_V * 2.0f;
      // gfx_color's radius is a FRACTION OF THE HEIGHT, not pixels: 14 px only become 14 px
      // after being divided by this quotation's live height, which changes with the
      // number of lines.
      gfx_color(box, 14.0f / box.h, ar_, ag_, ab_, 1.0f);
    }

    { TxtLine quote = txt_line(TXT_TITLE1, "\xe2\x80\x9c", cr, cg, cb, 255);
      // The quote mark goes down SF_QUOTE_Y so its drawing aligns with the line's FIRST LINE
      // : the glyph lives at the top of the 76 px font's box, and the line is
      // 28.
      txt_draw_alpha(quote, r.x - 8.0f, y + SF_QUOTE_Y, sel ? 0.20f : 0.24f); }

    sfBlock(TXT_CALLOUT, phrases[i].text, cr, cg, cb,
            xText, y, largText, SF_LEAD, SF_LINES, 1);
    if (attr.h) txt_draw(attr, xText, y + heightText + SF_ATTR);

    y += contentH + SF_PAD_V * 2.0f;
    // RULE in the middle of the gap, and never after the last one: a rule under the last
    // item promises a line that doesn't exist.
    //
    // AND NEVER TOUCHING THE FOCUSED QUOTATION, on BOTH sides. The first version
    // only had the end-of-list condition, and the capture showed the defect: the
    // rule ABOVE vanished by itself — it is drawn in the previous pass of the loop and
    // the focus surface, drawn afterwards, went over it — while the one BELOW
    // stayed. The selected item was born with a stroke on one side only, an
    // asymmetry that reads as a drawing failure before it reads as focus.
    // It could have been solved by painting the surface before the rule; it was
    // solved by REMOVING BOTH, which is what the drawing means: the light
    // surface already separates this quotation from its neighbors, and a rule touching it
    // would be the same work done twice.
    if (i + 1 < nPhrases && !sel && i + 1 != selected)
      sfFillet(r.x, y + SF_GAP * 0.5f, r.w);
    y += SF_GAP;
  }
  return y - r.y - SF_GAP;
}

// THE SHEET BESIDE IT HAS TO LOOK LIKE THE SAME SCREEN. It remains what it was —
// a table of label and value, and the owner said it is good — so what changes
// here is only what tied it to the old drawing of the quotes:
//
//   THE LABEL GOES UP TO TXT_DET_META2 (23). It was at TXT_CAPTION (22), below
//     the 23 px floor that text.c records as the tvOS minimum for TEXT — and
//     now it is the SAME style as the quotation's attribution and the
//     provenance line. Three things with the same function (saying where it came from) in the same
//     size: that is what makes the two panels read as a single screen.
//   THE SAME RULE between fields, in the same gray and the same alpha.
//   THE SAME vertical RHYTHM as the quotes panel.
//
// The label column shrank from 220 to 196: in the narrow panel on the right
// (592 px in the capture) every pixel that leaves the label goes into the awards list,
// which is the value that wraps the most.
float series_quotes_draw_facts(GfxRect r) {
  float y = r.y + header(r, "Production facts",
                            i18n("Wikidata fields — not trivia written by us"));
  int i;
  if (nFacts == 0) {
    const char *s = series_quotes_loading()
                      ? "Loading…"
                      : "Wikidata has none of these fields for this title";
    return y - r.y + sfBlock(TXT_BODY, s, 150, 153, 162, r.x, y, r.w, 34.0f, 2, 1);
  }
  for (i = 0; i < nFacts; i++) {
    TxtLine rot = txt_line_cut(TXT_DET_META2, facts[i].label2,
                                   150, 153, 162, 255, 188.0f);
    float xv = r.x + 196.0f;
    float h;
    txt_draw(rot, r.x, y + 2.0f);
    // The value WRAPS INTO LINES: the awards and locations list easily exceeds
    // one line. Now with an ellipsis when it overflows the four — before,
    // txt_block cut dead and the last award ended in the middle.
    h = sfBlock(TXT_BODY, facts[i].value, 226, 228, 236, xv, y,
                r.w - 196.0f, 34.0f, 4, 1);
    y += (h > (float)rot.h ? h : (float)rot.h) + SF_GAP * 0.5f;
    if (i + 1 < nFacts) sfFillet(r.x, y, r.w);
    y += SF_GAP * 0.5f;
  }
  return y - r.y - SF_GAP * 0.5f;
}
