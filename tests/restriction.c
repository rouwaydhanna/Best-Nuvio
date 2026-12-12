// Age-rating limit (src/restriction.c): rating parsing and blocking.
#include "../src/restriction.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *stored;
int data_write(const char *n, const char *c) { (void)n; free(stored); stored = strdup(c); return 1; }
char *data_read(const char *n) { (void)n; return stored ? strdup(stored) : NULL; }
static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } } while (0)
int main(void) {
  OK(restriction_age("PG-13") == 13, "PG-13");
  OK(restriction_age("tv-ma") == 17, "TV-MA");
  OK(restriction_age("L") == 0, "L");
  OK(restriction_age(" 16 ") == 16, "16");
  OK(restriction_age("FSK 12") == 12, "FSK 12");
  OK(restriction_age("18+") == 18, "18+");
  OK(restriction_age("") == -1 && restriction_age(NULL) == -1, "empty");
  OK(restriction_age("NR") == -1, "NR");
  restriction_load(2);
  OK(restriction_limit() == 0 && !restriction_blocks("R"), "no limit by default");
  restriction_set(3);   // up to 12
  OK(restriction_blocks("PG-13") && restriction_blocks("R") && !restriction_blocks("12"), "up to 12");
  OK(!restriction_blocks(NULL) && !restriction_blocks("NR"), "unknown not blocked");
  restriction_load(2);
  OK(restriction_limit() == 3, "persisted");
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ok restricao\n");
  return 0;
}
