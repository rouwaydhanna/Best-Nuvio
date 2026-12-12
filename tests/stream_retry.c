// Automatic fallback regression: a source that hung cannot be chosen again
// while there are still better candidates in the same list.
#include "streams.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void source2(Stream *s, const char *url, int height_px, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->url, sizeof s->url, "%s", url);
  snprintf(s->label2, sizeof s->label2, "Source %d", height_px);
  s->height_px = height_px;
  s->mp4 = mp4;
}

int main(void) {
  Stream list[3];
  source2(&list[0], "https://fonte.invalid/4k.mp4", 2160, 1);
  source2(&list[1], "https://fonte.invalid/1080.mp4", 1080, 1);
  source2(&list[2], "https://fonte.invalid/720.mp4", 720, 1);
  stream_set_list(list, 3);
  assert(stream_auto() == 0);
  assert(stream_auto_delete(0) == 1);
  assert(stream_auto() == 1);
  assert(stream_auto_delete(1) == 1);
  assert(stream_auto() == 2);
  assert(stream_auto_delete(2) == 1);
  assert(stream_auto() == -1);
  stream_set_list(list, 3);
  assert(stream_auto() == 0);
  puts("stream_retry: source fails and the next candidate takes over");

  // NOT CACHED ON THE DEBRID (AIOStreams' "⏳", record 1163): the automatic
  // prefers the cached one, even at a lower resolution, and the non-cached one
  // stays in the queue as the last option.
  source2(&list[0], "https://aio.invalid/p/4k", 2160, 1);
  list[0].outsideCache = 1;
  source2(&list[1], "https://aio.invalid/p/1080", 1080, 1);
  source2(&list[2], "https://aio.invalid/p/720", 720, 1);
  list[2].outsideCache = 1;
  stream_set_list(list, 3);
  assert(stream_auto() == 1);
  assert(stream_auto_delete(1) == 1);
  assert(stream_auto() == 0);     // only the non-cached one is left: the one with the highest resolution
  puts("stream_retry: automatico prefere a cacheada; fora de cache fica por ultimo");

  // MANUAL CHOICE (stream_resolve_chosen) without network: a row with a url
  // returns the url at once; a list swapped in the middle returns -1 and records
  // nothing.
  { char url[4096], serv[32]; int pct = 0;
    unsigned g = stream_list_gen();
    assert(stream_resolve_chosen(1, g, url, sizeof url, serv, sizeof serv, &pct) == 1);
    assert(!strcmp(url, "https://aio.invalid/p/1080"));
    stream_set_list(list, 3);
    assert(stream_resolve_chosen(1, g, url, sizeof url, serv, sizeof serv, &pct) == -1);
    assert(!url[0]);
    assert(stream_resolve_chosen(7, stream_list_gen(), url, sizeof url,
                                     serv, sizeof serv, &pct) == -1);
  }
  puts("stream_retry: manual pick with a ready url doesn't go to debrid; swapped list doesn't write");
  return 0;
}
