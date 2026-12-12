// Does the home row order coming from the account arrive the right way round?
//
// This test exists because EVERY defect in this area is silent. An order that
// isn't applied gives no error: the person just thinks the TV ignores what they
// arranged in the web app. And the opposite defect is worse — applying the raw
// remote order removes the catalogs that came to exist after it was saved, and
// the symptom measured on the OLED65C9 was `{"localItems":54,"remoteItems":43}`
// on every boot, with the home rewritten and reinvalidated without ever
// converging.
//
// The cases below are the Annex C1 contract, in the order it describes it.
#include <stdio.h>
#include <string.h>
#include "cat_order.h"

static int failures;

static void check(const char *o_that, int got, int expected) {
  int ok = got == expected;
  printf("  %-56s %s (obtido %d, esperado %d)\n", o_that, ok ? "ok    " : "FALHOU",
         got, expected);
  if (!ok) failures++;
}

static void checkText(const char *o_that, const char *got, const char *expected) {
  int ok = !strcmp(got, expected);
  printf("  %-56s %s (obtido \"%s\", esperado \"%s\")\n", o_that,
         ok ? "ok    " : "FALHOU", got, expected);
  if (!ok) failures++;
}

// The union as discovery applies it: local keys in the order they already
// were, returned in the final order. Writes the result as "a,b,c" so it can be
// compared at once — half a right order is not a right order.
static void merge(const char *const *local, int n, char *dst, size_t size) {
  int out2[16], q, i;
  size_t k = 0;
  q = cat_order_merge(local, n, out2, 16);
  dst[0] = 0;
  for (i = 0; i < q; i++)
    k += (size_t)snprintf(dst + k, size - k, i ? ",%s" : "%s", local[out2[i]]);
}

