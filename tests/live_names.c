#include "live_names.h"
#include <stdio.h>
#include <string.h>
static int bad, n;
static void eq(const char *what, const char *got, const char *want) {
  n++; if (strcmp(got, want)) { bad++; printf("FAIL %s: \"%s\", wanted \"%s\"\n", what, got, want); }
}
static void num(const char *what, int got, int want) {
  n++; if (got != want) { bad++; printf("FAIL %s: %d, wanted %d\n", what, got, want); }
}
static void name(const char *raw, const char *want, int q) {
  char d[120]; int got = -5;
  live_name_clean(raw, d, sizeof d, &got); eq(raw, d, want); if (q >= 0) num(raw, got, q);
}
static void key(const char *raw, const char *want) { char d[120]; live_name_key(raw, d, sizeof d); eq(raw, d, want); }
static void land(const char *id, const char *grp, const char *raw, const char *code) {
  int c = live_country(id, grp, raw); eq(raw[0] ? raw : grp[0] ? grp : id, live_country_code(c), code);
}
static int cats(const char *const *c) { LiveCats k = { 0 }; for (; *c; c++) live_cat_add(&k, *c); return live_cat_kind(&k); }
#define CATS(...) cats((const char *const[]){ __VA_ARGS__, NULL })
int main(void) {
  name("SE: SVT1 FHD [Not 24/7]", "SVT1", 3);
  name("|SE| TV4 HD", "TV4", 3);
  name("SE | TV3 \xe1\xb4\xb4\xe1\xb4\xb0", "TV3", 3);
  name("SWE - Kanal 5 4K HEVC", "Kanal 5", 5);
  name("Aryen TV (1080p) [Not 24/7]", "Aryen TV", 3);
  name("Star Vijay UK (396p)", "Star Vijay UK", 0);
  name("TCM Latin America  Brazil (1306p)", "TCM Latin America Brazil", 4);
  name("Radio 538 (270p)", "Radio 538", 0);
  name("Kanal (12p)", "Kanal (12p)", 2);
  name("Auction Hunters (Sweden)", "Auction Hunters", 2);
  name("Anand TV (United Kingdom)", "Anand TV", 2);
  name("IT Crowd", "IT Crowd", 2);
  name("MTV 80s", "MTV 80s", 2);
  name("Kanal 50", "Kanal 50", 2);
  name("Sky HD", "Sky", 3);
  name("HD", "HD", 2);
  name("K\xc3\xb6ket 480p", "K\xc3\xb6ket", 1);
  name("The (Good) Show", "The (Good) Show", 2);
  num("ruler", live_name_clean("##### SWEDEN #####", (char[40]){ 0 }, 40, NULL), 0);
  num("empty", live_name_clean("   ", (char[40]){ 0 }, 40, NULL), 0);
  key("TV 4 HD", "tv4"); key("Tv4", "tv4"); key("SE: Sj\xc3\xb6n HD", "sjon"); key("V\xc3\xa4gens Hj\xc3\xa4ltar", "vagenshjaltar");
  key("\xce\x95\xce\xa1\xce\xa4", "\xce\x95\xce\xa1\xce\xa4");
  land("SVT1.se@SD", "General", "SVT1", "SE");
  land("Frasier.us@CA", "Series", "Frasier", "CA");
  land("", "SE| SPORT", "TV4 Fotboll", "SE");
  land("", "EU | SWEDEN HD", "TV4", "SE");
  land("", "United Kingdom", "BBC One", "UK");
  land("", "UK", "", "UK");
  land("", "Sports", "SE: V Sport", "SE");
  land("", "Sports", "NO Limits", "");
  land("", "Movies", "It is on", "");
  land("x", "", "[DE] ZDF", "DE");
  num("link", live_country_of_link("https://iptv-org.github.io/iptv/countries/se.m3u"), live_country_of_code("SE"));
  num("link2", live_country_of_link("https://example.com/list.m3u"), -1);
  num("gb", live_country_of_code("gb"), live_country_of_code("UK"));
  num("film", live_kind("Movies", "V Film"), LK_FILM); num("sport", live_kind("SE| ALLT", "V Sport Golf"), LK_SPORT);
  num("kids", live_kind("Animation;Kids", "X"), LK_KIDS); num("news", live_kind("", "SVT24"), LK_NEWS);
  num("other", live_kind("General", "SVT1"), LK_OTHER); num("serial", live_kind("", "Serieux"), LK_OTHER);
  num("c1", CATS("Movie", "Drama"), LK_FILM); num("c2", CATS("Special", "Documentary"), LK_OTHER);
  num("c3", CATS("Series", "Animated", "Children", "Fantasy"), LK_KIDS); num("c4", CATS("Series", "Crime drama"), LK_SERIES);
  num("c5", CATS("Sports", "Soccer"), LK_SPORT); num("c6", CATS("News"), LK_NEWS);
  num("c7", CATS("Series", "Reality"), LK_OTHER); num("c8", CATS("News & Documentary"), LK_OTHER);
  num("c9", CATS("Sports talk"), LK_SPORT);
  // The kinds to choose by, and the channels that run one show all day.
  num("t1", live_topic("Classic;Series", "X"), LT_SERIES); num("t2", live_topic("UK| KIDS", "X"), LT_KIDS); num("t3", live_topic("Religious", "X"), LT_FAITH);
  num("t4", live_topic("Sverige", "SVT24"), LT_NEWS); num("t5", live_topic("", "SVT1"), LT_OTHER); num("t6", live_topic("SE| ALLT", "V Sport Golf"), LT_SPORTS);
  for (int i = 0; i < LT_N; i++) { num(live_topic_name(i), live_topic_of_word(live_topic_word(i)), i); }
  num("no kind", live_topic_of_word("nothing"), -1);
  num("o1", live_one_show("South Park"), 1); num("o2", live_one_show("SVT1"), 0); num("o3", live_one_show("BBC News"), 0); num("o4", live_one_show(""), 0);
  for (int i = 0; i < live_country_n(); i++) {          // no country answers to another one's name
    num(live_country_name(i), live_country("", live_country_name(i), ""), i);
    num(live_country_code(i), live_country_of_code(live_country_code(i)), i);
  }
  // Cut at every byte and into every size: nothing is written past the end.
  { const char *s = "SE: V\xc3\xa4gens \xe1\xb4\xb4\xe1\xb4\xb0 (1080p) [x] \xf0\x9f\x87\xb8\xf0\x9f\x87\xaa FHD";
    for (size_t l = 0; l <= strlen(s); l++) for (unsigned z = 1; z < 30; z++) {
      char in[80], out[30]; snprintf(in, sizeof in, "%.*s", (int)l, s);
      live_name_clean(in, out, z, NULL); live_name_key(in, out, z); live_plain(in, out, z); live_country(in, in, in); } }
  if (bad) printf("%d of %d failed\n", bad, n); else printf("live_names: all %d fine\n", n);
  return bad != 0;
}
