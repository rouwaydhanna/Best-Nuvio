// No real network: confirms the search doesn't accept an actor namesake and
// publishes the sheet only after validating the name and the department on TMDB.
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/director.c"

const char *desc_key_tmdb(void) { return "test-key"; }
void desc_data_long(const char *iso, char *dst, size_t size) {
  snprintf(dst, size, "%s", iso);
}

char *net_download(const char *url, int seconds) {
  (void)seconds;
  if (strstr(url, "/search/person?")) {
    const char *json =
      "{\"results\":["
      "{\"id\":11,\"name\":\"Alex Silva\",\"known_for_department\":\"Acting\",\"profile_path\":\"/wrong.jpg\"},"
      "{\"id\":22,\"name\":\"Alex Silva\",\"known_for_department\":\"Directing\",\"profile_path\":\"/right.jpg\",\"known_for\":[{\"title\":\"Filme\",\"backdrop_path\":\"/hero.jpg\"}]}]}";
    return strdup(json);
  }
  if (strstr(url, "/person/22?")) {
    return strdup("{\"known_for_department\":\"Directing\",\"biography\":\"Uma ficha real.\",\"birthday\":\"1970-01-01\",\"place_of_birth\":\"Brasil\"}");
  }
  return NULL;
}

static int wait_sheet(const char *name_str) {
  for (int i = 0; i < 100; i++) {
    if (director_ready(name_str)) return 1;
    usleep(10000);
  }
  return 0;
}

int main(void) {
  director_request("alex silva");
  assert(wait_sheet("Alex Silva"));
  assert(strstr(director_photo("Alex Silva"), "/right.jpg"));
  assert(strcmp(director_photo("Alex Silva"), "https://image.tmdb.org/t/p/original/right.jpg") == 0);
  assert(strcmp(director_hero("Alex Silva"), "https://image.tmdb.org/t/p/original/hero.jpg") == 0);
  assert(strstr(director_bio("Alex Silva"), "ficha real"));
  puts("director cache: PASS (identity, department, published ficha)");
  return 0;
}
