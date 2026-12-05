// THE ANIMATED GIF DETECTOR, WITHOUT DECODING A PIXEL AND WITHOUT A FILE IN THE REPOSITORY.
//
// gif_animado() answers "does this file have more than one frame?" by walking the
// GIF's block structure, which is all size-prefixed. It is the question
// that separates the collection cover that needs to animate (#29) from the one that only needs to be
// drawn: on Tizen the answer "yes" sends the cover to gif_textura(), and on
// webOS it changes nothing because there is no animation decoder there.
//
// WHY THE GIFS ARE ASSEMBLED HERE, BYTE BY BYTE, and not stored in
// tests/fixtures: a binary GIF in the repository does not say what is being
// tested. Written like this, each case is readable — you can see the frame has a
// local palette by looking at the bit, and you can cut the file at a CHOSEN point
// instead of at a magic offset.
//
// WHAT THIS TEST PROVES:
//   1. one frame is not an animation; two frames are;
//   2. the graphic control extension (the block that carries the delay between
//      frames, and which in practice every animated GIF has) does not confuse the count;
//   3. a local palette — which changes the SIZE of the image descriptor — does not either;
//   4. a file truncated at ANY point terminates, does not read outside the buffer (this
//      is only worth anything under ASan: SANITIZE=1 bash tests/gif.sh) and does not invent
//      animation before seeing the second frame;
//   5. a file that is not a GIF, an empty file and a file that does not exist return
//      0 instead of trying to interpret the garbage;
//   6. the DECODER (1.4.7) composes each frame exactly as the GIF89a model
//      dictates (LZW, palettes, interlacing, transparency, disposals),
//      reduces by box average, and survives a cut or corrupted file;
//   7. the DECODE THREAD delivers strips that, summed in order, rebuild the
//      output, and closing neither waits nor leaks.
//
//   bash tests/gif.sh
//   SANITIZE=1 bash tests/gif.sh
#include "../src/gif.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#define CAMINHO "/tmp/nuvio-gif-teste.gif"

// --- montador ---------------------------------------------------------------
static unsigned char buf[8192];
static size_t nbuf;
// Where b1 writes to: `buf`, or the big buffer of the tests with pixels.
static unsigned char *gBuf = buf;
static size_t gCap = sizeof buf;
static int    nQuadros;           // how many quadro() calls have gone into the buffer
static size_t offSegundoQuadro;   // where the 0x2C separator of the 2nd frame landed

static void b1(unsigned v) { assert(nbuf < gCap); gBuf[nbuf++] = (unsigned char)v; }
static void b2(unsigned v) { b1(v & 0xFF); b1((v >> 8) & 0xFF); }
static void bn(const char *s, size_t n) { for (size_t i = 0; i < n; i++) b1((unsigned char)s[i]); }

// Header + logical screen descriptor. `paleta` turns on the GLOBAL palette, which is
// 3 * 2^(N+1) bytes right after the descriptor — with N=0, six bytes. The detector
// has to skip them to find the first block.
static void cabecalho(const char *assinatura, int paleta) {
  nbuf = 0; nQuadros = 0; offSegundoQuadro = 0;
  bn(assinatura, 6);
  b2(2); b2(2);                    // 2x2 pixels; the size does not matter here
  b1(paleta ? 0x80 : 0x00);        // bit 7: ha paleta global, N = 0
  b1(0);                           // cor de fundo
  b1(0);                           // proporcao do pixel
  if (paleta) for (int i = 0; i < 6; i++) b1(0);
}

// A chain of sub-blocks with ONE sub-block of `n` bytes, plus the terminator.
static void subBlocos(unsigned n) {
  b1(n);
  for (unsigned i = 0; i < n; i++) b1(0x00);
  b1(0x00);                        // tamanho zero fecha a cadeia
}

// Graphic control extension: it is what carries the delay between frames, and
// it comes BEFORE each image in a real animated GIF.
static void controleGrafico(void) {
  b1(0x21); b1(0xF9);
  b1(4); b1(0x00); b2(10); b1(0x00);   // sub-bloco de 4 bytes
  b1(0x00);
}

// NETSCAPE2.0 application extension (the repeat block). It serves to prove the
// sub-block chain with MORE THAN ONE sub-block.
static void extensaoNetscape(void) {
  b1(0x21); b1(0xFF);
  b1(11); bn("NETSCAPE2.0", 11);
  b1(3); b1(1); b2(0);
  b1(0x00);
}

// A frame. `paletaLocal` turns on the LOCAL palette, which changes the block size:
// anyone who counts 9 fixed bytes of descriptor and moves on lands in the middle of the
// palette and stops understanding the file.
static void quadro(int paletaLocal) {
  // Where the SECOND frame starts: the truncation test uses this offset to
  // know up to where the file still cannot be called animated.
  if (nQuadros == 1) offSegundoQuadro = nbuf;
  nQuadros++;
  b1(0x2C);
  b2(0); b2(0); b2(2); b2(2);          // esquerda, topo, largura, altura
  b1(paletaLocal ? 0x80 : 0x00);       // bit 7: ha paleta local, N = 0
  if (paletaLocal) for (int i = 0; i < 6; i++) b1(0);
  b1(2);                               // tamanho minimo do codigo LZW
  subBlocos(3);                        // dados comprimidos, que ninguem le
}

