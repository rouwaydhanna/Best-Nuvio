// Guide program reminders (src/reminder.c): set, unset, match
// against the grid when it changed time, notify once, expire, survive
// restart (per-profile file) and not mix profiles.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/reminder.h"

// Fake disk: what data_write wrote, data_read returns.
static char fileName[4][64], *fileBody[4];
static int findFile(const char *name_str, int create) {
  int i;
  for (i = 0; i < 4; i++) if (fileBody[i] && !strcmp(fileName[i], name_str)) return i;
  if (!create) return -1;
  for (i = 0; i < 4; i++) if (!fileBody[i]) { snprintf(fileName[i], 64, "%s", name_str); return i; }
  return -1;
}
int data_write(const char *name_str, const char *c) {
  int i = findFile(name_str, 1);
  free(fileBody[i]); fileBody[i] = strdup(c); return 1;
}
char *data_read(const char *name_str) {
  int i = findFile(name_str, 0);
  return i < 0 ? NULL : strdup(fileBody[i]);
}
int data_erase(const char *name_str) {
  int i = findFile(name_str, 0);
  if (i < 0) return 0;
  free(fileBody[i]); fileBody[i] = NULL; return 1;
}

static int failures;
static void check(const char *o, int ok) {
  printf("  %-60s %s\n", o, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

int main(void) {
  time_t now = 1800000000;   // fixed: the test does not depend on the clock
  time_t ini = now + 3600, end_pos = ini + 1800;

  reminder_load(1);
  check("profile without a file starts empty", reminder_n() == 0);
  check("marcar devolve 1",
          reminder_toggle("c1", "Globo RJ", "Jornal\tda Noite", "https://a", ini, end_pos) == 1);
  check("tab in the title doesn't break the file",
          reminder_find("c1", ini, "Jornal da Noite") == 0);
  check("schedule 10 min late still matches",
          reminder_find("c1", ini + 600, "Jornal da Noite") == 0);
  check("another title at the same time doesn't match",
          reminder_find("c1", ini, "Novela") < 0);
  check("another channel doesn't match", reminder_find("c2", ini, "Jornal da Noite") < 0);
  reminder_adjust(0, ini + 600, end_pos + 600);
  check("adjusting moves the reminder to the new time", reminder_item(0)->ini == ini + 600);

  check("nothing is due an hour before", reminder_expired(now) < 0);
  check("due one minute before the start",
          reminder_expired(ini + 600 - REMINDER_PRECEDES_S) == 0);
  reminder_mark_notified(0);
  check("notified isn't due again", reminder_expired(ini + 700) < 0);

  // Restart: the profile's file brings the list and the "notified" state.
  reminder_load(1);
  check("restart reads the profile's list", reminder_n() == 1 && reminder_item(0)->notified);
  reminder_load(2);
  check("another profile has its own list", reminder_n() == 0);
  reminder_toggle("c9", "SporTV", "Futebol", "", ini, end_pos);
  reminder_load(1);
  check("going back to profile 1 doesn't bring profile 2's",
          reminder_n() == 1 && !strcmp(reminder_item(0)->channel, "c1"));

  check("desmarcar devolve 0",
          reminder_toggle("c1", "Globo RJ", "Jornal da Noite", "", ini + 600, end_pos) == 0);
  check("desmarcado some", reminder_n() == 0);

  reminder_toggle("c1", "Globo RJ", "A", "", ini, end_pos);
  reminder_toggle("c1", "Globo RJ", "B", "", end_pos, end_pos + 1800);
  check("pruning before the end removes nothing", reminder_prune(end_pos - 1) == 0);
  check("pruning removes what ended", reminder_prune(end_pos) == 1 && reminder_n() == 1 &&
          !strcmp(reminder_item(0)->title_text, "B"));

  { int k, r = 0;
    for (k = 0; k < REMINDER_MAX + 2; k++) {
      char t[16]; snprintf(t, sizeof t, "P%d", k);
      r = reminder_toggle("c3", "X", t, "", ini + k * 60, ini + k * 60 + 30);
    }
    check("lista cheia devolve -1", r == -1 && reminder_n() == REMINDER_MAX); }

  { char buf[256]; int m;
    snprintf(buf, sizeof buf, "lixo\n%lld\t%lld\t0\tc5\tCanal\tProg\t\n",
             (long long)ini, (long long)end_pos);
    m = reminder_of_text(buf);
    check("broken line in the file is skipped", m == 1 && !strcmp(reminder_item(0)->channel, "c5")); }

  reminder_forget_all();
  reminder_load(1);
  check("logout apaga as listas", reminder_n() == 0);

  if (failures) { printf("FAILED: %d\n", failures); return 1; }
  puts("PASS: lembretes de programa (marcar, casar, avisar, expirar, perfis).");
  return 0;
}
