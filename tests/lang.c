// Is the translation table SORTED and does it answer? Those are the only two ways for
// it to fail: out of order, the binary search misses silently, and a missing
// key returns the Portuguese without warning.
//
//   cc tests/lang.c src/lang.c -Isrc -I/opt/homebrew/include \
//      -o /tmp/t-idioma && /tmp/t-idioma
// The Homebrew -I is because of settings.h, which includes SDL only for the event
// type; no SDL is called by this test.
#include "lang.h"
#include <stdio.h>
#include <string.h>

// Stubs: the test does not bring up all of settings.c just to know the language.
static int english = 1;
int settings_lang_english(void) { return english; }

static int failures;
static void check(const char *pt, const char *expected) {
  const char *r = i18n(pt);
  if (strcmp(r, expected) != 0) {
    printf("FALHOU: \"%s\" -> \"%s\" (esperava \"%s\")\n", pt, r, expected);
    failures++;
  }
}

int main(void) {
  // One from each screen, including ones with an accent in the middle and escaped quotes.
  check("Continuar assistindo", "Continue Watching");
  check("Ajustes", "Settings");
  check("Quem está assistindo?", "Who's watching?");
  check("Nenhuma fonte direta disponível. Use Recarregar para tentar novamente.",
          "No direct source available. Use Reload to try again.");
  check("Este add-on não trouxe fontes para este título.",
          "This add-on returned no sources for this title.");
  check("Nenhuma fonte corresponde aos filtros.",
          "No source matches the filters.");
  check("Ficção científica", "Science Fiction");
  check("Sáb", "Sat");
  check("Mostrar \"Continuar assistindo\"", "Show \"Continue Watching\"");

  // The parental guide's badges: they are not literals at the draw site (they come from
  // parental_label/parental_gravity), so the static sweep does not
  // cover them. They stayed in Portuguese until v1.0.35 for that reason.
  check("Nudez", "Nudity");
  check("Violência", "Violence");
  check("Leve", "Mild");
  check("Moderado", "Moderate");
  check("Severo", "Severe");

  // Captions assembled with %s: the finished sentence never matches a key, so the
  // Portuguese part has to be translated BEFORE going into the format.
  check("Seleção do seu catálogo", "A selection from your catalog");
  check("Conhecido por  %s", "Known for  %s");

  // No key: returns the text itself. It is the case of every movie title.
  check("Blade Runner 2049", "Blade Runner 2049");
  check("", "");

  // In Portuguese NOTHING is translated, not even what is in the table.
  english = 0;
  check("Ajustes", "Ajustes");
  check("Continuar assistindo", "Continuar assistindo");
  english = 1;

  if (failures) { printf("%d falha(s)\n", failures); return 1; }
  printf("idioma ok\n");
  return 0;
}
