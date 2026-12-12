// #92: the pipeline receives the whole URL; the probe and the ASS need the same URL.
#include "../src/video.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  char url[4096];
  const size_t sizes[] = { 900, 1200, 2000, sizeof url - 1 };
  for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
    memset(url, 'a', sizes[i]);
    memcpy(url, "https://example.test/", 21);
    memcpy(url + sizes[i] - 4, ".mkv", 4);
    url[sizes[i]] = 0;
    video_play(url);
    assert(strcmp(video_url_current(), url) == 0);
  }
  puts("video_url: ok");
  return 0;
}
