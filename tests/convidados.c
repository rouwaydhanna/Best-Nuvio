// Guest stars: parsing TMDB's episode credits and the per-episode store.
//   bash tests/convidados.sh
#include "../src/convidados.h"
#include <stdio.h>
#include <string.h>

// The network side is not exercised here: no key, no requests.
char *rede_baixar(const char *url, int segundos) { (void)url; (void)segundos; return NULL; }
const char *desc_chave_tmdb_reserva(void) { return ""; }

static int falhas;
static void ok(int c, const char *o) { printf("  %-56s %s\n", o, c ? "ok" : "FAILED"); if (!c) falhas++; }

int main(void) {
  // Trimmed real shape of /tv/{id}/season/{s}/episode/{e}/credits: "cast" (the
  // regulars) comes first and must not be read as guests.
  const char *json =
    "{\"cast\":[{\"id\":1,\"name\":\"Ed O'Neill\",\"character\":\"Jay\"}],"
    "\"crew\":[],\"guest_stars\":[{\"character\":\"Rainer Shine\",\"credit_id\":\"x\","
    "\"order\":500,\"adult\":false,\"gender\":2,\"id\":51797,\"known_for_department\":\"Acting\","
    "\"name\":\"Nathan Fillion\",\"original_name\":\"Nathan Fillion\",\"popularity\":30.1,"
    "\"profile_path\":\"/q8lZ.jpg\"},{\"character\":\"\",\"id\":7,\"name\":\"\"},"
    "{\"character\":\"Frank\",\"id\":9,\"name\":\"Fred Willard\",\"profile_path\":null}],\"id\":975}";
  Convidado g[CONVIDADOS_MAX], out[CONVIDADOS_MAX];
  int n = convidados_ler(json, g, CONVIDADOS_MAX);
  ok(n == 2, "two guests with a name (empty one skipped)");
  ok(!strcmp(g[0].nome, "Nathan Fillion") && !strcmp(g[0].papel, "Rainer Shine"), "name and character");
  ok(g[0].tmdb == 51797, "TMDB person id, not credit_id");
  ok(!strcmp(g[0].foto, "https://image.tmdb.org/t/p/w185/q8lZ.jpg"), "photo URL");
  ok(n == 2 && g[1].foto[0] == 0, "null profile_path: no photo");
  ok(convidados_ler("{\"cast\":[]}", g, CONVIDADOS_MAX) == 0, "no guest_stars: none");
  convidados_definir("tt1", 2, 3, g, n);
  ok(convidados_copiar("tt1", 2, 3, out, CONVIDADOS_MAX) == 2, "store: same episode");
  ok(convidados_copiar("tt1", 2, 4, out, CONVIDADOS_MAX) == 0, "store: other episode gets nothing");
  ok(convidados_copiar("tt1", 2, 3, NULL, CONVIDADOS_MAX) == 2, "count only");
  printf("%s\n", falhas ? "FAILED" : "PASS");
  return falhas != 0;
}
