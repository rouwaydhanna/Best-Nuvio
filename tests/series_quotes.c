// Quotes (Wikiquote) and production sheet (Wikidata): reading the SPARQL
// response, wikitext cleaning, extraction of the lines in the TWO formats that
// Wikiquote uses, and the disk cache — including the NEGATIVE CACHE, which is
// what stops a title with nothing from paying two requests per visit forever.
//
//   bash tests/series_quotes.sh
//
// It includes the .c, like tests/recommend.c: the parse and the thread are
// static. The .sh compiles everything EXCEPT src/series_quotes.c.
//
// THE WIKIDATA RESPONSE IS REAL, copied from query.wikidata.org on 16/09/2026.
// The fixture's WIKITEXT reproduces the MARKUP SHAPES observed on the real
// pages (`== Personagem ==` header with lines in `*`, from The Dark Knight
// (film); dialogue in `: '''Quem''': fala`, from Severance (TV series); the
// italic credits line; the [[File:…]] line) — it is what the parser has to
// handle. The TEXT of the lines is short and our own on purpose: what is under
// test is the markup, and copying whole Wikiquote pages into the repository is
// not necessary for that.
//
// WHERE IT WRITES: exclusively in NUVIO_DADOS, and it CHECKS before writing.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define net_download_with  test_net_with

#include "../src/series_quotes.c"

// --- NETWORK DOUBLE -----------------------------------------------------------

static int  nRequests, nSparql, nWiki;
static const char *respSparql, *respWiki;

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *test_net_with(const char *url, int sec, const char *const *cab) {
  (void)sec;
  nRequests++;
  // The identification header is not optional at Wikimedia; a request without it
  // comes back 403 and the symptom on screen would be "this title has nothing".
  if (!cab || !cab[0] || !strstr(cab[0], "User-Agent:")) {
    printf("FAILED: request without User-Agent\n");
    return NULL;
  }
  if (strstr(url, "query.wikidata.org")) { nSparql++; return dup(respSparql); }
  if (strstr(url, "wikiquote.org"))      { nWiki++;   return dup(respWiki); }
  return NULL;
}

// --- CONFERENCIAS ------------------------------------------------------------

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

static void wait_(void) {
  int k;
  for (k = 0; k < 2000 && series_quotes_loading(); k++) {
    struct timespec t = { 0, 2000000 };
    nanosleep(&t, NULL);
  }
  CHECK(!series_quotes_loading(), "the thread didn't finish in 4 s");
}

static void simulateBoot(void) {
  nPhrases = nFacts = selected = 0;
  imdbCurrent[0] = 0;
  imdbRequest[0] = 0;
  pageWq[0] = 0;
  emPortuguese = 0;
  abandon = 0;
}

// --- FIXTURES ----------------------------------------------------------------

// REAL response from query.wikidata.org for tt0903747 (Breaking Bad), 16/09/2026,
// COPIED BYTE BY BYTE — with the pretty-printing and all. The space in `"qe" : {`
// is NOT a detail: the first version of the reader looked for a raw `"qe":{`,
// passed with a compact hand-made fixture and returned ZERO against the real
// server, on every title. An invented fixture does not catch this kind of
// defect.
//
// Also note the several `"value"` entries in the document: that is why
// sparqlField needs to cut out the variable's object before searching.
static const char *SPARQL_BB =
  "{\n  \"head\" : {\n    \"vars\" : [ \"qe\", \"qp\", \"o\", \"ou\", \"b\","
  " \"bu\", \"n\", \"d\", \"loc\", \"pr\", \"em\", \"ba\" ]\n  },\n"
  "  \"results\" : {\n    \"bindings\" : [ {\n"
  "      \"qe\" : {\n        \"type\" : \"uri\",\n"
  "        \"value\" : \"https://en.wikiquote.org/wiki/Breaking_Bad\"\n      },\n"
  "      \"n\" : {\n        \"datatype\" : \"http://www.w3.org/2001/XMLSchema#decimal\",\n"
  "        \"type\" : \"literal\",\n        \"value\" : \"62\"\n      },\n"
  "      \"loc\" : {\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"Albuquerque\"\n      },\n"
  "      \"pr\" : {\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"Pr\xc3\xa9mio Peabody \xc2\xb7 Golden Globe Award de melhor s\xc3\xa9rie dram\xc3\xa1tica\"\n      },\n"
  "      \"em\" : {\n        \"xml:lang\" : \"pt\",\n        \"type\" : \"literal\",\n"
  "        \"value\" : \"AMC\"\n      }\n    } ]\n  }\n}";

