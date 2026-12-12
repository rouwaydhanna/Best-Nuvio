// TV Guide: the external EPG (epg.c) has to match the NAME the addon gives to the
// channel in the XMLTV grid, and answer "what is on now" and "what comes next".
//
// Minimal XMLTV template with the cases measured on the real FrostView:
//   - "Globo RJ" in the addon vs "Globo.RJ.br" in the grid (key by id);
//   - "RecordTV Paulista" vs "Record TV" (prefix after normalizing);
//   - "Canal Sony" vs "SONY" (useless word in the short variant);
//   - "H2" vs "History 2" (nickname from the table);
//   - "Sao.Paulo/SP..Cartoonito.br": regional id — the key comes out after the "..";
//   - "TV.Aparecida.(aberta).br": parenthesis does not go into the key;
//   - "SBT Thathi Vale": affiliate inherits the "sbt" network via the first token;
//   - "TV Cidade - RecordTV": substring — the longest key ("recordtv")
//     beats "record", and the same key on two channels is not ambiguity;
//   - channel "24h" with no schedule at all (never matches).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/epg.h"

// stubs for what epg.c references but the test does not exercise
char *net_download_bin(const char *u, int s, long *n) { (void)u;(void)s;(void)n; return 0; }
char *data_read(const char *n)        { (void)n; return 0; }
int   data_write_light(const char *n, const char *c) { (void)n;(void)c; return 1; }
void  data_mark_dirty(int l)        { (void)l; }
void  data_fs_lock(void)           {}
void  data_fs_free(void)          {}
char *data_path(char *d, unsigned t, const char *n) { (void)d;(void)t;(void)n; return 0; }
int   data_erase(const char *n)     { (void)n; return 0; }
const char *data_dir(void)           { return "/tmp"; }

static int failures;
static void check(const char *o_that, int ok) {
  printf("  %-64s %s\n", o_that, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

// Dates relative to now, in XMLTV format, so the test does not depend on the day.
static void xtvtime(char *dst, time_t t) {
  struct tm *m = gmtime(&t);
  strftime(dst, 24, "%Y%m%d%H%M%S +0000", m);
}

int main(void) {
  time_t now = time(NULL);
  char ini1[24], end1[24], ini2[24], end2[24], ini3[24], end3[24];
  char *xml;
  EpgProg p;

  xtvtime(ini1, now - 1800); xtvtime(end1, now + 1800);   // no ar
  xtvtime(ini2, now + 1800); xtvtime(end2, now + 5400);   // proximo
  xtvtime(ini3, now + 5400); xtvtime(end3, now + 7200);   // depois

  const char *template =
    "<?xml version=\"1.0\"?><tv>"
    "<channel id=\"Globo.RJ.br\"><display-name>Globo RJ</display-name></channel>"
    "<channel id=\"Record.TV.br\"><display-name>Record TV</display-name></channel>"
    "<channel id=\"Record.br\"><display-name>RECORD</display-name></channel>"
    "<channel id=\"SP..Record.TV.br\"><display-name>Record TV SP</display-name></channel>"
    "<channel id=\"Sony.br\"><display-name>SONY CHANNEL</display-name></channel>"
    "<channel id=\"History.2.br\"><display-name>History 2</display-name></channel>"
    "<channel id=\"Sao.Paulo/SP..Cartoonito.br\"><display-name>SP  Cartoonito HD</display-name></channel>"
    "<channel id=\"MG..TV.Aparecida.(aberta).br\"><display-name>MG  TV Aparecida</display-name></channel>"
    "<channel id=\"SBT.br\"><display-name>SBT</display-name></channel>"
    "<programme channel=\"Globo.RJ.br\" start=\"%s\" stop=\"%s\"><title>Jornal Nacional</title></programme>"
    "<programme channel=\"Globo.RJ.br\" start=\"%s\" stop=\"%s\"><title>Novela &amp; Cia</title></programme>"
    "<programme channel=\"Globo.RJ.br\" start=\"%s\" stop=\"%s\"><title>Filme da Noite</title></programme>"
    "<programme channel=\"Record.TV.br\" start=\"%s\" stop=\"%s\"><title>Jornal da Record</title></programme>"
    "</tv>";

  size_t cap = strlen(template) + 400;
  xml = malloc(cap);
  snprintf(xml, cap, template, ini1, end1, ini2, end2, ini3, end3, ini1, end1);

  check("processes the template without error", epg_xml_process(xml) == 4);

  { int g = epg_match("Globo RJ");
    check("Globo RJ matches by the id's form", g >= 0);
    check("agora = Jornal Nacional",
            g >= 0 && epg_now(g, now, &p) && !strcmp(p.title_text, "Jornal Nacional"));
    check("proximo = Novela & Cia (entidade decodificada)",
            g >= 0 && epg_next(g, now, 0, &p) && !strcmp(p.title_text, "Novela & Cia"));
    check("depois = Filme da Noite",
            g >= 0 && epg_next(g, now, 1, &p) && !strcmp(p.title_text, "Filme da Noite"));
  }
  check("RecordTV Paulista herda a grade Record TV",
          epg_match("RecordTV Paulista") >= 0);
  check("Canal Sony matches SONY CHANNEL",
          epg_match("Canal Sony") >= 0);
  check("H2 matches History 2 by nickname",
          epg_match("H2") >= 0);
  check("regional id Sao.Paulo/SP..Cartoonito matches",
          epg_match("Cartoonito") >= 0);
  check("parenthesis in the id doesn't break TV Aparecida",
          epg_match("TV Aparecida") >= 0);
  check("afiliada SBT Thathi Vale herda a rede sbt",
          epg_match("SBT Thathi Vale") >= 0);
  check("TV Cidade - RecordTV matches by the longest key",
          epg_match("TV Cidade - RecordTV") >= 0);
  check("24h channel without a schedule doesn't match",
          epg_match("Aladdin 24h") < 0);
  check("agora fora de canal valido devolve 0",
          !epg_now(9999, now, &p));

  if (failures) { printf("FAILED: %d check(s)\n", failures); return 1; }
  puts("PASS: EPG matches addon names with the schedule and answers now/next.");
  free(xml);
  return 0;
}
