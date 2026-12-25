// Guest stars: parsing TMDB's episode credits and the per-episode store.
//   bash tests/guests.sh
#include "../src/guests.h"
#include <stdio.h>
#include <string.h>

// The network side is not exercised here: no key, no requests.
char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }
const char *desc_key_tmdb_fallback(void) { return ""; }

static int failures;
static void ok(int c, const char *o) { printf("  %-56s %s\n", o, c ? "ok" : "FAILED"); if (!c) failures++; }

int main(void) {
  // Trimmed real shape of /tv/{id}/season/{s}/episode/{e}/credits: "cast" (the
  // regulars) comes first and must not be read as guests.
  const char *json =
    "{\"cast\":[{\"id\":1,\"name\":\"Ed O'Neill\",\"character\":\"Jay\"}],"
    "\"crew\":[{\"job\":\"Writer\",\"name\":\"Dan O'Shannon\"},{\"job\":\"Director\",\"name\":\"Jason Winer\"}],\"guest_stars\":[{\"character\":\"Rainer Shine\",\"credit_id\":\"x\","
    "\"order\":500,\"adult\":false,\"gender\":2,\"id\":51797,\"known_for_department\":\"Acting\","
    "\"name\":\"Nathan Fillion\",\"original_name\":\"Nathan Fillion\",\"popularity\":30.1,"
    "\"profile_path\":\"/q8lZ.jpg\"},{\"character\":\"\",\"id\":7,\"name\":\"\"},"
    "{\"character\":\"Frank\",\"id\":9,\"name\":\"Fred Willard\",\"profile_path\":null}],\"id\":975}";
  Guest g[GUESTS_MAX], out[GUESTS_MAX];
  int n = guests_read(json, g, GUESTS_MAX);
  ok(n == 2, "two guests with a name (empty one skipped)");
  ok(!strcmp(g[0].name_str, "Nathan Fillion") && !strcmp(g[0].role, "Rainer Shine"), "name and character");
  ok(g[0].tmdb == 51797, "TMDB person id, not credit_id");
  ok(!strcmp(g[0].photo, "https://image.tmdb.org/t/p/w185/q8lZ.jpg"), "photo URL");
  ok(n == 2 && g[1].photo[0] == 0, "null profile_path: no photo");
  ok(guests_read("{\"cast\":[]}", g, GUESTS_MAX) == 0, "no guest_stars: none");
  { char d[96];
    guests_crew_read(json, "Director", d, sizeof d);
    ok(!strcmp(d, "Jason Winer"), "the episode's director, not its writer");
    guests_crew_read("{\"crew\":[{\"job\":\"Director\",\"name\":\"Lana\"},{\"job\":\"Editor\",\"name\":\"Zach\"},"
                         "{\"job\":\"Director\",\"name\":\"Lilly\"},{\"job\":\"Director\",\"name\":\"Third\"}]}", "Director", d, sizeof d);
    ok(!strcmp(d, "Lana, Lilly"), "two directors at most");
    guests_crew_read("{\"cast\":[]}", "Director", d, sizeof d);
    ok(!d[0], "no crew: no director"); }
  guests_set("tt1", 2, 3, g, n);
  ok(guests_copy("tt1", 2, 3, out, GUESTS_MAX) == 2, "store: same episode");
  ok(guests_copy("tt1", 2, 4, out, GUESTS_MAX) == 0, "store: other episode gets nothing");
  ok(guests_copy("tt1", 2, 3, NULL, GUESTS_MAX) == 2, "count only");
  // The episode that plays and the one after it are there at the same time.
  guests_set("tt1", 2, 4, g + 1, 1);
  ok(guests_copy("tt1", 2, 3, out, GUESTS_MAX) == 2 && guests_copy("tt1", 2, 4, out, GUESTS_MAX) == 1 && !strcmp(out[0].name_str, "Fred Willard"), "two episodes, each with its own");
  guests_request("tt1", 5, 2, 4);
  guests_set("tt1", 2, 5, g, 1);
  ok(guests_copy("tt1", 2, 3, NULL, GUESTS_MAX) == 0 && guests_copy("tt1", 2, 4, NULL, GUESTS_MAX) == 1 && guests_copy("tt1", 2, 5, NULL, GUESTS_MAX) == 1, "a third takes the place of the older one");
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
