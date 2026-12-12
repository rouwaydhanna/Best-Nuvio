// The channel source queue (streams.c: stream_channel_first_live,
// stream_channel_next, stream_channel_deadline_long) against a local server
// that imitates what the C9 measured on 25/09 on HBO Mundi: the 4K returns
// 71 KB with no segment and PLAYS, the others don't answer the probe in 3 s.
#include "streams.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int port;
static void source2(Stream *s, const char *path_str) {
  memset(s, 0, sizeof *s);
  snprintf(s->url, sizeof s->url, "http://127.0.0.1:%d/%s", port, path_str);
}

int main(int argc, char **argv) {
  Stream l[5];
  int e, p;
  port = argc > 1 ? atoi(argv[1]) : 18771;

  // 1. None alive: 0 large (uncertain), 1 and 3 silent, 2 dead.
  source2(&l[0], "grande"); source2(&l[1], "muda1"); source2(&l[2], "morta");
  source2(&l[3], "muda3");
  stream_set_list(l, 4);
  e = stream_channel_first_live(8);
  printf("caso 1: escolhida %d\n", e);
  assert(e == 0);                       // the uncertain one goes ahead of the mute ones
  p = stream_channel_next(0); assert(p == 1);
  p = stream_channel_next(1); assert(p == 3);
  p = stream_channel_next(3); assert(p == 2);   // a morta entra, por ultimo
  p = stream_channel_next(2); assert(p == -1);
  // A probe with no live source reported nothing: full deadline for all.
  assert(stream_channel_deadline_long(1) && stream_channel_deadline_long(3));

  // 2. With one live: it opens, and the mute one after it gets a short deadline.
  source2(&l[0], "muda0"); source2(&l[1], "viva"); source2(&l[2], "grande");
  stream_set_list(l, 3);
  e = stream_channel_first_live(8);
  printf("caso 2: escolhida %d\n", e);
  assert(e == 1);
  assert(stream_channel_next(1) == 2);
  assert(stream_channel_next(2) == 0);
  assert(stream_channel_deadline_long(1) && stream_channel_deadline_long(2));
  assert(!stream_channel_deadline_long(0));

  // 3. New list without a probe: the old queue is void, back to the addon order.
  stream_set_list(l, 3);
  assert(stream_channel_next(1) == 2 && stream_channel_next(2) == -1);
  puts("canalfila: ok");
  return 0;
}
