// RECENT SEARCHES: disk, dedupe, cap, order and per-profile separation.
//
// profiles_active() belongs to THIS file (the test compiles only recent_searches.c and data.c):
// switching profile here is changing a variable, with no account or network — what is
// tested is that buscasrec re-reads the right file when the profile changes, not profiles.c.
//
// Each check that reads the disk goes through reload(): it toggles the profile to
// one that is not used and back, which forces ensure() to read the file again.
// Without that the test would only check the in-memory list and a broken write_out()
// would pass.
#include "recent_searches.h"
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int profile = 1;
int profiles_active(void) { return profile; }

static int failures;
static void check(const char *o_that, int ok) {
  printf("  %-58s %s\n", o_that, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}
static void reload(void) { int p = profile; profile = 99; recent_searches_n(); profile = p; }
static int exists(const char *name_str) {
  char *b = data_read(name_str);
  int e = b != NULL;
  free(b);
  return e;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  char t[32];
  int i;
  if (!dir || !*dir) { puts("NUVIO_DADOS nao definido"); return 2; }
  data_start(dir);
  if (strcmp(data_dir(), dir)) { puts("dados_dir nao e a pasta do teste"); return 2; }

  puts("regras de entrada:");
  check("vazio no comeco", recent_searches_n() == 0);
  check("1 caractere recusado", !recent_searches_register("a") && recent_searches_n() == 0);
  check("so espacos recusado", !recent_searches_register("   x  ") && recent_searches_n() == 0);
  check("2 caracteres aceito", recent_searches_register("up") && recent_searches_n() == 1);
  recent_searches_register("  matrix  ");
  check("pontas aparadas", !strcmp(recent_searches_term(0), "matrix"));
  recent_searches_register("dune");
  check("mais recente primeiro", !strcmp(recent_searches_term(0), "dune") &&
                                   !strcmp(recent_searches_term(1), "matrix") &&
                                   !strcmp(recent_searches_term(2), "up"));
  recent_searches_register("MATRIX ");
  check("repetido sem caixa sobe, sem duplicar",
          recent_searches_n() == 3 && !strcmp(recent_searches_term(0), "MATRIX") &&
          !strcmp(recent_searches_term(1), "dune") && !strcmp(recent_searches_term(2), "up"));
  reload();
  check("ordem sobrevive ao disco",
          recent_searches_n() == 3 && !strcmp(recent_searches_term(0), "MATRIX") &&
          !strcmp(recent_searches_term(2), "up"));
  check("arquivo e buscas-p1.txt", exists("buscas-p1.txt"));

  puts("teto de 10:");
  recent_searches_clear();
  for (i = 0; i < 13; i++) { snprintf(t, sizeof t, "termo %02d", i); recent_searches_register(t); }
  reload();
  check("no maximo 10", recent_searches_n() == RECENT_SEARCHES_MAX);
  check("topo e o ultimo registrado", !strcmp(recent_searches_term(0), "termo 12"));
  check("os 3 mais antigos cairam", !strcmp(recent_searches_term(9), "termo 03"));
  recent_searches_register("termo 05");
  reload();
  check("repetido no meio sobe e a conta fica 10",
          recent_searches_n() == 10 && !strcmp(recent_searches_term(0), "termo 05") &&
          !strcmp(recent_searches_term(1), "termo 12") && !strcmp(recent_searches_term(9), "termo 03"));

  puts("remover:");
  recent_searches_remove(1);
  reload();
  check("remove so o termo pedido", recent_searches_n() == 9 &&
          !strcmp(recent_searches_term(0), "termo 05") && !strcmp(recent_searches_term(1), "termo 11"));
  recent_searches_remove(42);
  check("indice fora da faixa nao mexe", recent_searches_n() == 9);
  recent_searches_clear();
  reload();
  check("limpar zera e apaga o arquivo", recent_searches_n() == 0 && !exists("buscas-p1.txt"));

  puts("arquivo editado a mao:");
  data_write("buscas-p1.txt", "# cabecalho\nabc\n\nx\nABC\n  def  \n");
  reload();
  check("saneado: sem curto, sem duplicata, aparado",
          recent_searches_n() == 2 && !strcmp(recent_searches_term(0), "abc") &&
          !strcmp(recent_searches_term(1), "def"));

  puts("perfis:");
  recent_searches_clear();
  recent_searches_register("do perfil um");
  profile = 2;
  check("perfil 2 nao ve o do 1", recent_searches_n() == 0);
  recent_searches_register("do perfil dois");
  profile = 1;
  check("perfil 1 ve so o seu", recent_searches_n() == 1 &&
          !strcmp(recent_searches_term(0), "do perfil um"));
  profile = 2;
  check("perfil 2 ve so o seu", recent_searches_n() == 1 &&
          !strcmp(recent_searches_term(0), "do perfil dois"));
  profile = 0;
  recent_searches_register("sem perfil");
  check("perfil 0 grava em buscas.txt", exists("buscas.txt"));

  puts("sair da conta:");
  recent_searches_forget();
  check("arquivos de todos os perfis apagados",
          !exists("buscas.txt") && !exists("buscas-p1.txt") && !exists("buscas-p2.txt"));
  profile = 1;
  check("perfil 1 volta vazio", recent_searches_n() == 0);

  if (failures) { printf("FALHOU: %d\n", failures); return 1; }
  puts("PASS: buscas recentes");
  return 0;
}
