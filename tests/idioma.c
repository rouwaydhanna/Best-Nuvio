// Is the translation table SORTED and does it answer? Those are the only two ways for
// it to fail: out of order, the binary search misses silently, and a missing
// key returns the Portuguese without warning.
//
//   cc tests/idioma.c src/idioma.c -Isrc -I/opt/homebrew/include \
//      -o /tmp/t-idioma && /tmp/t-idioma
// The Homebrew -I is because of ajustes.h, which includes SDL only for the event
// type; no SDL is called by this test.
#include "idioma.h"
#include <stdio.h>
#include <string.h>

// Stubs: the test does not bring up all of ajustes.c just to know the language.
static int ingles = 1;
int ajustes_idioma_ingles(void) { return ingles; }

static int falhas;
static void confere(const char *pt, const char *esperado) {
  const char *r = i18n(pt);
  if (strcmp(r, esperado) != 0) {
    printf("FALHOU: \"%s\" -> \"%s\" (esperava \"%s\")\n", pt, r, esperado);
    falhas++;
  }
}

int main(void) {
  // One from each screen, including ones with an accent in the middle and escaped quotes.
  confere("Continuar assistindo", "Continue Watching");
  confere("Ajustes", "Settings");
  confere("Quem está assistindo?", "Who's watching?");
  confere("Nenhuma fonte direta disponível. Use Recarregar para tentar novamente.",
          "No direct source available. Use Reload to try again.");
  confere("Este add-on não trouxe fontes para este título.",
          "This add-on returned no sources for this title.");
  confere("Nenhuma fonte corresponde aos filtros.",
          "No source matches the filters.");
  confere("Ficção científica", "Science Fiction");
  confere("Sáb", "Sat");
  confere("Mostrar \"Continuar assistindo\"", "Show \"Continue Watching\"");

  // The parental guide's badges: they are not literals at the draw site (they come from
  // parental_rotulo/parental_gravidade), so the static sweep does not
  // cover them. They stayed in Portuguese until v1.0.35 for that reason.
  confere("Nudez", "Nudity");
  confere("Violência", "Violence");
  confere("Leve", "Mild");
  confere("Moderado", "Moderate");
  confere("Severo", "Severe");

  // Captions assembled with %s: the finished sentence never matches a key, so the
  // Portuguese part has to be translated BEFORE going into the format.
  confere("Seleção do seu catálogo", "A selection from your catalog");
  confere("Conhecido por  %s", "Known for  %s");

  // No key: returns the text itself. It is the case of every movie title.
  confere("Blade Runner 2049", "Blade Runner 2049");
  confere("", "");

  // In Portuguese NOTHING is translated, not even what is in the table.
  ingles = 0;
  confere("Ajustes", "Ajustes");
  confere("Continuar assistindo", "Continuar assistindo");
  ingles = 1;

  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("idioma ok\n");
  return 0;
}