static void fim(void) { b1(0x3B); }

static void gravarBruto(const unsigned char *p, size_t n) {
  FILE *f = fopen(CAMINHO, "wb");
  size_t esc;
  int fechou;
  assert(f);
  esc = n ? fwrite(p, 1, n, f) : 0;
  fechou = fclose(f);
  assert(esc == n && fechou == 0);
}

// The first `n` bytes of what was assembled. `n` equal to nbuf writes everything, and
// zero writes an EMPTY file — which is a test case, not a shortcut.
static void gravar(size_t n) {
  assert(n <= nbuf);
  gravarBruto(buf, n);
}

static void gravarTudo(void) { gravarBruto(buf, nbuf); }

// --- decoder (1.4.7) ---------------------------------------------------------
//
// THE PIXELS ARE NOW OURS, so the test needs GIFs with real pixels. The LZW
// encoder below is the format's, with no shortcut: a dictionary that
// grows, a code width that rises from minimum+1 up to 12 bits, CLEAR when the
// table fills. And the frames have patterns that force the decoder's hard cases:
// the KwKwK sequence (a long run of a single index), the width increase,
// the full table (256-color noise), local palette,
// interlacing, transparency and disposals 1, 2 and 3.
//
// THE RESULT IS CHECKED AGAINST A MODEL, and not against another decoder:
// the test knows the indices it wrote, composes the expected screen by the GIF89a
// rules and compares pixel by pixel with gif_dec_composta.

static uint16_t filho[4096][256];   // code for (prefix, symbol), 0 = there is none

static unsigned char lzwSaida[1 << 20];
static size_t lzwN;
static uint32_t lzwBits;
static int lzwNb;
static void lzwEmitir(int cod, int larg) {
  lzwBits |= (uint32_t)cod << lzwNb;
  lzwNb += larg;
  while (lzwNb >= 8) { assert(lzwN < sizeof lzwSaida); lzwSaida[lzwN++] = (unsigned char)(lzwBits & 0xFF); lzwBits >>= 8; lzwNb -= 8; }
}
// Encodes `n` indices and writes to buf: minimum size + sub-blocks.
static void lzwBloco(const unsigned char *idx, size_t n, int minimo) {
  int clear = 1 << minimo, eoi = clear + 1, prox = eoi + 1, larg = minimo + 1, atual;
  size_t i, p;
  lzwN = 0; lzwBits = 0; lzwNb = 0;
  memset(filho, 0, sizeof filho);
  lzwEmitir(clear, larg);
  atual = idx[0];
  for (i = 1; i < n; i++) {
    int s = idx[i];
    if (filho[atual][s]) { atual = filho[atual][s]; continue; }
    lzwEmitir(atual, larg);
    if (prox < 4096) {
      filho[atual][s] = (uint16_t)prox++;
      if (prox > (1 << larg) && larg < 12) larg++;
    } else {
      lzwEmitir(clear, larg);
      memset(filho, 0, sizeof filho);
      prox = eoi + 1; larg = minimo + 1;
    }
    atual = s;
  }
  lzwEmitir(atual, larg);
  // The decoder creates an entry when reading the last code; if it reaches
  // 2^larg, it already expects the END one bit wider.
  if (prox < 4096 && prox + 1 > (1 << larg) && larg < 12) larg++;
  lzwEmitir(eoi, larg);
  if (lzwNb) { lzwSaida[lzwN++] = (unsigned char)(lzwBits & 0xFF); lzwBits = 0; lzwNb = 0; }
  b1((unsigned)minimo);
  for (p = 0; p < lzwN; p += 255) {
    size_t k = lzwN - p < 255 ? lzwN - p : 255;
    b1((unsigned)k);
    for (i = 0; i < k; i++) b1(lzwSaida[p + i]);
  }
  b1(0);
}

static unsigned char grande[1 << 21];   // buffer for the GIFs with pixels
// The assembler above writes to `buf` (8 KB); the GIFs here are bigger.
#define USAR_GRANDE() do { gBuf = grande; gCap = sizeof grande; } while (0)

typedef struct { int esq, topo, larg, alt, descarte, transp, entrel, palLocal; } Q;
#define MAXW 320
#define MAXH 200
static unsigned char idxDe[8][MAXW * MAXH];      // indices por quadro (ordem de linha real)
static uint32_t palG[256], palL[256];

static uint32_t rgba(int r, int g, int b) { return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xFF000000u; }

