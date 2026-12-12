// COST OF col_by_catalog, which is a hot path.
//
// The function has a nested scan (folders x sources) and the home assembly
// calls it once per declared catalog — with Xperience that's 605. The #18 fix
// added resolveBases inside the outer loop, so the cost has to be measured and
// not assumed.
//
// Measures the WORST case: nothing matches, so both scans run to the end every
// time.
#include "../src/collections.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

// The base is already known: it's the normal state after the probe has passed,
// and what leaves resolveBases with nothing to do besides the `base[0]` test.
const char *addons_base_by_id(const char *id) { (void)id; return "https://a/b"; }

#define FOLDERS 32
#define SOURCES 8
#define LAPS 1000000

int main(void) {
  char json[65536];
  size_t k = 0;
  int p, s;
  clock_t t0;
  double ms;
  volatile const ColFolder *trash = NULL;

  k += (size_t)snprintf(json + k, sizeof json - k, "{\"collections\":[{\"id\":\"c\",\"title\":\"C\",\"folders\":[");
  for (p = 0; p < FOLDERS; p++) {
    k += (size_t)snprintf(json + k, sizeof json - k,
                          "%s{\"id\":\"f%d\",\"title\":\"F%d\",\"sources\":[", p ? "," : "", p, p);
    for (s = 0; s < SOURCES; s++)
      k += (size_t)snprintf(json + k, sizeof json - k,
                            "%s{\"addonBaseUrl\":\"https://a/b\",\"type\":\"movie\",\"catalogId\":\"c%d_%d\"}",
                            s ? "," : "", p, s);
    k += (size_t)snprintf(json + k, sizeof json - k, "]}");
  }
  k += (size_t)snprintf(json + k, sizeof json - k, "]}]}");
  if (col_set_json(json) != FOLDERS) { puts("colcusto: FAILED to build the folders"); return 1; }

  t0 = clock();
  for (p = 0; p < LAPS; p++)
    trash = col_by_catalog("https://a/b", "movie", "nao_existe");
  ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
  (void)trash;
  printf("col_by_catalog: %d folders x %d sources, %d calls without a match = %.1f ms "
         "(%.0f ns por chamada)\n",
         FOLDERS, SOURCES, LAPS, ms, ms * 1e6 / LAPS);
  puts("colcusto: medido");
  return 0;
}
