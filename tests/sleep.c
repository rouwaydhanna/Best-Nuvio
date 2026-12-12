// Sleep timer and "Still watching?" counter (src/sleep.c).
#include "../src/sleep.h"
#include <stdio.h>
#include <string.h>

const char *i18n(const char *s) { return s; }
static int failures;
#define CHECKS(c) do { if (!(c)) { printf("FALHOU %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void) {
  Uint32 t = 1000;
  CHECKS(!sleep_on() && !sleep_won(t));
  sleep_cycle(t);                                   // 15 min
  CHECKS(sleep_on() && !sleep_end_episode());
  CHECKS(strstr(sleep_label(t), "15 min (15 left)") != NULL);
  CHECKS(strstr(sleep_label(t + 60000 * 5), "(10 left)") != NULL);
  CHECKS(!sleep_won(t + 15 * 60000 - 1));
  CHECKS(sleep_won(t + 15 * 60000));
  CHECKS(!sleep_on() && !sleep_won(t + 16 * 60000));   // fires once, then off
  for (int i = 0; i < 6; i++) sleep_cycle(t);        // 15,30,45,60,90,end
  CHECKS(sleep_end_episode() && !sleep_won(t + 999 * 60000));
  sleep_cycle(t);                                    // wraps to off
  CHECKS(!sleep_on());

  for (int i = 0; i < SLEEP_AUTO_MAX - 1; i++) sleep_auto_advanced();
  CHECKS(!sleep_ask());
  sleep_auto_advanced();
  CHECKS(sleep_ask());
  sleep_key();
  CHECKS(!sleep_ask());
  if (!failures) printf("sono: tudo ok\n");
  return failures != 0;
}