// Assembles a GIF of `nq` frames in `grande`. Returns the size.
static size_t montarGif(int W, int H, int bitsPal, const Q *q, int nq) {
  int k, i, nPal = 1 << bitsPal;
  nbuf = 0;
  bn("GIF89a", 6); b2((unsigned)W); b2((unsigned)H);
  b1(0x80 | (unsigned)(bitsPal - 1)); b1(0); b1(0);
  for (i = 0; i < nPal; i++) { b1(palG[i] & 0xFF); b1((palG[i] >> 8) & 0xFF); b1((palG[i] >> 16) & 0xFF); }
  extensaoNetscape();
  for (k = 0; k < nq; k++) {
    unsigned char seq[MAXW * MAXH];
    int n = 0, y, x, linhas = q[k].alt;
    b1(0x21); b1(0xF9); b1(4);
    b1((unsigned)((q[k].descarte << 2) | (q[k].transp >= 0 ? 1 : 0)));
    b2(4); b1(q[k].transp >= 0 ? (unsigned)q[k].transp : 0); b1(0);
    b1(0x2C); b2((unsigned)q[k].esq); b2((unsigned)q[k].topo); b2((unsigned)q[k].larg); b2((unsigned)q[k].alt);
    b1((q[k].palLocal ? 0x80 | (unsigned)(bitsPal - 1) : 0) | (q[k].entrel ? 0x40 : 0));
    if (q[k].palLocal)
      for (i = 0; i < nPal; i++) { b1(palL[i] & 0xFF); b1((palL[i] >> 8) & 0xFF); b1((palL[i] >> 16) & 0xFF); }
    // Interlaced: the rows go to the file in the order of the four passes.
    { static const int ini[4] = { 0, 4, 2, 1 }, passo[4] = { 8, 8, 4, 2 };
      int pas;
      if (q[k].entrel) {
        for (pas = 0; pas < 4; pas++)
          for (y = ini[pas]; y < linhas; y += passo[pas])
            for (x = 0; x < q[k].larg; x++) seq[n++] = idxDe[k][y * q[k].larg + x];
      } else {
        for (y = 0; y < linhas; y++)
          for (x = 0; x < q[k].larg; x++) seq[n++] = idxDe[k][y * q[k].larg + x];
      } }
    lzwBloco(seq, (size_t)n, bitsPal < 2 ? 2 : bitsPal);
  }
  b1(0x3B);
  return nbuf;
}

// THE MODEL: the expected screen after each frame, by the GIF89a rules.
static void modelo(int W, int H, const Q *q, int nq, int ate, uint32_t *tela) {
  static uint32_t salvo[MAXW * MAXH];
  int k, x, y;
  memset(tela, 0, (size_t)W * H * 4);
  for (k = 0; k <= ate && k < nq; k++) {
    if (k > 0) {
      const Q *a = &q[k - 1];
      if (a->descarte == 2)
        for (y = a->topo; y < a->topo + a->alt && y < H; y++)
          for (x = a->esq; x < a->esq + a->larg && x < W; x++) tela[y * W + x] = 0;
      if (a->descarte == 3)
        for (y = a->topo; y < a->topo + a->alt && y < H; y++)
          for (x = a->esq; x < a->esq + a->larg && x < W; x++) tela[y * W + x] = salvo[y * W + x];
    }
    if (q[k].descarte == 3) memcpy(salvo, tela, (size_t)W * H * 4);
    for (y = 0; y < q[k].alt; y++)
      for (x = 0; x < q[k].larg; x++) {
        int c = idxDe[k][y * q[k].larg + x], X = q[k].esq + x, Y = q[k].topo + y;
        if (X >= W || Y >= H || c == q[k].transp) continue;
        tela[Y * W + X] = q[k].palLocal ? palL[c] : palG[c];
      }
  }
}

static uint32_t esperado[MAXW * MAXH];

