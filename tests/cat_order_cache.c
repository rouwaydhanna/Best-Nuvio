#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cat_order.h"
#include "cat_order_cache.h"

static char *file;
static char nameFile[80];
static int failures;

char *data_read(const char *name_str) {
  if (!file || strcmp(name_str, nameFile)) return NULL;
  return strdup(file);
}

int data_write(const char *name_str, const char *content) {
  snprintf(nameFile, sizeof nameFile, "%s", name_str);
  free(file);
  file = strdup(content);
  return file != NULL;
}

int data_erase(const char *name_str) {
  if (!strcmp(name_str, nameFile)) {
    free(file);
    file = NULL;
  }
  return 1;
}

static void check(const char *description, int got, int expected) {
  int ok = got == expected;
  printf("  %-58s %s (got %d, expected %d)\n", description,
         ok ? "ok    " : "FALHOU", got, expected);
  if (!ok) failures++;
}

int main(void) {
  const char *reply =
    "[{\"settings_json\":{\"items\":["
    "{\"addon_id\":\"xperience\",\"type\":\"movie\","
    "\"catalog_id\":\"foryou\",\"order\":0},"
    "{\"addon_id\":\"cinemeta\",\"type\":\"series\","
    "\"catalog_id\":\"trending\",\"order\":1,\"enabled\":false}]}}]";

  printf("local cache of the catalog order:\n");
  cat_order_forget();
  check("resposta remota aceita", cat_order_read(reply), 1);
  check("profile 3 cache written", cat_order_cache_write(3, "conta-a", reply), 1);

  // Simulates what happens on an update: the process memory disappears, but
  // the file in the data folder still exists.
  cat_order_forget();
  check("order comes back from the cache after the update",
          cat_order_cache_load(3, "conta-a"), 1);
  check("duas chaves restauradas", cat_order_n(), 2);
  check("catalogo oculto restaurado", cat_order_hidden("cinemeta_series_trending", ""), 1);

  check("different profile doesn't use the cache", cat_order_cache_load(4, "conta-a"), 0);
  check("different account doesn't use the cache", cat_order_cache_load(3, "conta-b"), 0);
  check("logout apaga cache", (cat_order_cache_forget(),
          cat_order_cache_load(3, "conta-a")), 0);

  free(file);
  printf("\n%s\n", failures ? "FALHOU" : "PASSOU");
  return failures ? 1 : 0;
}
