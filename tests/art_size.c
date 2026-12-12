// The drawing-size variant (src/art_size.h). No network.
//
// The URLs are from the field log (LG 1.7 GB, 1.4.3): collection cover at TMDB
// `original` decoded at 480 and 704, still and metahub background.
#include "../src/art_size.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char out2[600];

static void becomes(const char *url, int limit, const char *expected) {
  out2[0] = 0;
  if (!art_size_url(url, limit, out2, sizeof out2) || strcmp(out2, expected)) {
    printf("FAILED  %s @%d\n  expected %s\n  got      %s\n", url, limit, expected, out2);
    assert(0);
  }
}

static void stays(const char *url, int limit) {
  if (art_size_url(url, limit, out2, sizeof out2)) {
    printf("FAILED  %s @%d should stay, got %s\n", url, limit, out2);
    assert(0);
  }
}

int main(void) {
  const char *orig = "https://image.tmdb.org/t/p/original/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg";

  // 1. TMDB `original`: the smallest on the ladder that covers the ceiling.
  becomes(orig, 480, "https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  becomes(orig, 704, "https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  becomes(orig, 780, "https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  becomes(orig, 800, "https://image.tmdb.org/t/p/w1280/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  becomes(orig, 1280, "https://image.tmdb.org/t/p/w1280/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  becomes(orig, 288, "https://image.tmdb.org/t/p/w300/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg");
  puts("ok  TMDB original -> w300/w780/w1280 by the ceiling");

  // 2. A 1920 hero (and any ceiling above 1280) stays at original:
  //    it is the promotion that asks for this, and it cannot receive a w1280.
  stays(orig, 1312);
  stays(orig, 1920);
  puts("ok  teto acima de 1280 fica em original (promocao a heroi intacta)");

  // 3. wNNN only goes down when it is worth 1.5x; never goes up; never below the ceiling.
  becomes("https://image.tmdb.org/t/p/w1280/abc.jpg", 704, "https://image.tmdb.org/t/p/w780/abc.jpg");
  stays("https://image.tmdb.org/t/p/w1280/abc.jpg", 800);    // w1280 is already the right fit
  stays("https://image.tmdb.org/t/p/w1280/abc.jpg", 1920);   // doesn't go up
  stays("https://image.tmdb.org/t/p/w342/abc.jpg", 288);     // 342 -> 300: no gain
  becomes("https://image.tmdb.org/t/p/w500/abc.jpg", 288, "https://image.tmdb.org/t/p/w300/abc.jpg");
  stays("https://image.tmdb.org/t/p/w780/abc.jpg", 704);
  stays("https://image.tmdb.org/t/p/w185/abc.jpg", 128);
  stays("https://image.tmdb.org/t/p/h632/abc.jpg", 128);     // profile by height
  becomes("http://image.tmdb.org/t/p/original/logo.png?x=1", 480, "http://image.tmdb.org/t/p/w780/logo.png?x=1");
  puts("ok  TMDB wNNN: only goes down with a gain, no upscaling, hNNN intact");

  // 4. Still do metahub: w780/w1280/original.
  becomes("https://episodes.metahub.space/tt33083249/1/5/original.jpg", 704,
       "https://episodes.metahub.space/tt33083249/1/5/w780.jpg");
  becomes("https://episodes.metahub.space/tt33083249/1/5/original.jpg", 1280,
       "https://episodes.metahub.space/tt33083249/1/5/w1280.jpg");
  becomes("https://episodes.metahub.space/tt33083249/1/5/w1280.jpg", 544,
       "https://episodes.metahub.space/tt33083249/1/5/w780.jpg");
  stays("https://episodes.metahub.space/tt33083249/1/5/original.jpg", 1920);
  stays("https://episodes.metahub.space/tt33083249/1/5/w780.jpg", 416);
  puts("ok  metahub still through the w780/w1280/original ladder");

  // 5. Metahub background: small (480x270) only when it covers; medium is 1920.
  becomes("https://images.metahub.space/background/medium/tt3032476/img", 416,
       "https://images.metahub.space/background/small/tt3032476/img");
  becomes("https://images.metahub.space/background/medium/tt3032476/img", 480,
       "https://images.metahub.space/background/small/tt3032476/img");
  stays("https://images.metahub.space/background/medium/tt3032476/img", 544);
  stays("https://images.metahub.space/background/small/tt3032476/img", 128);
  stays("https://images.metahub.space/poster/medium/tt3032476/img", 128);
  stays("https://images.metahub.space/logo/medium/tt3032476/img", 128);
  puts("ok  fundo do metahub: small ate 480, medium acima; cartaz e logo intactos");

  // 6. Unknown host, local path, invalid ceiling, small output.
  stays("https://pub-c3220058d0b8427593faaf225ea539fd.r2.dev/Backdrops%20festivales/Oscars/Untitled%20design.png", 704);
  stays("https://proxy.example/?u=https://image.tmdb.org/t/p/original/a.jpg", 704);
  stays("/app/art/00.jpg", 416);
  stays("nuvio.invalid/arte/tmdb/w1280/tt0468569", 416);
  stays(orig, 0);
  stays(NULL, 704);
  assert(!art_size_url(orig, 704, out2, 20));
  puts("ok  unknown host, local, ceiling 0 and short output stay as they came");

  puts("artetamanho: tudo ok");
  return 0;
}
