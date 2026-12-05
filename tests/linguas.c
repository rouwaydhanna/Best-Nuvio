// The rule that matters: WITHOUT a preference, nothing is filtered. The opposite of this
// (two languages hardcoded) is what left Spanish speakers with no subtitle
// at all, in silence.
//
//   cc tests/linguas.c src/linguas.c -Isrc -o /tmp/t-linguas && /tmp/t-linguas
#include "linguas.h"
#include <stdio.h>
#include <string.h>

static int falhas;
static void ok(const char *oque, int cond) {
  if (!cond) { printf("FALHOU: %s\n", oque); falhas++; }
}

int main(void) {
  // With no preference at all: everything passes, including a language the table does not
  // even know.
  ok("vazio aceita ingles",   ling_casa("en", ""));
  ok("vazio aceita coreano",  ling_casa("kor", ""));
  ok("vazio aceita galego",   ling_casa("glg", ""));

  // Variants of the same language match each other, in both ISO families.
  ok("pt casa com por",   ling_casa("por", "pt"));
  ok("pt casa com pob",   ling_casa("pob", "pt"));
  ok("pt casa com pt-BR", ling_casa("pt-BR", "pt"));
  ok("en casa com eng",   ling_casa("eng", "en"));
  ok("es NAO casa com pt", !ling_casa("spa", "pt"));

  // Codigo desconhecido pelos dois lados: comparacao crua, sem inventar.
  ok("glg casa com glg",  ling_casa("glg", "glg"));
  ok("glg nao casa cat",  !ling_casa("glg", "cat"));

  // Names for the screen.
  ok("nome de pob", !strcmp(ling_nome("pob"), "Português (Brasil)"));
  ok("nome de pt-PT", !strcmp(ling_nome("pt-PT"), "Português (Portugal)"));
  ok("nome de spa", !strcmp(ling_nome("spa"), "Espanhol"));
  // With no name in the table, the CODE in uppercase — says more than "Legenda 3".
  ok("nome de glg", !strcmp(ling_nome("glg"), "GLG"));

  ok("grupo BR junta pob e pt-BR",
     !strcmp(ling_grupo_codigo("pob"), ling_grupo_codigo("pt-BR")));
  ok("grupo BR junta ptbr e br",
     !strcmp(ling_grupo_codigo("ptbr"), ling_grupo_codigo("br")));
  ok("grupo Portugal separado do Brasil",
     strcmp(ling_grupo_codigo("pt-PT"), ling_grupo_codigo("pob")) != 0);
  ok("grupo portugues sem regiao separado",
     strcmp(ling_grupo_codigo("por"), ling_grupo_codigo("pob")) != 0);
  ok("grupo ingles junta ISO 639-1 e 2",
     !strcmp(ling_grupo_codigo("en"), ling_grupo_codigo("eng")));

  // The web app's sentinels become "no filter", never an invented language.
  ling_conta_audio("DEVICE");   ok("DEVICE = sem filtro",  !ling_audio()[0]);
  ling_conta_audio("DEFAULT");  ok("DEFAULT = sem filtro", !ling_audio()[0]);
  ling_conta_legenda("off");    ok("off = sem filtro",     !ling_legenda()[0]);
  ling_conta_legenda("es");     ok("es entra",             !strcmp(ling_legenda(), "es"));

  // This TV's choice beats the account's, and going back to "" gives control back to it.
  ling_local_legenda("fr");     ok("local vence a conta",  !strcmp(ling_legenda(), "fr"));
  ling_local_legenda("");       ok("sem local, volta a conta", !strcmp(ling_legenda(), "es"));

  // "Todas" on screen and "*" in the code, and it has to mean NO FILTER.
  ling_local_legenda("*");      ok("* = sem filtro",       !ling_legenda()[0]);

  // #129: the preferred subtitle TURNS ON by itself. Embedded before the addon's;
  // waits while the embedded languages may still arrive; never turns on without a
  // preference or with "none".
  { const char *emb[] = { "por", "eng" }, *semEtiqueta[] = { "", "" };
    const char *add[] = { "pt-br", "en" };
    ok("auto: embutida en", ling_legenda_auto("en", emb, 2, 1, add, 2, 1) == 1);
    ok("auto: embutida mesmo com a sonda aberta",
       ling_legenda_auto("en", emb, 2, 0, add, 2, 0) == 1);
    ok("auto: espera a sonda do MKV",
       ling_legenda_auto("en", semEtiqueta, 2, 0, add, 2, 1) == LING_AUTO_ESPERA);
    ok("auto: addon quando o arquivo nao tem",
       ling_legenda_auto("en", semEtiqueta, 2, 1, add, 2, 1) == 3);
    ok("auto: pt aceita pt-br do addon",
       ling_legenda_auto("pt", NULL, 0, 1, add, 2, 1) == 0);
    ok("auto: espera o fio dos addons",
       ling_legenda_auto("es", emb, 2, 1, add, 2, 0) == LING_AUTO_ESPERA);
    ok("auto: nada em es",
       ling_legenda_auto("es", emb, 2, 1, add, 2, 1) == LING_AUTO_NADA);
    ok("auto: sem preferencia nao liga",
       ling_legenda_auto("", emb, 2, 1, add, 2, 1) == LING_AUTO_NADA);
    ok("auto: none nao liga",
       ling_legenda_auto("none", emb, 2, 1, add, 2, 1) == LING_AUTO_NADA); }

  // Favorites filter explicit variants without hiding generic Portuguese tracks
  // whose region the addon did not report.
  ling_favoritos_definir(1 << 0); // Brasil
  ok("favorito BR inclui pob", ling_legenda_visivel("pob"));
  ok("favorito BR inclui generico", ling_legenda_visivel("por"));
  ok("favorito BR exclui Portugal", !ling_legenda_visivel("pt-PT"));
  ok("favorito BR exclui ingles", !ling_legenda_visivel("eng"));
  { const char *emb[] = { "pt-PT", "pt-BR" };
    ok("auto ignora Portugal fora dos favoritos",
       ling_legenda_auto("pt", emb, 2, 1, NULL, 0, 1) == 1); }
  ling_favoritos_definir(1 << (ling_favorito_n() - 1)); // Portugal
  ok("favorito PT inclui Portugal", ling_legenda_visivel("pt-PT"));
  ok("favorito PT exclui Brasil", !ling_legenda_visivel("pt-BR"));
  ling_favoritos_definir(-1);
  ok("todos voltam a aparecer", ling_legenda_visivel("eng"));

  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("linguas ok\n");
  return 0;
}
