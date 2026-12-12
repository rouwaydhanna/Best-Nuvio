// Subtitle choice per title (src/sub_pref.c).
#include "../src/sub_pref.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *stored;
int data_write(const char *n, const char *c) { (void)n; free(stored); stored = strdup(c); return 1; }
char *data_read(const char *n) { (void)n; return stored ? strdup(stored) : NULL; }
static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } } while (0)
int main(void) {
  sub_pref_load(1);
  OK(!sub_pref_of_title("tt1"), "empty");
  sub_pref_store("tt1:2:3", "en");
  OK(sub_pref_of_title("tt1") && !strcmp(sub_pref_of_title("tt1:5:1"), "en"), "series-wide");
  sub_pref_store("tt1", "none");
  sub_pref_store("tt9", "pt-br");
  sub_pref_load(1);
  OK(!strcmp(sub_pref_of_title("tt1"), "none") && !strcmp(sub_pref_of_title("tt9"), "pt-br"), "persisted");
  for (int i = 0; i < 320; i++) { char id[16]; snprintf(id, sizeof id, "tt%d", 1000 + i); sub_pref_store(id, "fr"); }
  OK(!sub_pref_of_title("tt1") && sub_pref_of_title("tt1319"), "oldest dropped when full");
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ok legpref\n");
  return 0;
}
