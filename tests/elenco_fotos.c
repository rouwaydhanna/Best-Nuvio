// Cast photos with the TMDB integration's Cast option off: TMDB photos are
// attached by name to the cast the catalog listed (descoberta.c).
//   bash tests/elenco_fotos.sh
#include "descoberta.h"
#include <stdio.h>
#include <string.h>

static int falhas;
static void ok(int c, const char *o) { printf("  %-60s %s\n", o, c ? "ok" : "FAILED"); if (!c) falhas++; }

int main(void) {
  static CatItem d;
  // aggregate_credits shape: the character lives inside roles[].
  const char *corpo =
    "{\"cast\":[{\"adult\":false,\"id\":18977,\"name\":\"Sofía Vergara\",\"profile_path\":\"/sofia.jpg\","
    "\"roles\":[{\"credit_id\":\"x\",\"character\":\"Gloria Pritchett\",\"episode_count\":250}]},"
    "{\"id\":2,\"name\":\"Ed O'Neill\",\"profile_path\":\"/ed.jpg\",\"roles\":[{\"character\":\"Jay\"}]},"
    "{\"id\":3,\"name\":\"Somebody Else\",\"profile_path\":\"/x.jpg\"},"
    "{\"id\":4,\"name\":\"Julie Bowen\",\"profile_path\":null}],\"id\":1421}";
  d.nElenco = 4;
  snprintf(d.elenco[0].nome, 64, "Ed O&apos;Neill");
  snprintf(d.elenco[1].nome, 64, "sofía vergara");
  snprintf(d.elenco[2].nome, 64, "Julie Bowen");
  snprintf(d.elenco[3].nome, 64, "Ty Burrell");
  snprintf(d.elenco[3].foto, 512, "/local/ty.jpg");
  desc_casar_fotos_por_nome(&d, corpo);
  ok(!strcmp(d.elenco[0].foto, "https://image.tmdb.org/t/p/w185/ed.jpg"), "matched by name, any order");
  ok(!strcmp(d.elenco[1].foto, "https://image.tmdb.org/t/p/w185/sofia.jpg"), "case-insensitive name");
  ok(!strcmp(d.elenco[1].papel, "Gloria Pritchett") && d.elenco[1].tmdb == 18977,
     "character from roles[], person id");
  ok(d.elenco[2].foto[0] == 0, "no profile picture on TMDB: stays empty");
  ok(!strcmp(d.elenco[3].foto, "/local/ty.jpg"), "existing photo kept");
  ok(!strcmp(d.elenco[0].nome, "Ed O'Neill"), "entity decoded in the name");
  ok(d.nElenco == 5 && !strcmp(d.elenco[4].nome, "Somebody Else") &&
     !strcmp(d.elenco[4].foto, "https://image.tmdb.org/t/p/w185/x.jpg"),
     "TMDB cast not in the catalog list is appended with photo");
  { char t[64] = "Tom &amp; Jerry &#39;x&#x27; &#233;";
    desc_desfazer_entidades(t);
    ok(!strcmp(t, "Tom & Jerry 'x' \xc3\xa9"), "named and numeric entities"); }
  { static CatItem e;
    e.nElenco = 1; snprintf(e.elenco[0].nome, 64, "J.K. Simmons");
    desc_casar_fotos_por_nome(&e, "{\"cast\":[{\"id\":1,\"name\":\"J. K. Simmons\",\"profile_path\":\"/jk.jpg\"}]}");
    ok(e.nElenco == 1 && e.elenco[0].foto[0], "J.K. matches J. K. (punctuation/spacing)"); }
  printf("%s\n", falhas ? "FAILED" : "PASS");
  return falhas != 0;
}
