// Cast photos with the TMDB integration's Cast option off: TMDB photos are
// attached by name to the cast the catalog listed (discovery.c).
//   bash tests/cast_photos.sh
#include "discovery.h"
#include <stdio.h>
#include <string.h>

static int failures;
static void ok(int c, const char *o) { printf("  %-60s %s\n", o, c ? "ok" : "FAILED"); if (!c) failures++; }

int main(void) {
  static CatItem d;
  // aggregate_credits shape: the character lives inside roles[].
  const char *body_text =
    "{\"cast\":[{\"adult\":false,\"id\":18977,\"name\":\"Sofía Vergara\",\"profile_path\":\"/sofia.jpg\","
    "\"roles\":[{\"credit_id\":\"x\",\"character\":\"Gloria Pritchett\",\"episode_count\":250}]},"
    "{\"id\":2,\"name\":\"Ed O'Neill\",\"profile_path\":\"/ed.jpg\",\"roles\":[{\"character\":\"Jay\"}]},"
    "{\"id\":3,\"name\":\"Somebody Else\",\"profile_path\":\"/x.jpg\"},"
    "{\"id\":4,\"name\":\"Julie Bowen\",\"profile_path\":null}],\"id\":1421}";
  d.nCast = 4;
  snprintf(d.cast[0].name_str, 64, "Ed O&apos;Neill");
  snprintf(d.cast[1].name_str, 64, "sofía vergara");
  snprintf(d.cast[2].name_str, 64, "Julie Bowen");
  snprintf(d.cast[3].name_str, 64, "Ty Burrell");
  snprintf(d.cast[3].photo, 512, "/local/ty.jpg");
  desc_match_photos_by_name(&d, body_text);
  ok(!strcmp(d.cast[0].photo, "https://image.tmdb.org/t/p/w185/ed.jpg"), "matched by name, any order");
  ok(!strcmp(d.cast[1].photo, "https://image.tmdb.org/t/p/w185/sofia.jpg"), "case-insensitive name");
  ok(!strcmp(d.cast[1].role, "Gloria Pritchett") && d.cast[1].tmdb == 18977,
     "character from roles[], person id");
  ok(d.cast[2].photo[0] == 0, "no profile picture on TMDB: stays empty");
  ok(!strcmp(d.cast[3].photo, "/local/ty.jpg"), "existing photo kept");
  ok(!strcmp(d.cast[0].name_str, "Ed O'Neill"), "entity decoded in the name");
  ok(d.nCast == 5 && !strcmp(d.cast[4].name_str, "Somebody Else") &&
     !strcmp(d.cast[4].photo, "https://image.tmdb.org/t/p/w185/x.jpg"),
     "TMDB cast not in the catalog list is appended with photo");
  { char t[64] = "Tom &amp; Jerry &#39;x&#x27; &#233;";
    desc_undo_entities(t);
    ok(!strcmp(t, "Tom & Jerry 'x' \xc3\xa9"), "named and numeric entities"); }
  { static CatItem e;
    e.nCast = 1; snprintf(e.cast[0].name_str, 64, "J.K. Simmons");
    desc_match_photos_by_name(&e, "{\"cast\":[{\"id\":1,\"name\":\"J. K. Simmons\",\"profile_path\":\"/jk.jpg\"}]}");
    ok(e.nCast == 1 && e.cast[0].photo[0], "J.K. matches J. K. (punctuation/spacing)"); }
  printf("%s\n", failures ? "FAILED" : "PASS");
  return failures != 0;
}
