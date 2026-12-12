#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/home_local.h"

static int on = 1, requests;
int settings_tmdb_basic(void) { return on; }
const char *desc_key_tmdb(void) { return "0123456789abcdef0123456789abcdef"; }
const char *desc_tmdb_lang(void) { return "pt-BR"; }
char *net_download(const char *url, int seconds) {
  (void)seconds;
  __sync_add_and_fetch(&requests, 1);
  if (strstr(url, "/find/tt1196946"))
    return strdup("{\"tv_results\":[{\"id\":5920}],\"movie_results\":[]}");
  if (strstr(url, "/tv/5920"))
    return strdup("{\"created_by\":[{\"name\":\"Pessoa\"}],"
                  "\"name\":\"O Mentalista\",\"overview\":\"Sinopse em português.\"}");
  return NULL;
}

int main(void) {
  CatItem item = {0};
  const char *title_text = NULL, *synopsis = NULL;
  snprintf(item.imdb, sizeof item.imdb, "tt1196946:1:1");
  snprintf(item.kind, sizeof item.kind, "series");
  snprintf(item.title_text, sizeof item.title_text, "The Mentalist");
  assert(!home_local_get(&item, &title_text, &synopsis));
  for (int i = 0; i < 2000 && !home_local_get(&item, &title_text, &synopsis); i++)
    usleep(1000);
  assert(title_text && !strcmp(title_text, "O Mentalista"));
  assert(synopsis && !strcmp(synopsis, "Sinopse em português."));
  assert(requests == 2);
  assert(home_local_get(&item, &title_text, &synopsis) && requests == 2);
  // When Trakt has already sent ids.tmdb, the localized response is enough.
  snprintf(item.imdb, sizeof item.imdb, "tt1196947:1:1");
  item.tmdb = 5920;
  assert(!home_local_get(&item, &title_text, &synopsis));
  for (int i = 0; i < 2000 && !home_local_get(&item, &title_text, &synopsis); i++)
    usleep(1000);
  assert(title_text && !strcmp(title_text, "O Mentalista"));
  assert(requests == 3);
  on = 0;
  assert(!home_local_get(&item, &title_text, &synopsis));
  puts("ok  home: localized title and overview, without blocking or repeating requests");
  return 0;
}
