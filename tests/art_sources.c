// Ver tests/art_sources.sh.
#include "art_sources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } else printf("ok  %s\n", m); } while (0)

static char *read_in(const char *dir, const char *name_str) {
  char c[600];
  FILE *f;
  long n;
  char *b;
  snprintf(c, sizeof c, "%s/%s", dir, name_str);
  f = fopen(c, "rb");
  if (!f) { printf("no fixture %s\n", c); exit(1); }
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1);
  if (fread(b, 1, (size_t)n, f) != (size_t)n) exit(1);
  b[n] = 0;
  fclose(f);
  return b;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/fixtures/arte";
  char default_[160], other[160], u[600];
  char *j;

  // TMDB movie (append_to_response=images): default from the root, other = the textless
  // one with the highest rating that is not the default; the one with text (en) never wins.
  j = read_in(dir, "tmdb_movie_278_images.json");
  OK(af_tmdb_bgs(j, NULL, default_, sizeof default_, other, sizeof other) == 1, "tmdb: outro backdrop existe");
  OK(!strcmp(default_, "/pNjh59JSxChQktamG3LMp9ZoQzp.jpg"), "tmdb: default is the root backdrop_path");
  OK(!strcmp(other, "/zfbjgQE1uSd9wiPTX4VzsLi0rGG.jpg"), "tmdb: other = no text, highest rating, not the default");
  OK(af_tmdb_bgs(j, "/zfbjgQE1uSd9wiPTX4VzsLi0rGG.jpg", default_, sizeof default_, other, sizeof other) == 1 &&
     !strcmp(other, "/kXfqcdQKsToO0OUXHcrrNCHDBzO.jpg"), "tmdb: avoid the card's one; rating tie goes to more votes");
  free(j);
  // Only /images (series): no backdrop_path at the root; the default comes from /find.
  j = read_in(dir, "tmdb_tv_1396_images.json");
  OK(af_tmdb_bgs(j, "/tsRy63Mu5cu8etL1X7ZLyf7UP1M.jpg", default_, sizeof default_, other, sizeof other) == 1 &&
     !default_[0] && !strcmp(other, "/sp1RSDvoVsbvDouQx1A75ebU35e.jpg"), "tmdb /images: excludes the default given by /find");
  free(j);
  OK(af_tmdb_bgs("{\"backdrop_path\":\"/so.jpg\",\"images\":{\"backdrops\":[{\"file_path\":\"/so.jpg\",\"iso_639_1\":null}]}}",
                    NULL, default_, sizeof default_, other, sizeof other) == 0 && !other[0], "tmdb: only the default = there is no other");

  // Kitsu: search (list) with year and type; single object by id.
  j = read_in(dir, "kitsu_busca_attack_on_titan.json");
  OK(af_kitsu_cover(j, 2013, 1, u, sizeof u) && !strcmp(u, "https://media.kitsu.app/anime/cover_images/7442/large.jpg"),
     "kitsu search: first with the right year");
  OK(af_kitsu_cover(j, 2017, 1, u, sizeof u) && strstr(u, "/8671/"), "kitsu busca: ano decide a temporada");
  OK(!af_kitsu_cover(j, 2013, 0, u, sizeof u), "kitsu search: movie doesn't match a TV series");
  OK(!af_kitsu_cover(j, 1990, 1, u, sizeof u), "kitsu search: far year = nothing");
  free(j);
  j = read_in(dir, "kitsu_anime_7442.json");
  OK(af_kitsu_cover(j, 0, 1, u, sizeof u) && strstr(u, "/7442/large.jpg"), "kitsu por id");
  free(j);

  // AniList: bannerImage with the slashes escaped.
  j = read_in(dir, "anilist_busca_attack_on_titan.json");
  OK(af_anilist_banner(j, 2013, u, sizeof u) &&
     !strcmp(u, "https://s4.anilist.co/file/anilistcdn/media/anime/banner/16498-8jpFCOcDmneX.jpg"), "anilist: banner");
  OK(!af_anilist_banner(j, 2020, u, sizeof u), "anilist: far year = nothing");
  OK(!af_anilist_banner("{\"data\":{\"Media\":{\"bannerImage\":null}}}", 0, u, sizeof u), "anilist: banner null");
  free(j);

  // Apple: the mzstatic template at the drawing size.
  OK(af_apple_size("https://is1-ssl.mzstatic.com/image/thumb/CjKP9J_FPtPin1VBVU4-mg/{w}x{h}.{f}", 1920, u, sizeof u) &&
     !strcmp(u, "https://is1-ssl.mzstatic.com/image/thumb/CjKP9J_FPtPin1VBVU4-mg/1920x1080.jpg"), "apple: 1920x1080.jpg");
  OK(af_apple_size("https://x/{w}x{h}.{f}", 1280, u, sizeof u) && strstr(u, "1280x720.jpg"), "apple: 1280x720.jpg");
  OK(!af_apple_size("https://x/1920x1080.jpg", 1280, u, sizeof u), "apple: no marker = nothing");

  // Title in the virtual url's segment: round trip, with '/' and accent.
  { char e[200], d[200];
    const char *end_pos;
    af_encode("AC/DC: Ação & Fúria", e, sizeof e);
    OK(!strchr(e, '/') && !strchr(e, ' '), "encode: no slash or space");
    end_pos = af_decode(e, d, sizeof d);
    OK(!strcmp(d, "AC/DC: Ação & Fúria") && !*end_pos, "decodificar: volta igual");
    end_pos = af_decode("Dune/resto", d, sizeof d);
    OK(!strcmp(d, "Dune") && *end_pos == '/', "decode: stops at the slash"); }

  if (failures) { printf("art_sources: %d failure(s)\n", failures); return 1; }
  printf("artefontes: tudo ok\n");
  return 0;
}