static void decodificador(void) {
  enum { W = 64, H = 40 };
  Q q[6];
  size_t n;
  int k, i, x, y;
  unsigned rnd = 12345;
  USAR_GRANDE();
  for (i = 0; i < 256; i++) { palG[i] = rgba(i, 255 - i, (i * 7) & 255); palL[i] = rgba((i * 3) & 255, i, 128); }

  // Frame 0: full screen, stripes + 16-color noise (growing codes).
  q[0] = (Q){ 0, 0, W, H, 1, -1, 0, 0 };
  for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
    rnd = rnd * 1103515245u + 12345u;
    idxDe[0][y * W + x] = (unsigned char)(y < 10 ? 3 : ((rnd >> 16) & 15));
  }
  // Quadro 1: parcial, transparente no meio (indice 5), descarte 2.
  q[1] = (Q){ 10, 5, 20, 12, 2, 5, 0, 0 };
  for (i = 0; i < 20 * 12; i++) idxDe[1][i] = (unsigned char)((i % 20 > 5 && i % 20 < 14) ? 5 : 7 + i % 3);
  // Quadro 2: parcial, ENTRELACADO, paleta local, descarte 3.
  q[2] = (Q){ 30, 3, 25, 30, 3, -1, 1, 1 };
  for (i = 0; i < 25 * 30; i++) idxDe[2][i] = (unsigned char)(((i / 25) * 2 + (i % 25) / 8) & 15);
  // Frame 3: a run of a single index (KwKwK) over what 2 restored.
  q[3] = (Q){ 0, 20, W, 10, 0, -1, 0, 0 };
  memset(idxDe[3], 9, W * 10);
  // Frame 4: goes off the screen edge (clipped rectangle), transparent 0.
  q[4] = (Q){ 50, 30, 30, 20, 1, 0, 0, 0 };
  for (i = 0; i < 30 * 20; i++) idxDe[4][i] = (unsigned char)(i % 4);
  n = montarGif(W, H, 4, q, 5);

  { GifDec *d;
    unsigned char *copia = (unsigned char *)malloc(n);
    int volta, y0, y1;
    memcpy(copia, grande, n);
    d = gif_dec_abrir(copia, n, W, H);
    assert(d && gif_dec_quadros(d) == 5);
    for (volta = 0; volta < 2; volta++)
      for (k = 0; k < 5; k++) {
        assert(gif_dec_proximo(d, &y0, &y1) == k);
        modelo(W, H, q, 5, k, esperado);
        assert(!memcmp(gif_dec_composta(d), esperado, (size_t)W * H * 4));
        // Output of the same size: it is the screen itself.
        assert(!memcmp(gif_dec_saida(d), esperado, (size_t)W * H * 4));
        if (k == 0) assert(y0 == 0 && y1 == H);
        if (k == 1) assert(y0 == 5 && y1 == 17);           // only its rectangle
        if (k == 2) assert(y0 == 3 && y1 == 33);           // its own plus 1's disposal 2
        if (k == 3) assert(y0 == 3 && y1 == 33);           // its own (20-30) plus 2's 3 restored
        if (k == 4) assert(y0 == 30 && y1 == H);           // 3 (disposal 0) does not move; clipped at the edge
      }
    gif_dec_fechar(d);
    puts("ok  decodificador: LZW, paleta local, entrelacado, transparencia e descartes 1/2/3 batem com o modelo"); }

  // FULL TABLE: 320x200 of 256-color noise overflows the 4096 codes
  // several times (CLEAR in the middle of the frame).
  { Q r[2] = { { 0, 0, MAXW, MAXH, 0, -1, 0, 0 }, { 0, 0, MAXW, MAXH, 0, -1, 0, 0 } };
    GifDec *d;
    unsigned char *copia;
    int y0, y1;
    for (i = 0; i < MAXW * MAXH; i++) { rnd = rnd * 1103515245u + 12345u; idxDe[0][i] = (unsigned char)(rnd >> 16); idxDe[1][i] = (unsigned char)(i & 255); }
    n = montarGif(MAXW, MAXH, 8, r, 2);
    copia = (unsigned char *)malloc(n);
    memcpy(copia, grande, n);
    d = gif_dec_abrir(copia, n, MAXW, MAXH);
    assert(d);
    for (k = 0; k < 2; k++) {
      assert(gif_dec_proximo(d, &y0, &y1) == k);
      modelo(MAXW, MAXH, r, 2, k, esperado);
      assert(!memcmp(gif_dec_composta(d), esperado, (size_t)MAXW * MAXH * 4));
    }
    gif_dec_fechar(d);
    puts("ok  decodificador: 256 cores com a tabela de 4096 codigos enchendo e recomecando"); }

  // REDUCTION: 4x2 -> 2x1. Each output pixel is the average of a 2x2 block; a
  // half-transparent block ends up with half alpha and the color of the opaque ones only.
  { Q r[2] = { { 0, 0, 4, 2, 0, 0, 0, 0 }, { 0, 0, 1, 1, 0, -1, 0, 0 } };
    GifDec *d;
    unsigned char *copia;
    const unsigned char *o;
    int y0, y1, sw, sh;
    palG[0] = rgba(0, 0, 0); palG[1] = rgba(100, 0, 0); palG[2] = rgba(0, 200, 0); palG[3] = rgba(0, 0, 40);
    // linha 0: 1 1 | 2 0     linha 1: 1 1 | 0 3      (0 = transparente)
    { static const unsigned char px[8] = { 1, 1, 2, 0, 1, 1, 0, 3 }; memcpy(idxDe[0], px, 8); }
    idxDe[1][0] = 1;
    n = montarGif(4, 2, 2, r, 2);
    gif_tamanho_saida(4, 2, 2, &sw, &sh);
    assert(sw == 2 && sh == 1);
    gif_tamanho_saida(4, 2, 480, &sw, &sh);            // nunca amplia
    assert(sw == 4 && sh == 2);
    copia = (unsigned char *)malloc(n);
    memcpy(copia, grande, n);
    d = gif_dec_abrir(copia, n, 2, 1);
    assert(d);
    assert(gif_dec_proximo(d, &y0, &y1) == 0 && y0 == 0 && y1 == 1);
    o = gif_dec_saida(d);
    assert(o[0] == 100 && o[1] == 0 && o[2] == 0 && o[3] == 255);
    assert(o[4] == 0 && o[5] == 100 && o[6] == 20 && o[7] == 127);   // (0,200,0)+(0,0,40) em 2 de 4
    gif_dec_fechar(d);
    puts("ok  reducao por media de caixa, com alfa proporcional e cor so dos opacos"); }

  // FILE CORRUPTED OR CUT AT ANY POINT: does not read outside (SANITIZE=1),
  // does not hang, and what opens decodes without failing.
  { Q r[2] = { { 0, 0, 16, 8, 2, 3, 1, 1 }, { 4, 2, 16, 8, 3, -1, 0, 0 } };
    size_t corte, inteiro;
    for (i = 0; i < 16 * 8; i++) { idxDe[0][i] = (unsigned char)(i % 5); idxDe[1][i] = (unsigned char)((i / 9) & 15); }
    inteiro = montarGif(16, 8, 4, r, 2);
    for (corte = 0; corte <= inteiro; corte++) {
      unsigned char *copia = (unsigned char *)malloc(corte ? corte : 1);
      GifDec *d;
      int y0, y1, v;
      memcpy(copia, grande, corte);
      d = gif_dec_abrir(copia, corte, 8, 4);
      if (!d) continue;                                  // abrir liberou `copia`
      for (v = 0; v < 5; v++) assert(gif_dec_proximo(d, &y0, &y1) >= 0 && y0 >= 0 && y1 <= 4);
      gif_dec_fechar(d);
    }
    // LZW bytes swapped for garbage: the frame comes out half done, with no crash.
    for (corte = 20; corte < inteiro; corte += 3) {
      unsigned char *copia = (unsigned char *)malloc(inteiro);
      GifDec *d;
      int y0, y1, v;
      memcpy(copia, grande, inteiro);
      copia[corte] ^= 0xA5;
      d = gif_dec_abrir(copia, inteiro, 16, 8);
      if (!d) continue;
      for (v = 0; v < 4; v++) assert(gif_dec_proximo(d, &y0, &y1) >= 0);
      gif_dec_fechar(d);
    }
    // A giant screen (lying header) does not reach malloc.
    { unsigned char *copia = (unsigned char *)malloc(inteiro);
      memcpy(copia, grande, inteiro);
      copia[6] = copia[7] = copia[8] = copia[9] = 0xFF;
      assert(gif_dec_abrir(copia, inteiro, 8, 4) == NULL); }
    assert(gif_dec_abrir(NULL, 0, 1, 1) == NULL);
    puts("ok  decodificador: cortado em qualquer ponto, LZW com lixo e tela gigante nao derrubam nada"); }
}

