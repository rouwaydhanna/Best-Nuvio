// THE COLLECTION POSTER GIF (#141): where it comes from and why it does not animate.
//
// The report: Netflix animates, Apple TV / Paramount+ / Prime Video / Crunchyroll
// do not, and the log said nothing about the still ones. See src/gif_collection.h.
//
// WHAT THIS TEST PROVES:
//   1. A GIF COVER WITHOUT focusGifUrl animates from the cover — decided by the BYTES (GIF8),
//      not by the URL; a WebP/JPEG cover does not become a source; a cover that has not
//      arrived yet is "not known yet", not "not a GIF"; focusGif, when there is one, wins;
//   2. a "GIF" that arrived in another format (WebP named giphy.gif) is reported
//      WITH THE MAGIC in the log; a one-frame GIF is reported as such; a really
//      animated GIF passes;
//   3. a URL with a query (giphy's carries a session cid) comes out sanitized: host +
//      last segment, without query, fragment or user:password;
//   4. CHANGING THE FOCUS between two folders with GIFs resets the question to the file and the
//      delay clock — and so does going back to the first; the same folder
//      gaining a source (the cover arrived and was a GIF) counts as a change;
//   5. the log is ONE line per poster per session: a provisional one can be
//      followed by a definitive one, a definitive one silences the poster.
//
//   bash tests/gif_collection.sh
#include "../src/gif_collection.h"
#include "../src/gif.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILE_ "/tmp/nuvio-gifcolecao.gif"
#define LOG "/tmp/nuvio-gifcolecao.log"

static const unsigned char GIF8[4] = {'G', 'I', 'F', '8'};
static const unsigned char WEBP[4] = {'R', 'I', 'F', 'F'};
static const unsigned char JPEG[4] = {0xFF, 0xD8, 0xFF, 0xE0};

static void write_out(const unsigned char *b, size_t n) {
  FILE *f = fopen(FILE_, "wb");
  assert(f && fwrite(b, 1, n, f) == n);
  fclose(f);
}

// 1x1 GIF with `quadros` frames (global palette of 2 colors, minimum LZW 2).
static size_t buildGif(unsigned char *b, int frames) {
  static const unsigned char cab[] = {
    'G','I','F','8','9','a', 1,0, 1,0, 0x80, 0, 0,  0,0,0, 255,255,255 };
  static const unsigned char frame_[] = {
    0x21,0xF9,4, 0x04, 10,0, 0, 0,            // controle grafico: 100 ms
    0x2C, 0,0, 0,0, 1,0, 1,0, 0,              // descritor 1x1
    2, 2, 0x44, 0x01, 0 };                    // LZW
  size_t n = 0;
  memcpy(b, cab, sizeof cab); n += sizeof cab;
  for (int i = 0; i < frames; i++) { memcpy(b + n, frame_, sizeof frame_); n += sizeof frame_; }
  b[n++] = 0x3B;
  return n;
}

// stdout to a file, and back, to check the log line.
static int saved = -1;
static void capture(void) {
  fflush(stdout);
  saved = dup(1);
  assert(freopen(LOG, "w", stdout));
}
static char was_read[4096];
static const char *release(void) {
  FILE *f;
  size_t n;
  fflush(stdout);
  dup2(saved, 1); close(saved);
  f = fopen(LOG, "r"); assert(f);
  n = fread(was_read, 1, sizeof was_read - 1, f); was_read[n] = 0; fclose(f);
  return was_read;
}

