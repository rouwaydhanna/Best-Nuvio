// Subtitle timing remembered per title/subtitle/source (src/sub_memo.c).
#include "../src/sub_memo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *stored;
int data_write(const char *n, const char *c) { (void)n; free(stored); stored = strdup(c); return 1; }
char *data_read(const char *n) { (void)n; return stored ? strdup(stored) : NULL; }
static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } } while (0)
int main(void) {
  char k1[SUB_MEMO_KEY], k2[SUB_MEMO_KEY], long_f[600];
  int ms = 0, origin = -1;
  double esc = 0;
  sub_memo_load(1);
  sub_memo_key(k1, sizeof k1, "tt1:2:3", "OpenSubtitles v3 12345", "4294967296");
  OK(!strchr(k1, ' '), "no spaces in key");
  OK(!sub_memo_fetch(k1, &ms, &esc, &origin), "empty");
  sub_memo_store(k1, -1300, 1.0, SUB_MEMO_MANUAL);
  OK(sub_memo_fetch(k1, &ms, &esc, &origin) && ms == -1300 && fabs(esc - 1) < 1e-9 && origin == 1, "saved");
  memset(long_f, 'x', sizeof long_f - 1); long_f[sizeof long_f - 1] = 0;
  sub_memo_key(k2, sizeof k2, "tt9", long_f, "Movie.2020.1080p.WEB-DL.mkv");
  OK(strlen(k2) < 120, "long part hashed");
  sub_memo_store(k2, 2350, 25.0 / 23.976, SUB_MEMO_AUTO);
  sub_memo_store(k1, 400, 1.0, SUB_MEMO_MANUAL);
  sub_memo_load(1);
  OK(sub_memo_fetch(k1, &ms, NULL, NULL) && ms == 400, "updated and persisted");
  OK(sub_memo_fetch(k2, &ms, &esc, &origin) && ms == 2350 && fabs(esc - 25.0 / 23.976) < 2e-6 && origin == 0, "scale persisted");
  { double ini[2] = { 1980.25, 3000 }, ex[2] = { 40.0, -2.5 }, gi[8], ge[8];
    sub_memo_store_pieces("tt9|x|y", 1500, 1.0, SUB_MEMO_AUTO, 2, ini, ex);
    sub_memo_load(1);
    OK(sub_memo_pieces("tt9|x|y", gi, ge) == 2 && fabs(gi[0] - 1980.25) < 1e-6 && fabs(ge[1] + 2.5) < 1e-6,
       "pieces persisted");
    OK(sub_memo_fetch("tt9|x|y", &ms, NULL, NULL) && ms == 1500, "key with pieces still found");
    OK(sub_memo_pieces(k1, gi, ge) == 0, "no pieces on a plain entry");
    sub_memo_store("tt9|x|y", 1600, 1.0, SUB_MEMO_MANUAL);
    OK(sub_memo_pieces("tt9|x|y", gi, ge) == 0, "plain save clears pieces"); }
  for (int i = 0; i < 420; i++) { char k[64]; snprintf(k, sizeof k, "tt%d|a|b", i); sub_memo_store(k, i, 1, 1); }
  OK(!sub_memo_fetch(k1, NULL, NULL, NULL) && sub_memo_fetch("tt419|a|b", &ms, NULL, NULL) && ms == 419, "oldest dropped");
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ok legmemo\n");
  return 0;
}
