// The rule that matters: WITHOUT a preference, nothing is filtered. The opposite of this
// (two languages hardcoded) is what left Spanish speakers with no subtitle
// at all, in silence.
//
//   cc tests/langs.c src/langs.c -Isrc -o /tmp/t-linguas && /tmp/t-linguas
#include "langs.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void ok(const char *what, int cond) {
  if (!cond) { printf("FAILED: %s\n", what); failures++; }
}

int main(void) {
  // With no preference at all: everything passes, including a language the table does not
  // even know.
  ok("empty accepts english",   lang_match("en", ""));
  ok("empty accepts korean",  lang_match("kor", ""));
  ok("empty accepts galician",   lang_match("glg", ""));

  // Variants of the same language match each other, in both ISO families.
  ok("pt matches por",   lang_match("por", "pt"));
  ok("pt matches pob",   lang_match("pob", "pt"));
  ok("pt matches pt-BR", lang_match("pt-BR", "pt"));
  ok("en matches eng",   lang_match("eng", "en"));
  ok("es does NOT match pt", !lang_match("spa", "pt"));

  // Code unknown to both sides: raw comparison, without inventing.
  ok("glg matches glg",  lang_match("glg", "glg"));
  ok("glg doesn't match cat",  !lang_match("glg", "cat"));

  // Names for the screen.
  ok("nome de pob", !strcmp(lang_name("pob"), "Portuguese (Brazil)"));
  ok("nome de pt-PT", !strcmp(lang_name("pt-PT"), "Portuguese (Portugal)"));
  ok("nome de spa", !strcmp(lang_name("spa"), "Spanish"));
  // With no name in the table, the CODE in uppercase — says more than "Legenda 3".
  ok("nome de glg", !strcmp(lang_name("glg"), "GLG"));

  ok("grupo BR junta pob e pt-BR",
     !strcmp(lang_group_code("pob"), lang_group_code("pt-BR")));
  ok("grupo BR junta ptbr e br",
     !strcmp(lang_group_code("ptbr"), lang_group_code("br")));
  ok("grupo Portugal separado do Brasil",
     strcmp(lang_group_code("pt-PT"), lang_group_code("pob")) != 0);
  ok("Portuguese group without region kept apart",
     strcmp(lang_group_code("por"), lang_group_code("pob")) != 0);
  ok("grupo ingles junta ISO 639-1 e 2",
     !strcmp(lang_group_code("en"), lang_group_code("eng")));

  // The web app's sentinels become "no filter", never an invented language.
  lang_account_audio("DEVICE");   ok("DEVICE = no filter",  !lang_audio()[0]);
  lang_account_audio("DEFAULT");  ok("DEFAULT = no filter", !lang_audio()[0]);
  lang_account_subtitle("off");    ok("off = no filter",     !lang_subtitle()[0]);
  lang_account_subtitle("es");     ok("es entra",             !strcmp(lang_subtitle(), "es"));

  // This TV's choice beats the account's, and going back to "" gives control back to it.
  lang_local_subtitle("fr");     ok("local vence a conta",  !strcmp(lang_subtitle(), "fr"));
  lang_local_subtitle("");       ok("no local, back to the account", !strcmp(lang_subtitle(), "es"));

  // "Todas" on screen and "*" in the code, and it has to mean NO FILTER.
  lang_local_subtitle("*");      ok("* = no filter",       !lang_subtitle()[0]);

  // #129: the preferred subtitle TURNS ON by itself. Embedded before the addon's;
  // waits while the embedded languages may still arrive; never turns on without a
  // preference or with "none".
  { const char *emb[] = { "por", "eng" }, *noTag[] = { "", "" };
    const char *add[] = { "pt-br", "en" };
    ok("auto: embutida en", lang_subtitle_auto("en", emb, 2, 1, add, 2, 1) == 1);
    ok("auto: embedded even with the probe open",
       lang_subtitle_auto("en", emb, 2, 0, add, 2, 0) == 1);
    ok("auto: espera a sonda do MKV",
       lang_subtitle_auto("en", noTag, 2, 0, add, 2, 1) == LANG_AUTO_WAIT);
    ok("auto: addon when the file doesn't have one",
       lang_subtitle_auto("en", noTag, 2, 1, add, 2, 1) == 3);
    ok("auto: pt aceita pt-br do addon",
       lang_subtitle_auto("pt", NULL, 0, 1, add, 2, 1) == 0);
    ok("auto: waits for the addons thread",
       lang_subtitle_auto("es", emb, 2, 1, add, 2, 0) == LANG_AUTO_WAIT);
    ok("auto: nothing in es",
       lang_subtitle_auto("es", emb, 2, 1, add, 2, 1) == LANG_AUTO_NOTHING);
    ok("auto: no preference doesn't turn on",
       lang_subtitle_auto("", emb, 2, 1, add, 2, 1) == LANG_AUTO_NOTHING);
    ok("auto: none doesn't turn on",
       lang_subtitle_auto("none", emb, 2, 1, add, 2, 1) == LANG_AUTO_NOTHING); }

  // Audio: the track in the wanted language, whichever the file starts on.
  { const char *cz[] = { "cze", "eng" }, *none[] = { "", "" };
    ok("audio: English after a Czech dub", lang_audio_auto("en", cz, 2, 0) == 1);
    ok("audio: the right one stays", lang_audio_auto("cs", cz, 2, 0) == LANG_AUTO_NOTHING);
    ok("audio: no track of that language, no switch", lang_audio_auto("ja", cz, 2, 0) == LANG_AUTO_NOTHING);
    ok("audio: untagged tracks are left alone", lang_audio_auto("en", none, 2, 0) == LANG_AUTO_NOTHING);
    ok("audio: no preference, no switch", lang_audio_auto("", cz, 2, 0) == LANG_AUTO_NOTHING); }

  // "Original" waits for its answer; any other choice does not.
  lang_local_audio("~"); lang_local_subtitle("en");
  lang_original_wait();
  ok("original: awaited", lang_audio_waits() && !lang_subtitle_waits() && !lang_audio()[0]);
  lang_set_original("ja");
  ok("original: answered", !lang_audio_waits() && !strcmp(lang_audio(), "ja"));
  lang_original_wait();
  ok("original: a new title forgets the last one's", !lang_audio()[0]);
  lang_set_original("");
  ok("original: nobody knows, nobody waits", !lang_audio_waits() && !lang_audio()[0]);
  lang_local_audio(""); lang_local_subtitle("");
  // What TMDB writes against what files write.
  ok("both Czech codes", lang_match("ces", "cs") && lang_match("cze", "cs"));
  ok("Cantonese", lang_match("chi", "cn"));
  ok("Persian and Slovak", lang_match("per", "fa") && lang_match("slo", "sk") && !lang_match("slo", "sl"));

  // Favorites filter explicit variants without hiding generic Portuguese tracks
  // whose region the addon did not report.
  lang_favorites_set(1 << 0); // Brasil
  ok("favorito BR inclui pob", lang_subtitle_visible("pob"));
  ok("favorito BR inclui generico", lang_subtitle_visible("por"));
  ok("favorito BR exclui Portugal", !lang_subtitle_visible("pt-PT"));
  ok("favorito BR exclui ingles", !lang_subtitle_visible("eng"));
  { const char *emb[] = { "pt-PT", "pt-BR" };
    ok("auto ignores Portugal outside the favorites",
       lang_subtitle_auto("pt", emb, 2, 1, NULL, 0, 1) == 1); }
  lang_favorites_set(1 << (lang_favorite_n() - 1)); // Portugal
  ok("favorito PT inclui Portugal", lang_subtitle_visible("pt-PT"));
  ok("favorito PT exclui Brasil", !lang_subtitle_visible("pt-BR"));
  lang_favorites_set(-1);
  ok("all show again", lang_subtitle_visible("eng"));

  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("linguas ok\n");
  return 0;
}