// THE THREAD: the strips, summed in order over the previous frame, rebuild
// exactly the output of the synchronous decoder — in two loops, with the
// consumer deliberately lagging so the queue fills.
static void fio(void) {
  enum { W = 64, H = 40, SW = 21, SH = 13 };
  Q q[5];
  size_t n;
  int i, x, y, k;
  unsigned rnd = 777;
  static unsigned char recon[SW * SH * 4];
  USAR_GRANDE();
  for (i = 0; i < 256; i++) palG[i] = rgba(i, (i * 5) & 255, 255 - i);
  q[0] = (Q){ 0, 0, W, H, 1, -1, 0, 0 };
  for (y = 0; y < H; y++) for (x = 0; x < W; x++) { rnd = rnd * 1103515245u + 12345u; idxDe[0][y * W + x] = (unsigned char)((rnd >> 16) & 15); }
  q[1] = (Q){ 8, 30, 10, 6, 2, -1, 0, 0 };
  memset(idxDe[1], 4, 60);
  q[2] = (Q){ 40, 2, 20, 10, 3, 2, 0, 0 };
  for (i = 0; i < 200; i++) idxDe[2][i] = (unsigned char)(i % 3);
  q[3] = (Q){ 0, 0, 5, 5, 0, -1, 0, 0 };
  memset(idxDe[3], 11, 25);
  n = montarGif(W, H, 4, q, 4);

  { unsigned char *c1 = (unsigned char *)malloc(n), *c2 = (unsigned char *)malloc(n);
    GifDec *ref;
    GifFio *f;
    int passos = 0, sw, sh, nq;
    memcpy(c1, grande, n); memcpy(c2, grande, n);
    ref = gif_dec_abrir(c1, n, SW, SH);
    f = gif_fio_abrir(c2, n, SW, SH);
    assert(ref && f);
    gif_fio_tamanho(f, &sw, &sh, &nq);
    assert(sw == SW && sh == SH && nq == 4);
    assert(gif_fio_nominal(f) == 4 * 40);
    while (passos < 8) {
      GifFaixa fx;
      int y0, y1;
      struct timespec z = { 0, 2 * 1000 * 1000 };
      if (!gif_fio_pegar(f, &fx)) { nanosleep(&z, NULL); continue; }
      k = gif_dec_proximo(ref, &y0, &y1);
      assert(fx.quadro == k && fx.y0 == y0 && fx.y1 == y1 && fx.atraso == 40);
      if (fx.y1 > fx.y0) memcpy(recon + (size_t)fx.y0 * SW * 4, fx.px, (size_t)(fx.y1 - fx.y0) * SW * 4);
      gif_fio_devolver(f);
      assert(!memcmp(recon, gif_dec_saida(ref), sizeof recon));
      passos++;
      if (passos == 3) { struct timespec zz = { 0, 30 * 1000 * 1000 }; nanosleep(&zz, NULL); }
    }
    { int nq2; double ms; gif_fio_medida(f, &nq2, &ms); assert(nq2 >= 8 && ms >= 0.0); }
    gif_fio_fechar(f);
    gif_dec_fechar(ref); }

  // Closing with a full queue and with the thread mid-frame: does not wait, does not
  // leak, does not use freed memory (SANITIZE=1). Twenty times in a row.
  for (i = 0; i < 20; i++) {
    unsigned char *c = (unsigned char *)malloc(n);
    GifFio *f;
    memcpy(c, grande, n);
    f = gif_fio_abrir(c, n, SW, SH);
    assert(f);
    if (i & 1) { struct timespec z = { 0, 1000 * 1000 }; nanosleep(&z, NULL); }
    gif_fio_fechar(f);
  }
  { struct timespec z = { 0, 50 * 1000 * 1000 }; nanosleep(&z, NULL); }  // os fios saem
  assert(gif_fio_abrir(NULL, 0, 1, 1) == NULL);
  puts("ok  fio de decode: faixas em ordem reconstroem a saida, fechar nao espera nem vaza");
}

