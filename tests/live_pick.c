// See live_pick.sh. The store is pretended: a list of seven channels in three groups.
#include "live_pick.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bad, n;
#define OK(c) do { n++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char names[256];
static LiveChan chan[7];
static ScanGroup grp[3];
static LiveList list;
static const char *but;
static int given;
static char *kept;
const LiveList *live_scan_list(void) { return list.n ? &list : NULL; }
const char *live_scan_but(void) { return but; }
int live_scan_groups(ScanGroup **g, int *c, int *k) { *g = grp; if (c) *c = list.n; if (k) *k = 0; return list.n ? list.nGroups : 0; }
void live_scan_keep(const LiveFilter *f) { free(kept); kept = live_filter_write(f); given++; }

static void make(void) {
  static const struct { const char *name; int g, topic, once; } C[7] = {
    { "SVT1", 0, LT_OTHER, 0 }, { "SVT \"Barn\"", 0, LT_KIDS, 0 }, { "South Park", 0, LT_SERIES, 1 }, { "Storage Wars", 0, LT_SHOWS, 1 },
    { "ITV", 1, LT_OTHER, 0 }, { "CBBC", 1, LT_KIDS, 0 }, { "Radio", 2, LT_MUSIC, 0 } };
  size_t at = 1;
  memset(&list, 0, sizeof list); memset(chan, 0, sizeof chan); memset(grp, 0, sizeof grp);
  for (int i = 0; i < 7; i++) {
    strcpy(names + at, C[i].name); chan[i].name = (unsigned)at; at += strlen(C[i].name) + 1;
    chan[i].key = (LiveKey)(100 + i); chan[i].group = (short)C[i].g; chan[i].topic = (unsigned char)C[i].topic; chan[i].once = (unsigned char)C[i].once;
  }
  list.text = names; list.chan = chan; list.n = list.nStreams = 7; list.nGroups = 3;
  strcpy(grp[0].name, "Sweden"); grp[0].country = live_country_of_code("SE");
  strcpy(grp[1].name, "United Kingdom"); grp[1].country = live_country_of_code("UK");
  strcpy(grp[2].name, "Radio"); grp[2].country = -1;
  for (int i = 0; i < 3; i++) for (int k = 0; k < 7; k++) grp[i].n += C[k].g == i;
}
static int post(const char *b) { char s[300]; snprintf(s, sizeof s, "%s", b); return live_pick_post(s, 4); }

int main(void) {
  char *j; size_t l;
  OK(!live_pick_start("SE", 1) && !live_pick_n() && !live_pick_json("h", 1, &l) && !live_pick_keep());
  make();
  // A new list: the country of the TV, without the channels that run one show.
  chan[3].group = 2; grp[0].n--; grp[2].n++;              // no country has most of it
  OK(live_pick_start("UK", 1) && live_pick_n() == 2 && live_pick_all() == 7);
  OK(!strcmp(live_pick_group(0)->name, "United Kingdom") && live_pick_group(0)->on && !strcmp(live_pick_group(1)->name, "Sweden"));
  make(); OK(live_pick_start("UK", 1) && live_pick_n() == 2 && live_pick_group(0)->country == live_country_of_code("SE"));
  OK(live_pick_start("SE", 1) && live_pick_n() == 2 && live_pick_once_out() && live_pick_once_n() == 2);
  OK(live_pick_group(0)->n == 2);                            // what ticking it brings now
  live_pick_once_turn(); OK(live_pick_n() == 4 && live_pick_group(0)->n == 4 && !live_pick_once_out());
  OK(live_pick_kinds() == 5 && live_pick_kind(0) < LT_N && live_pick_kind(4) == LT_OTHER && live_pick_kind_n(LT_KIDS) == 1);
  live_pick_kind_turn(LT_KIDS); OK(live_pick_n() == 3 && !live_pick_kind_on(LT_KIDS) && live_pick_kinds_on() == 4 && live_pick_kind_n(LT_KIDS) == 1);
  live_pick_groups_all(1); OK(live_pick_n() == 5 && live_pick_groups_on() == 3);
  live_pick_kinds_all(0); OK(!live_pick_n() && !live_pick_keep() && !given); live_pick_kinds_all(1); OK(live_pick_n() == 7);
  OK(live_pick_keep() == 7 && given == 1 && !kept && grp[0].on && grp[2].on);
  // A list of nothing but such channels is taken as it is.
  for (int i = 0; i < 7; i++) chan[i].once = 1;
  grp[0].on = grp[1].on = grp[2].on = 0;
  OK(live_pick_start("SE", 1) && !live_pick_once_out() && live_pick_n() == 4);
  make(); chan[3].group = 2; grp[0].n--; grp[2].n++;
  OK(live_pick_start("XX", 1) && !live_pick_n());            // nobody's country: nothing is ticked
  make();
  // What was kept before comes back as it was.
  grp[0].on = 1; but = "once\nkind:kids\n+0000000000000069\n-0000000000000064\n";      // CBBC in, SVT1 out
  OK(live_pick_start("UK", 0) && live_pick_once_out() && live_pick_n() == 1 && !live_pick_kind_on(LT_KIDS));
  OK(live_pick_keep() == 1 && kept && !strcmp(kept + 1, but));
  live_pick_groups_all(0); OK(!live_pick_n());
  // The phone.
  but = NULL; OK(live_pick_start("SE", 1)); j = live_pick_json("example.com", 4, &l);
  OK(j && strlen(j) == l && strstr(j, "{\"id\":4,\"host\":\"example.com\",\"once\":1,") && strstr(j, "[\"SVT \\\"Barn\\\"\",0,") && strstr(j, "[0,\"Sweden\",1,1]"));
  if (j) { FILE *f = fopen("/dev/stdout", "w"); if (f && getenv("JSON")) fputs(j, f); if (f) fclose(f); } free(j);
  OK(post("id=3&g=0,1&t=0&o=0&in=&out=") == PICK_NOT && live_pick_n() == 2);      // another choice's
  OK(post("id=4&g=0,1") == PICK_NOT && post("nonsense") == PICK_NOT && post("") == PICK_NOT && live_pick_n() == 2);
  OK(post("id=4&g=0,1&t=0&o=0&in=&out=") == PICK_SET && live_pick_n() == 6);
  OK(post("id=4&g=0&t=0&o=1&in=6&out=0") == PICK_SET && live_pick_n() == 2);
  OK(post("id=4&g=99,-1,x&t=-5&o=7&in=99999999999999999999,5&out=7") == PICK_SET && live_pick_n() == 1);      // rubbish does no harm
  OK(post("id=4&do=here") == PICK_RESUME && post("id=3&do=here") == PICK_NOT);
  OK(post("id=4&g=0&t=0&o=1&in=6&out=0&do=keep") == PICK_DONE && live_pick_keep() == 2 && !strcmp(kept, "\nonce\n+000000000000006a\n-0000000000000064\n"));
  live_pick_stop(); OK(!live_pick_n() && post("id=4&g=0&t=0&o=1&in=&out=") == PICK_NOT);
  free(kept);
  if (bad) printf("%d of %d failed\n", bad, n); else printf("live_pick: all %d fine\n", n);
  return bad != 0;
}
