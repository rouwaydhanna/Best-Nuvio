// Watch queue (src/queue.c): add/remove, order, next, binge flag, persistence.
#include "../src/queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *stored;
int data_write(const char *n, const char *c) { (void)n; free(stored); stored = strdup(c); return 1; }
char *data_read(const char *n) { (void)n; return stored ? strdup(stored) : NULL; }
static int failures;
#define OK(c, m) do { if (!(c)) { printf("FAILED: %s\n", m); failures++; } } while (0)
int main(void) {
  queue_load(1);
  OK(queue_n() == 0 && !queue_next(NULL), "starts empty");
  OK(queue_toggle("tt001", "movie", "A\tB"), "add 1");
  OK(queue_toggle("tt002:1:2", "series", "S"), "add 2 (episode id keeps the title id)");
  OK(!queue_toggle("x", "movie", "bad"), "non-IMDb refused");
  OK(queue_n() == 2 && queue_has("tt002") && !strcmp(queue_item(1)->imdb, "tt002"), "order and ids");
  OK(!strcmp(queue_item(0)->title_text, "A B"), "tabs stripped");
  OK(!strcmp(queue_next("tt001")->imdb, "tt002"), "next skips current");
  queue_set_binge(1);
  queue_load(1);
  OK(queue_n() == 2 && queue_binge(), "persisted");
  OK(!queue_toggle("tt001", "movie", "A"), "toggle removes");
  OK(queue_n() == 1 && !strcmp(queue_next(NULL)->imdb, "tt002"), "after remove");
  queue_clear();
  OK(queue_n() == 0, "clear");
  if (failures) { printf("%d failure(s)\n", failures); return 1; }
  printf("ok fila\n");
  return 0;
}