int main(void) {
  char line[400];

  // Three catalogs this device really has, in the order the addons declared
  // them. "cinemeta_movie_top" is the one the account does NOT know: it was
  // installed after the order was saved.
  static const char *LOCAL[3] = {
    "xperience_movie_foryou", "cinemeta_movie_top", "cinemeta_series_trending"
  };

  printf("formato moderno (items[]):\n");
  // `order` deliberately out of order in the array: the field rules, not the
  // position. And `type` comes in UPPERCASE, which the web normalizes.
  check("resposta com ordem nova muda o estado", cat_order_read(
    "[{\"settings_json\":{\"items\":["
    "{\"addon_id\":\"cinemeta\",\"type\":\"SERIES\",\"catalog_id\":\"trending\",\"order\":1},"
    "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\",\"order\":0}"
    "]}}]"), 1);
  check("duas chaves na ordem da conta", cat_order_n(), 2);
  checkText("primeira", cat_order_key(0), "xperience_movie_foryou");
  checkText("segunda (type normalizado)", cat_order_key(1), "cinemeta_series_trending");

  printf("\nuniao, nao substituicao:\n");
  merge(LOCAL, 3, line, sizeof line);
  checkText("remoto primeiro, local desconhecido no FIM", line,
               "xperience_movie_foryou,cinemeta_series_trending,cinemeta_movie_top");

  printf("\nchave remota que nao existe local e ignorada:\n");
  {
    static const char *SO_ONE[1] = { "cinemeta_series_trending" };
    merge(SO_ONE, 1, line, sizeof line);
    checkText("nao inventa fileira que o aparelho nao tem", line,
                 "cinemeta_series_trending");
  }

  printf("\n`enabled` ausente significa LIGADO:\n");
  cat_order_forget();
  cat_order_read(
    "[{\"settings_json\":{\"items\":["
    "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":0},"
    "{\"addon_id\":\"xperience\",\"type\":\"movie\",\"catalog_id\":\"foryou\","
    "\"enabled\":false,\"order\":1}]}}]");
  check("sem `enabled` fica visivel",
          cat_order_hidden("cinemeta_movie_top", ""), 0);
  check("`enabled:false` fica oculta",
          cat_order_hidden("xperience_movie_foryou", ""), 1);
  check("catalogo ligado conta como escolhido",
          cat_order_selected("cinemeta_movie_top"), 1);
  check("catalogo desligado nao conta como escolhido",
          cat_order_selected("xperience_movie_foryou"), 0);

  printf("\nzero linhas da Home tambem e configuracao:\n");
  { unsigned rev = cat_order_revision();
    check("items vazio substitui a lista antiga", cat_order_read(
      "[{\"settings_json\":{\"items\":[]}}]"), 1);
    check("conta tem configuracao explicita", cat_order_has_config(), 1);
    check("nenhum catalogo selecionado", cat_order_n(), 0);
    check("revisao acompanha a troca", cat_order_revision() > rev, 1);
  }

  printf("\ncolecao tem chave propria (collection_<id>):\n");
  cat_order_forget();
  cat_order_read("[{\"settings_json\":{\"items\":["
               "{\"is_collection\":true,\"collection_id\":\"Awards\",\"order\":0},"
               "{\"is_collection\":true,\"order\":1}]}}]");
  check("colecao sem id nao entra (nao tem identidade)", cat_order_n(), 1);
  checkText("chave de colecao", cat_order_key(0), "collection_Awards");

  printf("\nformato legado (arrays de chaves soltas):\n");
  cat_order_forget();
  // `home_catalog_order` is the list's SECOND name: the first isn't here, and
  // the reader has to fall back to it instead of giving up. The DISABLE key is
  // the long one, with base and name — the same one the web writes from the
  // settings screen.
  check("blob legado e aceito", cat_order_read(
    "[{\"settings_json\":{"
    "\"home_catalog_order\":[\"cinemeta_series_trending\",\"xperience_movie_foryou\"],"
    "\"hidden_catalog_keys\":[\"https://x.tv/manifest.json_movie_foryou_For You\"]"
    "}}]"), 1);
  check("duas chaves na ordem", cat_order_n(), 2);
  merge(LOCAL, 3, line, sizeof line);
  checkText("ordem legada aplicada, local novo no fim", line,
               "cinemeta_series_trending,xperience_movie_foryou,cinemeta_movie_top");
  check("oculta pela chave de DESATIVAR",
          cat_order_hidden("xperience_movie_foryou",
                          "https://x.tv/manifest.json_movie_foryou_For You"), 1);
  check("outra fileira segue visivel",
          cat_order_hidden("cinemeta_movie_top", ""), 0);

  printf("\nresposta vazia NAO destroi a ordem local:\n");
  // The case that wipes someone's home. A blob with no order at all means "the
  // person never configured it", not "the person deleted everything".
  check("blob sem ordem nao muda nada", cat_order_read("[{\"settings_json\":{}}]"), 0);
  check("a ordem anterior continua de pe", cat_order_n(), 2);
  check("resposta vazia da RPC nao muda nada", cat_order_read("[]"), 0);
  check("a ordem anterior continua de pe", cat_order_n(), 2);
  merge(LOCAL, 3, line, sizeof line);
  checkText("e continua sendo aplicada", line,
               "cinemeta_series_trending,xperience_movie_foryou,cinemeta_movie_top");

  printf("\nmesma resposta duas vezes nao pede remontagem:\n");
  {
    static const char *BLOB =
      "[{\"settings_json\":{\"items\":["
      "{\"addon_id\":\"cinemeta\",\"type\":\"movie\",\"catalog_id\":\"top\",\"order\":0}]}}]";
    cat_order_forget();
    check("primeira leitura muda", cat_order_read(BLOB), 1);
    check("segunda leitura nao muda", cat_order_read(BLOB), 0);
  }

  printf("\nbooleanos ausentes = \"mantem o local\":\n");
  cat_order_forget();
  cat_order_read("[{\"settings_json\":{\"catalog_order_keys\":[\"a_movie_b\"]}}]");
  check("hide_unreleased_content ausente", cat_order_has_hide_not_released(), 0);
  check("hide_catalog_underline ausente", cat_order_has_hide_underline(), 0);
  cat_order_forget();
  cat_order_read("[{\"settings_json\":{\"catalog_order_keys\":[\"a_movie_b\"],"
               "\"hide_unreleased_content\":true,\"hide_catalog_underline\":false}}]");
  check("hide_unreleased_content presente", cat_order_has_hide_not_released(), 1);
  check("...e vale true",                   cat_order_hide_not_released(), 1);
  check("hide_catalog_underline presente",  cat_order_has_hide_underline(), 1);
  check("...e vale false",                  cat_order_hide_underline(), 0);

  printf("\nlogout esquece a ordem da conta anterior:\n");
  cat_order_forget();
  check("sem ordem depois de esquecer", cat_order_has_order(), 0);
  merge(LOCAL, 3, line, sizeof line);
  checkText("volta a ordem local intacta", line,
               "xperience_movie_foryou,cinemeta_movie_top,cinemeta_series_trending");

  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