// --- casos ------------------------------------------------------------------
int main(void) {
  // A) ONE FRAME IS NOT AN ANIMATION. It is the still cover, which is the common case: most
  //    folders have no focus GIF, and those that have a single image cannot
  //    enter the animation path — there the frame would be recomposed on every
  //    loop with nothing changing on screen.
  cabecalho("GIF89a", 1);
  quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  um quadro nao e animacao");

  // B) TWO FRAMES ARE. The minimum that makes the detector say yes.
  cabecalho("GIF89a", 1);
  quadro(0);
  quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 1);
  puts("ok  dois quadros sao animacao");

  // C) GIF87a COUNTS TOO. The detector compares only "GIF8" on purpose: 87a and
  //    89a have the same block structure, and refusing 87a would reject a
  //    valid file over one digit.
  cabecalho("GIF87a", 1);
  quadro(0);
  quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 1);
  puts("ok  GIF87a de dois quadros tambem e animacao");

  // D) GRAPHIC CONTROL EXTENSION BEFORE EACH FRAME. It is the real shape of an animated
  //    GIF — without it there is no delay between frames. The extension is NOT a
  //    frame: counting blocks instead of images would give 4 here.
  cabecalho("GIF89a", 1);
  extensaoNetscape();
  controleGrafico(); quadro(0);
  controleGrafico(); quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 1);
  puts("ok  extensao de controle grafico nao vira quadro");

  //    AND the same file with only ONE frame is still not an animation: it proves
  //    that the "yes" above came from the images and not from the extensions.
  cabecalho("GIF89a", 1);
  extensaoNetscape();
  controleGrafico(); quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  extensoes sozinhas nao fazem um quadro virar dois");

  // E) LOCAL PALETTE. It sits BETWEEN the image descriptor and the data, and its
  //    size comes from the bits of the descriptor itself. Anyone who skips 9 fixed bytes
  //    lands inside the palette, reads a color as if it were a block separator and
  //    gives up — the animated GIF would pass for a still one.
  cabecalho("GIF89a", 0);          // no global palette: only the local one exists
  controleGrafico(); quadro(1);
  controleGrafico(); quadro(1);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 1);
  puts("ok  paleta local nao desalinha a leitura dos blocos");

  // F) TRUNCATED AT ANY POINT. An interrupted download, or a CDN error body
  //    saved under the file name, arrives like this.
  //
  //    These are three assertions in a single sweep:
  //      - IT TERMINATES. If the walk went into a loop (a zero-size sub-block that
  //        did not close the chain, a `p` that does not advance) the test would never
  //        end, and that is a failure as visible as an assert.
  //      - IT DOES NOT READ OUTSIDE. Only worth anything running with SANITIZE=1; without ASan the
  //        invalid read would go unnoticed.
  //      - IT DOES NOT INVENT. While the file ends before the second frame's
  //        separator, there is no way for there to be two frames: the answer must be 0.
  cabecalho("GIF89a", 1);
  controleGrafico(); quadro(1);
  controleGrafico(); quadro(1);
  controleGrafico(); quadro(1);
  fim();
  assert(offSegundoQuadro > 0 && offSegundoQuadro < nbuf);
  { size_t corte;
    size_t inteiro = nbuf;
    for (corte = 0; corte <= inteiro; corte++) {
      int r;
      gravar(corte);
      r = gif_animado(CAMINHO);
      assert(r == 0 || r == 1);
      if (corte <= offSegundoQuadro + 1) assert(r == 0);
    }
    // The whole file, at the end of the sweep, is still an animation: the
    // sweep must not have left any state behind.
    gravarTudo();
    assert(gif_animado(CAMINHO) == 1); }
  puts("ok  truncado em qualquer ponto termina, nao le fora e nao inventa quadro");

  // G) SUB-BLOCK THAT PROMISES MORE BYTES THAN THE FILE HAS. It is not accidental
  //    truncation: it is the size field LYING, which is how a corrupted file
  //    takes down a naive reader. `p + len > n` is the guard.
  cabecalho("GIF89a", 1);
  b1(0x2C);
  b2(0); b2(0); b2(2); b2(2);
  b1(0x00);
  b1(2);
  b1(0xFF);                        // 255 bytes of data that do not exist
  b1(0x00); b1(0x00);
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  sub-bloco maior que o arquivo nao le fora do buffer");

  //    The same lie inside an EXTENSION, which follows another branch of the code.
  cabecalho("GIF89a", 1);
  b1(0x21); b1(0xF9);
  b1(0xFF);
  b1(0x00);
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  extensao com tamanho mentiroso nao le fora do buffer");

  // H) UNKNOWN SEPARATOR. A byte that is not 0x21, 0x2C or 0x3B means
  //    the read got lost; going on would be reading noise as structure.
  cabecalho("GIF89a", 1);
  quadro(0);
  b1(0x99);
  quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  separador desconhecido para a leitura em vez de adivinhar");

  // I) NOT A GIF. The disk cache accepts JPEG, PNG, GIF and WEBP in the same place,
  //    so most of the files that arrive here are NOT GIFs.
  { unsigned char jpeg[64];
    memset(jpeg, 0x20, sizeof jpeg);
    jpeg[0] = 0xFF; jpeg[1] = 0xD8; jpeg[2] = 0xFF; jpeg[3] = 0xE0;
    gravarBruto(jpeg, sizeof jpeg); }
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  arquivo que nao e GIF devolve 0");

  //    Including one that STARTS similar: "GIF7" is not a GIF signature.
  cabecalho("GIF7xx", 1);
  quadro(0);
  quadro(0);
  fim();
  gravarTudo();
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  assinatura parecida nao passa por GIF");

  // J) EMPTY FILE, and the one too short to have a header.
  gravarBruto((const unsigned char *)"", 0);
  assert(gif_animado(CAMINHO) == 0);
  gravarBruto((const unsigned char *)"GIF89a\0\0\0\0\0\0", 12);
  assert(gif_animado(CAMINHO) == 0);
  puts("ok  arquivo vazio e arquivo curto demais devolvem 0");

  // K) WHAT DOES NOT EVEN GET TO BE A FILE. gif_animado is called with whatever the disk
  //    cache returns, and it returns NULL while the download has not arrived.
  assert(gif_animado(NULL) == 0);
  assert(gif_animado("") == 0);
  assert(gif_animado("/tmp/nuvio-gif-que-nao-existe.gif") == 0);
  puts("ok  NULL, vazio e caminho inexistente devolvem 0");

  // L) OUTSIDE TIZEN THERE IS NO ANIMATION, and that is a contract and not an accident: the
  //    LG TV's SDL2_image only exports IMG_LoadGIF_RW, which returns ONE frame.
  //    See the header of src/gif.h. Calling it anyway must be harmless.
  cabecalho("GIF89a", 1);
  quadro(0); quadro(0);
  fim();
  gravarTudo();
  assert(gif_textura(CAMINHO, 480) == 0);
  assert(gif_textura(NULL, 480) == 0);
  gif_parar();
  gif_parar();                     // duas vezes seguidas nao pode reclamar
  puts("ok  fora do Tizen gif_textura devolve 0 e gif_parar e inofensiva");

  // M) THE MAPPING. Finding the frames is not enough: the decoder needs the
  //    rectangle, the delay, the disposal and the byte range of each one.
  { GifQuadro q[8];
    int n;

    cabecalho("GIF89a", 1);
    controleGrafico(); quadro(0);
    controleGrafico(); quadro(1);
    fim();
    n = gif_mapear(buf, nbuf, q, 8);
    assert(n == 2);
    // The delay comes from the graphic control: 10 hundredths are 100 ms.
    assert(q[0].atraso == 100 && q[1].atraso == 100);
    assert(q[0].descarte == 0 && q[1].descarte == 0);
    assert(q[0].esq == 0 && q[0].topo == 0 && q[0].larg == 2 && q[0].alt == 2);
    // THE SECOND FRAME HAS A LOCAL PALETTE, and it is INSIDE the frame's range:
    // decoding without it would give a frame with another one's colors.
    assert(q[1].fim - q[1].ini > q[0].fim - q[0].ini);
    assert(q[0].gceN == 8 && buf[q[0].gce] == 0x21 && buf[q[0].gce + 1] == 0xF9);
    puts("ok  mapeamento acha os quadros, o controle grafico e a paleta local");

    // With no graphic control at all the frame still needs a step: 100 ms,
    // which is what the browser uses when the GIF says nothing.
    cabecalho("GIF89a", 1);
    quadro(0); quadro(0);
    fim();
    n = gif_mapear(buf, nbuf, q, 8);
    assert(n == 2 && q[0].atraso == 100 && q[0].descarte == 0);

    // DISPOSAL METHOD 2 (clears the frame's area before the next one) and a delay
    // of 3 hundredths. Without reading the disposal, a partial-frame GIF turns into dirt
    // accumulated on screen.
    cabecalho("GIF89a", 1);
    b1(0x21); b1(0xF9); b1(4); b1(2 << 2); b2(3); b1(0x00); b1(0x00);
    quadro(0);
    fim();
    n = gif_mapear(buf, nbuf, q, 8);
    assert(n == 1 && q[0].descarte == 2 && q[0].atraso == 30);

    // A DELAY OF 1 HUNDREDTH BECOMES 100 ms, which is what every browser does with old
    // GIFs recorded with 0 or 1. Without this the frame would change on every loop
    // of the draw loop.
    cabecalho("GIF89a", 1);
    b1(0x21); b1(0xF9); b1(4); b1(0x00); b2(1); b1(0x00); b1(0x00);
    quadro(0);
    fim();
    n = gif_mapear(buf, nbuf, q, 8);
    assert(n == 1 && q[0].atraso == 100);

    // What does not even get to be a GIF becomes no frame at all, and with an invalid
    // parameter nothing gets knocked over.
    assert(gif_mapear(NULL, 0, q, 8) == 0);
    assert(gif_mapear(buf, nbuf, q, 0) == 0);
    assert(gif_mapear((const unsigned char *)"nao e gif de jeito nenhum", 25, q, 8) == 0);
    puts("ok  atraso, descarte e limites do mapeamento"); }

  // N) THE RAM BUDGET (24/09/2026). The three avatar GIFs from the 1 GB TV
  //    that died (records 2340/2341/2351) and the collection ones already seen on 2 GB.
  { const size_t MB = 1024 * 1024;
    size_t g35 = gif_custo(35, 512, 512), g75 = gif_custo(75, 500, 375), g51 = gif_custo(51, 360, 360);
    assert(g35 == (size_t)35 * 512 * 512 * 4);
    assert(gif_custo(0, 512, 512) == 0 && gif_custo(3, 0, 10) == 0 && gif_custo(3, 10, -1) == 0);
    // 1 GB (the deviceMemory of the Samsung in the records) and less: animates nothing.
    assert(gif_orcamento_para(1.0) == 0);
    assert(gif_orcamento_para(0.5) == 0);
    assert(gif_orcamento_para(0.25) == 0);
    // 2 GB: the two smallest animate, the 75-frame one stays still; the
    // collection ones (21x498x448 from rawldon, 45x480x270) keep animating.
    assert(gif_orcamento_para(2.0) == 48 * MB);
    assert(g35 <= gif_orcamento_para(2.0));
    assert(g51 <= gif_orcamento_para(2.0));
    assert(g75 > gif_orcamento_para(2.0));
    assert(gif_custo(21, 498, 448) <= gif_orcamento_para(2.0));
    assert(gif_custo(45, 480, 270) <= gif_orcamento_para(2.0));
    // A browser that does not report: the same 2 GB cap, not "no cap".
    assert(gif_orcamento_para(0.0) == 48 * MB);
    assert(gif_orcamento_para(-1.0) == 48 * MB);
    // 4 GB or more: what it always was.
    assert(gif_orcamento_para(4.0) == GIF_SEM_TETO);
    assert(gif_orcamento_para(8.0) == GIF_SEM_TETO);
    // Outside Tizen gif_pode_animar is still 0 and gif_ocioso is harmless.
    assert(gif_pode_animar() == 0);
    gif_ocioso(); gif_ocioso();
    puts("ok  orcamento por RAM: 1 GB parado, 2 GB ate 48 MB por volta, 4 GB sem teto"); }

  decodificador();
  fio();

  remove(CAMINHO);
  puts("gif: tudo ok");
  return 0;
}
