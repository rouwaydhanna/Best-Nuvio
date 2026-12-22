// The rule behind "Recently released" and "Unreleased: Hidden" (src/release.c).
#include "release.h"
#include "schedule.h"
#include "trakt.h"
#include <stdio.h>
#include <string.h>

static int fails;
static AgItem rec;
static int hasRec, wl;
static const char *wlDay = "";
const AgItem *schedule_log(const char *id) { (void)id; return hasRec ? &rec : NULL; }
const char *schedule_today(void) { return "2026-12-22"; }
int trakt_watchlist_released(const char *id, char day[12]) {
  (void)id; snprintf(day, 12, "%s", wlDay); return wl;
}

static void rule(const char *what, const char *last, const char *next, int prod,
                 int trakt, const char *tDay, int year, RelState st, const char *day) {
  char got[12];
  RelState r = release_rule("2026-12-22", last, next, prod, trakt, tDay, year, got);
  int ok = r == st && !strcmp(got, day);
  printf("%s %s (%d \"%s\")\n", ok ? "ok  " : "FAIL", what, r, got);
  fails += !ok;
}

int main(void) {
  char day[12];
  rule("show between episodes", "2026-12-18", "2026-12-25", 0, 0, "", 0, REL_OUT, "2026-12-18");
  rule("the next episode is today", "2026-12-15", "2026-12-22", 0, 0, "", 0, REL_OUT, "2026-12-22");
  rule("movie in theaters, streaming ahead", "2026-12-01", "2027-01-15", 0, 0, "", 0, REL_OUT, "2026-12-01");
  rule("movie still ahead", "", "2027-05-01", 0, 1, "2027-05-01", 2027, REL_COMING, "");
  rule("in production, no date", "", "", 1, -1, "", 0, REL_COMING, "");
  rule("only Trakt's date, past", "", "", 0, 1, "2024-03-01", 0, REL_OUT, "2024-03-01");
  rule("only Trakt's date, ahead", "", "", 0, 1, "2027-03-01", 0, REL_COMING, "");
  rule("Trakt has no date", "", "", 0, -1, "", 0, REL_COMING, "");
  rule("only an old year", "", "", 0, 0, "", 2019, REL_OUT, "2019");
  rule("only this year: a guess, stays visible", "", "", 0, 0, "", 2026, REL_UNKNOWN, "");
  rule("only a coming year", "", "", 0, 0, "", 2028, REL_COMING, "");
  rule("nothing known stays visible", "", "", 0, 0, "", 0, REL_UNKNOWN, "");

  if (release_of("tt1", "2008 - 2013", day) != REL_OUT || strcmp(day, "2008")) { puts("FAIL year in meta"); fails++; }
  if (release_of("tt1", "", day) != REL_UNKNOWN) { puts("FAIL empty meta"); fails++; }
  hasRec = 1; snprintf(rec.dataUlt, sizeof rec.dataUlt, "2026-12-20");
  if (release_of("tt1", "2008", day) != REL_OUT || strcmp(day, "2026-12-20")) { puts("FAIL record wins"); fails++; }
  printf("%s\n", fails ? "FAILED" : "release: all good");
  return fails != 0;
}