static void source2(void) {
  const char *cover_img = "https://media4.giphy.com/media/abc/giphy.gif?cid=1&ep=v1_gifs_search&rid=giphy.gif&ct=g";
  const char *coverPng = "https://cdn.exemplo/covers/apple.png";
  int daCover = -1;
  // Without focusGif and a GIF cover: animates from the cover.
  assert(gif_coll_source("", cover_img, GIF8, &daCover) == cover_img && daCover == 1);
  assert(gif_coll_source(NULL, cover_img, GIF8, &daCover) == cover_img && daCover == 1);
  // The same .gif URL delivering WebP or JPEG is not a source.
  assert(!gif_coll_source("", cover_img, WEBP, &daCover) && daCover == 0);
  assert(!gif_coll_source("", cover_img, JPEG, &daCover));
  assert(gif_coll_no_source(cover_img, WEBP) == GC_NO_GIF);
  // Cover that has not arrived yet: not known — provisional.
  assert(!gif_coll_source("", cover_img, NULL, &daCover));
  assert(gif_coll_no_source(cover_img, NULL) == GC_COVER_STILL);
  // Package cover (local path) will never have a magic: it is "no GIF", it does not wait.
  assert(gif_coll_no_source("colecoes/apple/cover.jpg", NULL) == GC_NO_GIF);
  assert(gif_coll_no_source("", NULL) == GC_NO_GIF);
  // PNG with GIF8 magic animates (the URL does not decide; the bytes do).
  assert(gif_coll_source("", coverPng, GIF8, &daCover) == coverPng && daCover == 1);
  // focusGif beats the cover, even a GIF cover.
  assert(!strcmp(gif_coll_source("https://x/foco.gif", cover_img, GIF8, &daCover), "https://x/foco.gif") && daCover == 0);
  printf("ok  GIF cover without focusGifUrl animates through the cover, decided by the bytes\n");
}

static void file(void) {
  unsigned char b[256], m[4];
  size_t n;
  // Animado de verdade.
  n = buildGif(b, 3); write_out(b, n);
  assert(gif_animated(FILE_) == 1);
  assert(gif_coll_reason_file(FILE_, gif_animated(FILE_), m) == GC_ANIMATE);
  // One frame only.
  n = buildGif(b, 1); write_out(b, n);
  assert(gif_animated(FILE_) == 0);
  assert(gif_coll_reason_file(FILE_, 0, m) == GC_ONE_FRAME && !memcmp(m, "GIF8", 4));
  // "giphy.gif" that arrived as WebP: the magic goes in the reason.
  { static const unsigned char webp[] = { 'R','I','F','F', 40,0,0,0, 'W','E','B','P',
                                         'V','P','8',' ', 0,0,0,0, 0,0,0,0 };
    write_out(webp, sizeof webp); }
  assert(gif_animated(FILE_) == 0);
  assert(gif_coll_reason_file(FILE_, 0, m) == GC_FORMAT && !memcmp(m, "RIFF", 4));
  // A file that does not exist: format 00000000, not "one frame".
  unlink(FILE_);
  assert(gif_coll_reason_file(FILE_, 0, m) == GC_FORMAT && !m[0] && !m[3]);
  // gif_refused fora do Tizen: nunca.
  assert(!gif_refused(FILE_));
  printf("ok  animated GIF passes, 1-frame GIF and WebP named .gif come out with the right reason\n");
}

static void sanitize(void) {
  char s[140];
  gif_coll_sanitize("https://media4.giphy.com/media/xT9IgG50Fb7Mi0prBC/giphy.gif?cid=790b7611&ep=v1_gifs_search&rid=giphy.gif&ct=g", s, sizeof s);
  assert(!strcmp(s, "media4.giphy.com/giphy.gif"));
  gif_coll_sanitize("https://usuario:senha@cdn.exemplo:8443/a/b/capa.gif#x", s, sizeof s);
  assert(!strcmp(s, "cdn.exemplo:8443/capa.gif"));
  gif_coll_sanitize("https://cdn.exemplo/pasta/?token=segredo", s, sizeof s);
  assert(!strcmp(s, "cdn.exemplo/pasta"));
  gif_coll_sanitize("https://cdn.exemplo?token=segredo", s, sizeof s);
  assert(!strcmp(s, "cdn.exemplo"));
  gif_coll_sanitize("", s, sizeof s);
  assert(!s[0]);
  assert(!strstr(s, "segredo"));
  // A small buffer doesn't overflow.
  { char p[8]; gif_coll_sanitize("https://media4.giphy.com/media/x/giphy.gif", p, sizeof p); assert(strlen(p) == 7); }
  printf("ok  URL with query comes out as host + last part, no query or user\n");
}