// The same format, with an UNKNOWN currency in the budget and dollars in the
// box office: proves that a fact without a recognized unit is OMITTED instead
// of coming out as a nine-digit number with no currency.
static const char *SPARQL_CURRENCY =
  "{\n  \"results\" : {\n    \"bindings\" : [ {\n"
  "      \"o\" : { \"type\" : \"literal\", \"value\" : \"185000000\" },\n"
  "      \"ou\" : { \"type\" : \"uri\", \"value\" : \"http://www.wikidata.org/entity/Q999999\" },\n"
  "      \"b\" : { \"type\" : \"literal\", \"value\" : \"1006234167\" },\n"
  "      \"bu\" : { \"type\" : \"uri\", \"value\" : \"http://www.wikidata.org/entity/Q4917\" }\n"
  "    } ]\n  }\n}";

// Title with no item in Wikidata: one result row with ALL variables without a
// value. It is the case of most series (see the measurement in series_quotes.h).
static const char *SPARQL_EMPTY =
  "{\n  \"head\" : { \"vars\" : [ \"qe\" ] },\n"
  "  \"results\" : { \"bindings\" : [ { } ] }\n}";

// Wikitext: the markup shapes of the real pages, with short lines.
// Note what MUST be refused: the italic credits line, the file line, and the
// "Taglines" section.
static const char *WIKI =
  "{\"parse\":{\"title\":\"Fixture\",\"wikitext\":{\"*\":\""
  "{{italic title}}\\n"
  "[[File:Alguma imagem.jpg|thumb|upright|uma legenda de imagem bem comprida]]\\n"
  ": ''Directed by [[Alguem]]. Written by [[Alguem]] and [[Outro]].''\\n"
  "\\n== Comissario Gordon ==\\n"
  "* A cidade precisa de alguem em quem confiar, e nao de mais um vigilante.\\n"
  "* Ele aguenta, porque nao e o heroi de que precisamos <ref>nota</ref> agora.\\n"
  "\\n== Dialogo ==\\n"
  ": '''Detetive''': [olhando pela janela] Voce sabe o que vai acontecer aqui.\\n"
  ": '''Gordon''': {{small|Sei}} Sei, e mesmo assim vou ficar ate o fim disso.\\n"
  "\\n== Taglines ==\\n"
  "* Uma frase de cartaz que nao e fala de personagem nenhum, e sim publicidade.\\n"
  "\"}}}";

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");

  if (!dir || !dir[0]) {
    printf("series_quotes: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("seriefrases: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           data_dir(), dir);
    return 2;
  }

  // --- 1. sparqlField PICKS THE RIGHT VARIABLE ------------------------------
  // The document has "value" in every variable. A raw js_text would return the
  // first of them for any question — and the box office would show up as
  // "filming location" without anyone noticing.
  { char v[300];
    CHECK(sparqlField(SPARQL_BB, "qe", v, sizeof v) &&
            !strcmp(v, "https://en.wikiquote.org/wiki/Breaking_Bad"),
            "qe saiu \"%s\"", v);
    CHECK(sparqlField(SPARQL_BB, "em", v, sizeof v) && !strcmp(v, "AMC"),
            "em saiu \"%s\"", v);
    CHECK(sparqlField(SPARQL_BB, "n", v, sizeof v) && !strcmp(v, "62"),
            "n saiu \"%s\"", v);
    CHECK(!sparqlField(SPARQL_BB, "o", v, sizeof v),
            "missing budget became \"%s\"", v);
    CHECK(!sparqlField(SPARQL_EMPTY, "qe", v, sizeof v),
            "empty result returned a value"); }

  // --- 2. LIMPEZA DE WIKITEXTO ----------------------------------------------
  { char s[SF_TEXT];
    snprintf(s, sizeof s, "%s", "A [[w:Gotham|cidade]] precisa de [[Batman]].");
    clearWiki(s, sizeof s);
    CHECK(!strcmp(s, "A cidade precisa de Batman."), "ligacoes: \"%s\"", s);
    snprintf(s, sizeof s, "%s", "'''Muito''' ''bem'' {{small|dito}} agora<ref>x</ref>.");
    clearWiki(s, sizeof s);
    CHECK(!strcmp(s, "Muito bem agora."), "marcacao: \"%s\"", s);
    snprintf(s, sizeof s, "%s", "[olhando pela janela] Voce sabe.");
    clearWiki(s, sizeof s);
    CHECK(!strcmp(s, "Voce sabe."), "rubrica: \"%s\"", s); }

  // --- 3. EXTRACTION OF THE LINES, IN BOTH FORMATS --------------------------
  { SfPhrase c[32];
    int n, i, hasGordonSection = 0, hasDetective = 0;
    // Goes through the SAME unescape as the thread, and not a copy of it in the test.
    char *body_text = dup(WIKI);
    char *w = unescape(body_text);
    CHECK(w != NULL, "unescape didn't find the wikitext");
    n = w ? extractLines(w, c, 32) : 0;
    for (i = 0; i < n; i++) {
      if (!strcmp(c[i].who, "Comissario Gordon")) hasGordonSection = 1;
      if (!strcmp(c[i].who, "Detetive")) hasDetective = 1;
      // NOTHING that was refused may have gotten through.
      CHECK(!strstr(c[i].text, "Directed by"), "credit became a quote: %s", c[i].text);
      CHECK(!strstr(c[i].text, "thumb"), "image became a quote: %s", c[i].text);
      CHECK(!strstr(c[i].text, "cartaz"), "tagline became a quote: %s", c[i].text);
      CHECK(!strstr(c[i].text, "[["), "sobrou marcacao: %s", c[i].text);
      CHECK(!strstr(c[i].text, "{{"), "sobrou modelo: %s", c[i].text);
      CHECK(!strchr(c[i].text, '\''), "sobrou aspa de marcacao: %s", c[i].text);
    }
    CHECK(n == 4, "extraiu %d falas, esperava 4", n);
    CHECK(hasGordonSection, "the section didn't become the speaker's name");
    CHECK(hasDetective, "the bold before the colon didn't become the speaker");
    free(body_text); }

  // --- 4. UNKNOWN CURRENCY OMITS THE FACT ------------------------------------
  // A nine-digit number with no unit is worse than no fact at all.
  nRequests = nSparql = nWiki = 0;
  respSparql = SPARQL_CURRENCY;
  respWiki = NULL;
  simulateBoot();
  series_quotes_open("tt0468569");
  wait_();
  // THE LABEL IS CHECKED BY THE SAME i18n() THAT WROTE IT, not by the raw
  // Portuguese word. Reason measured on 16/09/2026: the test runs with
  // settings_lang_english() = 1 (nothing called settings_start, so the default
  // applies), and the day the language table gained { "Bilheteria", "Box
  // office" } this CONFERE started failing without a single line of
  // series_quotes.c having changed. A test that breaks when someone TRANSLATES a
  // word is checking the language, not the behavior — and the behavior here is
  // "the box office in dollars shows up, the budget in an unknown currency
  // disappears".
  { int i, hasOrc = 0, hasBil = 0;
    for (i = 0; i < series_quotes_n_facts(); i++) {
      if (!strcmp(series_quotes_fact_label(i), i18n("Budget"))) hasOrc = 1;
      if (!strcmp(series_quotes_fact_label(i), i18n("Box office"))) hasBil = 1;
    }
    CHECK(!hasOrc, "orcamento em moeda desconhecida foi mostrado");
    CHECK(hasBil, "box office in dollars didn't show"); }

  // --- 5. FULL FLOW: TWO REQUESTS, NOT ONE MORE -----------------------------
  nRequests = nSparql = nWiki = 0;
  respSparql = SPARQL_BB;
  respWiki = WIKI;
  simulateBoot();
  series_quotes_open("tt0903747:1:1");   // aceita a chave composta
  wait_();
  CHECK(nSparql == 1 && nWiki == 1, "pedidos: %d sparql, %d wikiquote",
          nSparql, nWiki);
  CHECK(series_quotes_n() == 4, "frases %d", series_quotes_n());
  CHECK(!strcmp(series_quotes_page(), "Breaking Bad"), "pagina \"%s\"",
          series_quotes_page());
  CHECK(series_quotes_em_portuguese() == 0, "marcou pt numa pagina en");
  CHECK(series_quotes_n_facts() >= 4, "fatos %d", series_quotes_n_facts());

  // --- 6. THE CACHE SURVIVES STARTUP ----------------------------------------
  simulateBoot();
  nRequests = nSparql = nWiki = 0;
  series_quotes_open("tt0903747");
  wait_();
  CHECK(nRequests == 0, "a segunda visita gastou %d pedidos", nRequests);
  CHECK(series_quotes_n() == 4, "frases do cache %d", series_quotes_n());
  CHECK(!strcmp(series_quotes_page(), "Breaking Bad"),
          "pagina do cache \"%s\"", series_quotes_page());
  { int i, found = 0;
    for (i = 0; i < series_quotes_n_facts(); i++)
      if (!strcmp(series_quotes_fact_value(i), "AMC")) found = 1;
    CHECK(found, "the network didn't come back from the cache"); }

  // --- 7. NEGATIVE CACHE ----------------------------------------------------
  // The common case, measured: most series have nothing. Without recording the
  // "nothing", every visit to those series pays two requests again.
  nRequests = nSparql = nWiki = 0;
  respSparql = SPARQL_EMPTY;
  respWiki = NULL;
  simulateBoot();
  series_quotes_open("tt7777777");
  wait_();
  CHECK(nSparql == 1 && nWiki == 0,
          "title with nothing: %d sparql, %d wikiquote (expected 1 and 0)",
          nSparql, nWiki);
  CHECK(series_quotes_n() == 0 && series_quotes_n_facts() == 0,
          "title with nothing brought %d quotes and %d facts",
          series_quotes_n(), series_quotes_n_facts());
  simulateBoot();
  nRequests = 0;
  series_quotes_open("tt7777777");
  wait_();
  CHECK(nRequests == 0, "the negative cache didn't take (%d requests)", nRequests);

  // --- 8. TRANSPORT FAILURE DOES NOT BECOME NEGATIVE CACHE ------------------
  // IT REALLY HAPPENED in the live check: query.wikidata.org timed out
  // (libcurl failure 28) and the previous version recorded "this title has
  // nothing" — which would have been valid for 30 days. Without a response there
  // is no fact to store, and the next visit MUST try again.
  nRequests = nSparql = nWiki = 0;
  respSparql = NULL;                 /* net_download_with devolve NULL em falha */
  respWiki = NULL;
  simulateBoot();
  series_quotes_open("tt5555555");
  wait_();
  CHECK(nSparql == 1, "%d requests on failure, expected 1", nSparql);
  simulateBoot();
  nRequests = nSparql = 0;
  respSparql = SPARQL_EMPTY;
  series_quotes_open("tt5555555");
  wait_();
  CHECK(nSparql == 1, "the failure became a negative cache (%d requests on the 2nd visit)",
          nSparql);

  // --- 9. CACHE VENCIDO ------------------------------------------------------
  { char name_str[64], path_str[600], buf[200];
    FILE *f;
    nameFile(name_str, sizeof name_str, "tt6666666");
    snprintf(buf, sizeof buf, "%s\n%lld\t\t0\n", SF_FILE_V,
             (long long)time(NULL) - (long long)(SF_VALIDITY_DAYS + 1) * 86400);
    data_path(path_str, sizeof path_str, name_str);
    f = fopen(path_str, "w");
    CHECK(f != NULL, "couldn't write the expired cache");
    if (f) { fputs(buf, f); fclose(f); }
    simulateBoot();
    nRequests = 0;
    respSparql = SPARQL_EMPTY;
    series_quotes_open("tt6666666");
    wait_();
    CHECK(nRequests == 1, "cache vencido foi usado (%d pedidos)", nRequests); }

  printf(failures ? "series_quotes: %d failure(s)\n" : "seriefrases: ok\n", failures);
  return failures ? 1 : 0;
}
