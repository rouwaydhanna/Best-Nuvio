// Person filmography: what TMDB's /person?append_to_response=combined_credits
// reply turns into on screen.   bash tests/pessoa.sh
#include "../src/pessoa.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The network side is not exercised here.
char *rede_baixar(const char *url, int segundos) { (void)url; (void)segundos; return NULL; }
const char *desc_chave_tmdb_reserva(void) { return ""; }
const char *desc_tmdb_idioma(void) { return "en-US"; }

static int falhas;
static void ok(int c, const char *o) { printf("  %-60s %s\n", o, c ? "ok" : "FAILED"); if (!c) falhas++; }

static void credito(char *b, size_t n, int id, const char *tipo, const char *titulo,
                    const char *papel, const char *data, int votos, const char *gen) {
  int tv = !strcmp(tipo, "tv");
  snprintf(b + strlen(b), n - strlen(b),
           "%s{\"id\":%d,\"media_type\":\"%s\",\"%s\":\"%s\",\"character\":\"%s\","
           "\"%s\":\"%s\",\"vote_count\":%d,\"popularity\":%d.5,\"genre_ids\":[%s],"
           "\"poster_path\":\"/p%d.jpg\"}",
           b[strlen(b) - 1] == '[' ? "" : ",", id, tipo, tv ? "name" : "title", titulo, papel,
           tv ? "first_air_date" : "release_date", data, votos, votos % 7, gen, id);
}

int main(void) {
  static char j[200000];
  int i, n;
  strcpy(j, "{\"name\":\"Julie Bowen\",\"known_for_department\":\"Acting\","
            "\"profile_path\":\"/jb.jpg\",\"biography\":\"Actress.\","
            "\"combined_credits\":{\"cast\":[");
  // TMDB lists credits by date. 40 small ones first, so the well known titles
  // come AFTER the 24th credit (the old code stopped reading there).
  for (i = 0; i < 40; i++) {
    char t[32]; snprintf(t, sizeof t, "Small %d", i);
    credito(j, sizeof j, 1000 + i, "movie", t, "Someone", "1995-01-01", i, "18");
  }
  credito(j, sizeof j, 1421, "tv", "Modern Family", "Claire Dunphy", "2009-09-23", 5000, "35");
  credito(j, sizeof j, 1421, "tv", "Modern Family", "Claire (voice)", "2009-09-23", 5000, "35");
  credito(j, sizeof j, 4607, "tv", "Lost", "Sarah Shephard", "2004-09-22", 3000, "18");
  credito(j, sizeof j, 9500, "movie", "Happy Gilmore", "Virginia Venit", "1996-02-16", 2500, "35");
  credito(j, sizeof j, 22980, "tv", "Watch What Happens Live", "Self", "2009-07-16", 9000, "10767");
  credito(j, sizeof j, 2224, "tv", "The Late Show", "Herself - Guest", "2015-09-08", 8000, "35");
  credito(j, sizeof j, 3333, "tv", "Evening News", "Reporter", "2001-01-01", 7000, "10763");
  strcat(j, "]}}");

  n = pessoa_definir_json(55, "Julie Bowen", j);
  ok(pessoa_estado() == 1, "ready after a reply");
  ok(n == PES_MAX && pessoa_n_creditos() == PES_MAX, "keeps PES_MAX credits");
  ok(!strcmp(pessoa_credito_titulo(0), "Modern Family"), "best known first (read past credit 24)");
  ok(!strcmp(pessoa_credito_papel(0), "Claire Dunphy"), "first character of a repeated title");
  ok(!strcmp(pessoa_credito_titulo(1), "Lost") && !strcmp(pessoa_credito_titulo(2), "Happy Gilmore"),
     "then by vote count");
  ok(!strcmp(pessoa_credito_titulo(3), "Small 39"), "then the rest, most votes first");
  { int talk = 0, dup = 0;
    for (i = 0; i < pessoa_n_creditos(); i++) {
      const char *t = pessoa_credito_titulo(i);
      if (strstr(t, "Watch What") || strstr(t, "Late Show") || strstr(t, "News")) talk++;
      if (i && !strcmp(t, "Modern Family")) dup++;
    }
    ok(talk == 0, "talk shows, news and Self/Herself cameos dropped");
    ok(dup == 0, "no title twice"); }
  ok(!strcmp(pessoa_credito_ano(0), "2009") && !strcmp(pessoa_credito_tipo(0), "tv")
     && pessoa_credito_tmdb(0) == 1421, "year, type and TMDB id");
  ok(!strcmp(pessoa_credito_poster(0), "https://image.tmdb.org/t/p/w342/p1421.jpg"), "poster URL");
  ok(!strcmp(pessoa_nome(), "Julie Bowen") && !strcmp(pessoa_foto(), "https://image.tmdb.org/t/p/w342/jb.jpg"),
     "name and photo");
  ok(pessoa_papel_eh_si_mesmo("Himself (archive footage)") && pessoa_papel_eh_si_mesmo("Host")
     && !pessoa_papel_eh_si_mesmo("Hostage Taker") && !pessoa_papel_eh_si_mesmo("Selfie Guy"),
     "self-role words, not prefixes of other names");

  n = pessoa_definir_json(56, "Nobody", "{\"name\":\"Nobody\",\"combined_credits\":{\"cast\":[]}}");
  ok(n == 0 && pessoa_estado() == 1 && pessoa_n_creditos() == 0, "no credits: ready and empty");
  printf("%s\n", falhas ? "FAILED" : "PASS");
  return falhas != 0;
}
