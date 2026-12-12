// #123: series without a trailer. The /tv/<id> sheet did not ask for `videos`, the
// parse skipped series, and with language=pt-BR without include_video_language
// TMDB only returns video in Portuguese — a series trailer is usually en or
// language-less.
#include "../src/extras.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void extras_test_url_sheet(char *dst, unsigned cap, int series2, long id,
                            const char *lang, int trailers);
int extras_test_trailers_sheet(const char *body_text, int series2, const char *lang,
                                char yt[][16], int max);
int extras_test_hero_series(const char *body_text, const char *lang, char *dst, unsigned cap);
void extras_test_url_hero(char *dst, unsigned cap, int series2, long id, const char *lang);

static int failures;
static void check(const char *name_str, int ok) {
  printf("%s %s\n", ok ? "ok" : "FALHOU:", name_str);
  if (!ok) failures++;
}

static char *read_in(const char *c) {
  FILE *f = fopen(c, "rb");
  long n;
  char *s;
  if (!f) { perror(c); exit(2); }
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  s = malloc((size_t)n + 1);
  if (fread(s, 1, (size_t)n, f) != (size_t)n) exit(2);
  s[n] = 0; fclose(f);
  return s;
}

int main(void) {
  char url[512], yt[EX_TRAILER_MAX][16];
  char *body_text = read_in("tests/fixtures/tmdb_tv_videos_ptbr.json");
  int n, i, hasEp = 0;

  extras_test_url_sheet(url, sizeof url, 1, 1399, "pt-BR", 1);
  check("ficha de serie pede videos", strstr(url, "append_to_response=") &&
                                      strstr(url, "videos") != NULL);
  check("ficha de serie pede pt,en,null",
        strstr(url, "include_video_language=pt,en,null") != NULL);
  extras_test_url_sheet(url, sizeof url, 0, 603, "pt-BR", 1);
  check("ficha de filme pede pt,en,null",
        strstr(url, "videos") && strstr(url, "include_video_language=pt,en,null"));
  extras_test_url_sheet(url, sizeof url, 0, 603, "en-US", 1);
  check("idioma en nao repete en", strstr(url, "include_video_language=en,null") != NULL);
  extras_test_url_sheet(url, sizeof url, 1, 1399, "pt-BR", 0);
  check("trailers desligado nao pede videos",
        !strstr(url, "videos") && !strstr(url, "include_video_language"));

  n = extras_test_trailers_sheet(body_text, 1, "pt-BR", yt, EX_TRAILER_MAX);
  printf("   serie: %d trailer(s):", n);
  for (i = 0; i < n; i++) printf(" %s", yt[i]);
  printf("\n");
  check("serie com videos en/null tem trailer", n > 0);
  check("primeiro e o da temporada mais recente",
        n > 0 && !strcmp(yt[0], "s3TrailerEN"));
  for (i = 0; i < n; i++)
    if (!strcmp(yt[i], "ep4Preview1")) hasEp = 1;
  check("promo de episodio fica de fora", !hasEp);
  check("so YouTube Trailer/Teaser (3 validos)", n == 3);

  // HERO: the same /videos, the same choice.
  extras_test_url_hero(url, sizeof url, 1, 1399, "pt-BR");
  check("hero de serie pede /tv/<id>/videos com pt,en,null",
        strstr(url, "/tv/1399/videos?") &&
        strstr(url, "include_video_language=pt,en,null"));
  { char h[16];
    const char *block = strchr(strstr(body_text, "\"videos\""), '{');
    int nh = extras_test_hero_series(block, "pt-BR", h, sizeof h);
    check("hero de serie escolhe a temporada mais recente",
          nh == 3 && !strcmp(h, "s3TrailerEN")); }

  free(body_text);
  puts(failures ? "trailer-serie: FALHOU" : "trailer-serie: tudo ok");
  return failures ? 1 : 0;
}