static void swapOfFocus(void) {
  GcFocus e;
  const char *gifA = "https://a/netflix.gif", *gifB = "https://b/appletv.gif";
  gif_coll_focus_start(&e);
  assert(e.last == -1 && e.animate == -1);
  // Focus on A: a change; same folder on the next frame: not.
  assert(gif_coll_focus(&e, 1, gifA, 1000) == 1 && e.since == 1000);
  e.animate = 1;
  assert(gif_coll_focus(&e, 1, gifA, 1016) == 0 && e.animate == 1 && e.since == 1000);
  // To B: A's answer must NOT hold for B.
  assert(gif_coll_focus(&e, 2, gifB, 2000) == 1);
  assert(e.animate == -1 && e.since == 2000 && !strcmp(e.source2, gifB));
  e.animate = 0; e.reasonFile = GC_ONE_FRAME;
  // And back to A: asks again, and B's reason does not stay.
  assert(gif_coll_focus(&e, 1, gifA, 3000) == 1 && e.animate == -1 && e.reasonFile == GC_ANIMATE);
  // The same folder gaining a source (the cover arrived and was a GIF): it is a change.
  assert(gif_coll_focus(&e, 3, NULL, 4000) == 1);
  assert(gif_coll_focus(&e, 3, NULL, 4016) == 0);
  assert(gif_coll_focus(&e, 3, "https://c/capa.gif", 4500) == 1 && e.since == 4500);
  printf("ok  moving focus between two folders with GIF resets the question and the delay\n");
}

static void log_(void) {
  const char *txt;
  const char *url = "https://media4.giphy.com/media/abc/giphy.gif?cid=segredo123&ct=g";
  gif_coll_logs_reset();
  capture();
  // Definitive with magic: one line, sanitized, with the magic.
  assert(gif_coll_register("c1|apple", "Apple TV", GC_FORMAT, url, 0, WEBP) == 1);
  assert(gif_coll_register("c1|apple", "Apple TV", GC_FORMAT, url, 0, WEBP) == 0);
  assert(gif_coll_register("c1|apple", "Apple TV", GC_FILE_STILL, url, 0, NULL) == 0);
  // Provisional, and then ONE definitive.
  assert(gif_coll_register("c1|prime", "Prime Video", GC_COVER_STILL, url, 1, NULL) == 1);
  assert(gif_coll_register("c1|prime", "Prime Video", GC_COVER_STILL, url, 1, NULL) == 0);
  assert(gif_coll_register("c1|prime", "Prime Video", GC_NO_GIF, url, 1, NULL) == 1);
  assert(gif_coll_register("c1|prime", "Prime Video", GC_NO_GIF, url, 1, NULL) == 0);
  // Animating is not a reason.
  assert(gif_coll_register("c1|netflix", "Netflix", GC_ANIMATE, url, 0, NULL) == 0);
  assert(gif_coll_register("c1|netflix", "Netflix", GC_DEVICE, url, 0, NULL) == 1);
  txt = release();
  assert(strstr(txt, "[gif] poster \"Apple TV\" doesn't animate: the file is not a GIF (magic 52494646) | focusGif media4.giphy.com/giphy.gif"));
  assert(strstr(txt, "\"Prime Video\" doesn't animate: no focusGifUrl and the cover hasn't arrived yet | cover"));
  assert(strstr(txt, "\"Prime Video\" doesn't animate: no focusGifUrl and the cover is not a GIF | cover"));
  assert(strstr(txt, "\"Netflix\" doesn't animate: this device doesn't animate GIFs"));
  assert(!strstr(txt, "segredo123") && !strstr(txt, "cid="));
  { int lines = 0; for (const char *p = txt; *p; p++) lines += *p == '\n'; assert(lines == 4); }
  printf("ok  one line per poster per session, sanitized, with the magic when the format is different\n");
}

int main(void) {
  source2();
  file();
  sanitize();
  swapOfFocus();
  log_();
  unlink(FILE_); unlink(LOG);
  printf("gifcolecao: tudo ok\n");
  return 0;
}
