// Matroska chapters: the parser is hand-written EBML and every error in it is
// SILENT — a one-byte offset returns zero chapters, or worse, a time a thousand
// times wrong without looking wrong. This test builds files in memory with
// the right tree and checks what comes out.
#include "../src/mkv.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

// mkv.c reads over the network; here we exercise the parser through the public path, so the
// test builds the buffer and calls the internal function via include of the source.
#define main mkv_main_not_used
#include "../src/mkv.c"
#undef main

static int failures;
static void ok(int cond, const char *o) {
  printf("  %-46s %s\n", o, cond ? "ok" : "FALHOU");
  if (!cond) failures++;
}

// --- montagem de EBML -------------------------------------------------------
static unsigned char buf[4096];
static long n;

static void put(const unsigned char *b, long k) { memcpy(buf + n, b, k); n += k; }
static void id1(unsigned char v) { put(&v, 1); }
static void id2(unsigned long v) { unsigned char b[2]={(unsigned char)(v>>8),(unsigned char)v}; put(b,2); }
static void id4(unsigned long v) {
  unsigned char b[4]={(unsigned char)(v>>24),(unsigned char)(v>>16),
                      (unsigned char)(v>>8),(unsigned char)v};
  put(b,4);
}
// Size in 4 bytes: marker 0x10 on the first, so as not to have to compute
// different widths on every patch.
static long size4(void) { long p = n; unsigned char b[4]={0x10,0,0,0}; put(b,4); return p; }
static void closes(long p) {
  long v = n - p - 4;
  buf[p]   = (unsigned char)(0x10 | ((v >> 24) & 0x0F));
  buf[p+1] = (unsigned char)(v >> 16);
  buf[p+2] = (unsigned char)(v >> 8);
  buf[p+3] = (unsigned char)v;
}
static void uint8b(unsigned long long v) {
  unsigned char b[9]; int i;
  b[0] = 0x88;                       // tamanho 8
  for (i = 0; i < 8; i++) b[1+i] = (unsigned char)(v >> (56 - 8*i));
  put(b, 9);
}
static void str(const char *s) {
  size_t k = strlen(s);
  unsigned char t = (unsigned char)(0x80 | k);   // cabe em 1 byte ate 127
  put(&t, 1); put((const unsigned char *)s, (long)k);
}

// Um capitulo: ChapterAtom { ChapterTimeStart, ChapterDisplay { ChapString } }
static void chapter(unsigned long long ns, const char *name_str) {
  long a;
  id1(0xB6); a = size4();
    id1(0x91); uint8b(ns);
    if (name_str) { long d; id1(0x80); d = size4(); id1(0x85); str(name_str); closes(d); }
  closes(a);
}

static void starts(void) { n = 0; }
static long opensChapters(void) { long c; id4(0x1043A770UL); c = size4(); return c; }

int main(void) {
  MkvCap caps[MKV_MAX_CAPS];
  int k;

  printf("capitulos do matroska\n");

  // 1. Tres capitulos, o ultimo nomeado "End Credits".
  starts();
  { long c = opensChapters(); long e;
    id2(0x45B9UL); e = size4();
      chapter(0ULL,              "Opening");
      chapter(1800ULL*1000000000ULL, "Act Two");
      chapter(5820ULL*1000000000ULL, "End Credits");
    closes(e); closes(c); }
  // Skips the ID and size of Chapters to hand over the content, as findTracks
  // does when it finds the element.
  k = readChapters(buf + 8, n - 8, caps, MKV_MAX_CAPS);
  ok(k == 3, "tres capitulos lidos");
  ok(k == 3 && caps[0].start == 0.0, "primeiro comeca em 0s");
  // NANOSECONDS, not TimecodeScale units: 5820s is 1h37, not 5.8s.
  ok(k == 3 && caps[2].start > 5819.0 && caps[2].start < 5821.0,
     "ultimo em 5820s (nanossegundos, nao escala)");
  ok(k == 3 && !strcmp(caps[2].name_str, "End Credits"), "nome do ultimo lido");

  // 2. acharCreditos by NAME, even when it is not the last one.
  ok(mkv_credits_named(caps, k) > 5819.0, "creditos achados pelo nome");

  // 3. Name in Portuguese and with an accent.
  starts();
  { long c = opensChapters(); long e;
    id2(0x45B9UL); e = size4();
      chapter(0ULL, "Abertura");
      chapter(4200ULL*1000000000ULL, "Créditos finais");
    closes(e); closes(c); }
  k = readChapters(buf + 8, n - 8, caps, MKV_MAX_CAPS);
  ok(k == 2 && mkv_credits_named(caps, k) > 4199.0, "creditos em portugues com acento");

  // 4. Chapters WITHOUT a name: acharCreditos does not guess — whoever decides by position
  //    is video_credits(), which knows the duration.
  starts();
  { long c = opensChapters(); long e;
    id2(0x45B9UL); e = size4();
      chapter(0ULL, NULL);
      chapter(600ULL*1000000000ULL, NULL);
    closes(e); closes(c); }
  k = readChapters(buf + 8, n - 8, caps, MKV_MAX_CAPS);
  ok(k == 2, "capitulos sem nome ainda sao lidos");
  ok(mkv_credits_named(caps, k) == 0.0, "sem nome, nao inventa creditos");

  // 5. Name that CONTAINS the word but is not the chapter (e.g. "Credits Roll" is,
  //    but "Discredited" would also match 'credit' — records the limit).
  starts();
  { long c = opensChapters(); long e;
    id2(0x45B9UL); e = size4();
      chapter(120ULL*1000000000ULL, "Credits Roll");
    closes(e); closes(c); }
  k = readChapters(buf + 8, n - 8, caps, MKV_MAX_CAPS);
  ok(k == 1 && mkv_credits_named(caps, k) > 119.0, "\"Credits Roll\" casa");

  // 5b. #115: "Opening Credits" at the start AND "End Credits" at the end. The
  //     LAST one counts: the first put the related panel at 90 s into the movie.
  starts();
  { long c = opensChapters(); long e;
    id2(0x45B9UL); e = size4();
      chapter(0ULL, "Prologue");
      chapter(90ULL*1000000000ULL, "Opening Credits");
      chapter(3000ULL*1000000000ULL, "Act II");
      chapter(6900ULL*1000000000ULL, "End Credits");
    closes(e); closes(c); }
  k = readChapters(buf + 8, n - 8, caps, MKV_MAX_CAPS);
  ok(k == 4 && mkv_credits_named(caps, k) > 6899.0,
     "abertura e final nomeados: vale o final");

  // 6. Lixo: nao pode travar nem devolver numero absurdo.
  starts();
  { int i; for (i = 0; i < 64; i++) { unsigned char b = (unsigned char)(i * 7); put(&b, 1); } }
  k = readChapters(buf, n, caps, MKV_MAX_CAPS);
  ok(k >= 0 && k <= MKV_MAX_CAPS, "lixo nao trava nem estoura");

  printf(failures ? "\nFALHOU\n" : "\nmkv capitulos: PASS (nanossegundos, nome, acento, sem nome, lixo)\n");
  return failures ? 1 : 0;
}
