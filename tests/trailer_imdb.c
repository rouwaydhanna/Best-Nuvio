// Resolves a title's trailer through IMDb, for real (network), and checks that
// the URL is a signed MP4 with an expiry. No disk: data_path returns NULL.
#include "../src/trailer_imdb.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
char *data_path(char *dst, unsigned size, const char *name_str) { (void)dst; (void)size; (void)name_str; return NULL; }
void data_mark_dirty(int light) { (void)light; }
void trailer_cache_clear_one_turn(void) {}
const char *data_dir(void) { return NULL; }
const char *desc_key_tmdb_fallback(void) { return ""; }
int quality = 0;
int settings_trailer_quality(void) { return quality; }
void net_prepare(void);
int main(int argc, char **argv) {
  const char *id = argc > 1 ? argv[1] : "tt2012616";
  const char *u, *name_str = NULL;
  int i;
  trailer_imdb_request(id);
  for (i = 0; i < 200 && !trailer_imdb_answered(id); i++) usleep(100000);
  u = trailer_imdb_url(id, &name_str);
  if (!u) { printf("FALHOU: sem url para %s\n", id); return 1; }
  if (!strstr(u, ".mp4") || !strstr(u, "Expires=")) { printf("FALHOU: url estranha %s\n", u); return 1; }
  printf("ok  %s -> \"%s\" %.70s...\n", id, name_str ? name_str : "", u);
  quality = 720;
  { const char *u7 = trailer_imdb_url(id, NULL);
    if (!u7 || (strstr(u, "1080p") && strstr(u7, "1080p"))) { printf("FALHOU: teto 720 devolveu %s\n", u7 ? u7 : "nada"); return 1; }
    printf("ok  teto 720p -> %.70s...\n", u7); }
  quality = 0;
  trailer_imdb_request(id);   // idempotente: nao deve refazer
  printf("trailerimdb: tudo ok\n");
  return 0;
}
