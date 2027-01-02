// Channels that run one show all day, by name. The names come from tools/live-once.py.
#include "live_names.h"
#include "live_once_tab.h"
#include <stdlib.h>
#include <string.h>

static int byName(const void *a, const void *b) { return strcmp(a, *(const char *const *)b); }
static int known(const char *k) { return bsearch(k, ONCE, sizeof ONCE / sizeof *ONCE, sizeof *ONCE, byName) != NULL; }
int live_one_show(const char *name) {
  char k[200];
  live_name_key(name, k, sizeof k);
  if (known(k)) return 1;
  // "MTV Ex On The Beach", "The Nanny": the same show with and without the word in front.
  if (!strncmp(k, "mtv", 3) && strlen(k) > 9 && known(k + 3)) return 1;
  if (!strncmp(k, "the", 3) && strlen(k) > 9 && known(k + 3)) return 1;
  // "Storage Wars" is there as "Storage Wars by A&E", "Doctor Who Classic" as "Doctor Who".
  { static const char *const OF[] = { "byae", "byhistory" };
    size_t n = strlen(k);
    for (int i = 0; i < 2 && n + 12 < sizeof k; i++) { strcpy(k + n, OF[i]); if (known(k)) return 1; k[n] = 0; }
    if (n > 13 && !strcmp(k + n - 7, "classic")) { k[n - 7] = 0; if (known(k)) return 1; } }
  return 0;
}
