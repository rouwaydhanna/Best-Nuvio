// See teclado.h for why this modal exists and what it does NOT try to be.
#include "teclado.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"
#include "idioma.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

// THE SAME MEASUREMENTS AS THE SEARCH GRID (busca.c): 74 key with a 12 gap, and
// the same 10% growth on focus. Not a coincidence nor a copy — it is the
// size already measured for a key you can hit with the D-pad at three meters, and
// two grids in the same app with different key sizes read as two
// apps.
#define TE_TECLA     74.0f
#define TE_GAP       12.0f
#define TE_COLS       6
// A LONG ALPHABET GETS COLUMNS, NOT ROWS (#88). The Xtream user/password one
// has 73 symbols: in 6 columns it needed 13 rows, the ceiling is 7 character rows
// (8 with delete/clear/done = 1080 px of modal, the whole screen), and everything
// after index 42 — 'Q' onward, ALL the digits — was outside the grid,
// neither drawn nor reachable. The user photographed the keyboard cut off at "P".
//
// 13 is half the Latin alphabet: the grid reads a-m / n-z / A-M / N-Z /
// 0-9._- / @!#$%&*+=, each row half of something the person already knows,
// and it fits in 6 rows — the SAME height as the default keyboard (994 px). Width:
// 13 x 74 + 12 x 12 = 1106 of grid, 1194 of modal, 363 of slack on each side
// at 1920. Scrolling was discarded: with everything in view there is no "there is more below"
// for the person to guess, and each extra key of distance on the D-pad costs the
// same as on a scrolled grid.
//
// Only kicks in above 42 (7 x 6): default (36), portal (39) and MAC (17) stay
// at 6 columns, pixel for pixel the layout from before.
#define TE_COLS_LONGO 13
// Column ceiling: an alphabet that would not fit even in 13 x 7 (91+) widens up to here,
// 20 x 74 + 19 x 12 = 1708 + 88 = 1796 < 1920. Above 140 symbols the rest
// is left out, as it was before — no caller comes close.
#define TE_COLS_MAX  20
// CEILING on character rows + the delete/clear/done one. The DEFAULT alphabet
// takes 6 (36 characters); the IPTV portal's needs a dot, colon
// and hyphen besides a-z0-9, and does not fit in 36. Whoever opens picks the
// alphabet, and the modal adjusts — the real rows are `nFileiras`.
#define TE_FILEIRAS_MAX 8
#define TE_FILEIRAS_PAD 7          // 6 of a-z0-9 + 1 of delete/clear/done
#define TE_PASSO     (TE_TECLA + TE_GAP)

#define TE_ESCALA     0.10f

// Box for one typed character. 6 of them with a 12 gap fit in the 504 of the
// 6-column grid, and the per-character box is what makes the code DICTATABLE over the phone:
// separate, nobody confuses "rn" with "m" nor counts a wrong letter.
#define TE_CX        76.0f
#define TE_CY        92.0f
#define TE_CGAP      12.0f
// Floor for the per-character box width: below this the TXT_TITULO2 glyph
// does not fit and the letters overlap. Measured on the owner's screenshot with maxN=24,
// where the math gave 9.5 px per box.
#define TE_CX_MIN    44.0f
#define TE_CAMPO_PAD 18.0f

#define TE_PAD       44.0f
// TITLE (46) + HINT in up to two lines (2 x 28) + BOXES (92) + gaps.
//
// IT WAS 176, OFF THE TOP OF THE HEAD, and the first screenshot showed the result: the boxes for
// what was typed were born ABOVE the hint line and the two overlapped. The
// height of a modal's header is not estimated — it is the sum of what is
// inside it.
#define TE_DICA_Y    (TE_PAD + 50.0f)
#define TE_DICA_H     56.0f
#define TE_CAIXA_Y   (TE_DICA_Y + TE_DICA_H + 10.0f)
// 44 OF SLACK UP TO THE GRID, and not 26: the boxes for what was typed have the
// same width as the keys, and stuck against them the first screenshot read as a
// SEVENTH ROW of the keyboard instead of "what you already typed".
#define TE_CAB       (TE_CAIXA_Y + campoH() + 44.0f)
#define TE_RODAPE    64.0f
#define TE_W        (gradeW() + TE_PAD * 2.0f)

#define TE_X        ((NV_TELA_W - TE_W) * 0.5f)


static const char *ALFABETO = "abcdefghijklmnopqrstuvwxyz0123456789";

static int   aberto, fileira, coluna;
// Character column from which the focus went down to delete/clear/done. Without it,
// going up from "done" (column 2) on a 13-wide grid landed on 'c', ten keys from
// where the person was; with it, it returns to the same key.
static int   colunaAntes;
static float anim, focoAnim[TE_FILEIRAS_MAX][TE_COLS_MAX];
static const char *alfabetoAtual = NULL;   // NULL = o padrao
static int   nFileiras = TE_FILEIRAS_PAD;
static int   nCols = TE_COLS;
// KEY MODE (teclado_abrir_chave): a long fixed-length code such as an API key.
// The fixed prefix is not typed, the grid is hex only, and the field shows the
// code in groups of four on four lines with dim slots for what is missing, so
// the person can check it against the phone or laptop screen group by group.
static int   modoChave;
static char  prefixoChave[24];
static Uint32 avisoChaveAte;
#define TE_CH_LINHA  50.0f
#define TE_CH_LINHAS 4
static float campoH(void) {
  return modoChave ? (float)TE_CH_LINHAS * TE_CH_LINHA + 30.0f : TE_CY;
}

static float gradeW(void) {
  return (float)nCols * TE_TECLA + (float)(nCols - 1) * TE_GAP;   // 504 com 6
}

// The modal's height depends on how many rows the alphabet asked for, so the three
// measurements that depend on it became a function. They are still the same calculation.
static float gradeH(void) {
  return (float)nFileiras * TE_TECLA + (float)(nFileiras - 1) * TE_GAP;
}
static float teH(void) { return TE_CAB + gradeH() + TE_RODAPE + TE_PAD; }
static float teY(void) { return (NV_TELA_H - teH()) * 0.5f; }
static const char *alfa(void) { return alfabetoAtual ? alfabetoAtual : ALFABETO; }
static char  texto[TECLADO_MAX + 1];
static int   n, maxN, resultado;
static char  tituloAtual[96], dicaAtual[160];

const char *teclado_alfabeto(void) { return ALFABETO; }
int teclado_aberto(void) { return aberto; }
const char *teclado_texto(void) {
  static char saida[TECLADO_MAX + 32];
  if (!modoChave) return texto;
  if (!n) return "";
  snprintf(saida, sizeof saida, "%s%s", prefixoChave, texto);
  return saida;
}

int teclado_resultado(void) {
  int r = resultado;
  resultado = TECLADO_NADA;
  return r;
}

void teclado_abrir(const char *titulo, const char *dica, int max) {
  teclado_abrir_com(titulo, dica, max, NULL, NULL);
}

void teclado_abrir_com(const char *titulo, const char *dica, int max,
                       const char *alfabeto, const char *inicial) {
  int letras;
  modoChave = 0; prefixoChave[0] = 0; avisoChaveAte = 0;
  alfabetoAtual = (alfabeto && *alfabeto) ? alfabeto : NULL;
  letras = (int)strlen(alfa());
  // Columns: 6, or 13 when 7 rows of 6 are not enough (see TE_COLS_LONGO),
  // or whatever makes it fit in 7 rows, up to TE_COLS_MAX.
  nCols = TE_COLS;
  if (letras > (TE_FILEIRAS_MAX - 1) * TE_COLS) {
    nCols = TE_COLS_LONGO;
    if (letras > (TE_FILEIRAS_MAX - 1) * nCols)
      nCols = (letras + TE_FILEIRAS_MAX - 2) / (TE_FILEIRAS_MAX - 1);
    if (nCols > TE_COLS_MAX) nCols = TE_COLS_MAX;
  }
  // Character rows = as many as the alphabet asks for, rounding up,
  // plus the delete/clear/done one. The ceiling exists because `focoAnim` is a fixed
  // vector and because a grid taller than this does not fit on the screen.
  nFileiras = (letras + nCols - 1) / nCols + 1;
  if (nFileiras > TE_FILEIRAS_MAX) nFileiras = TE_FILEIRAS_MAX;
  if (nFileiras < 2) nFileiras = 2;
  aberto = 1;
  SDL_StartTextInput();
  fileira = 0; coluna = 0; colunaAntes = 0;
  resultado = TECLADO_NADA;
  maxN = max > 0 && max <= TECLADO_MAX ? max : TECLADO_MAX;
  // INITIAL TEXT: editing an already registered portal must not force retyping
  // the whole address. Cut at maxN, never truncated in the middle of anything because
  // the alphabet is one byte per character.
  snprintf(texto, sizeof texto, "%s", inicial ? inicial : "");
  texto[maxN] = 0;
  n = (int)strlen(texto);
  snprintf(tituloAtual, sizeof tituloAtual, "%s", titulo ? titulo : "");
  snprintf(dicaAtual,   sizeof dicaAtual,   "%s", dica   ? dica   : "");
  memset(focoAnim, 0, sizeof focoAnim);
}

void teclado_abrir_chave(const char *titulo, const char *dica,
                         const char *prefixo, int digitos) {
  teclado_abrir_com(titulo, dica, digitos, "0123456789abcdef", NULL);
  modoChave = 1;
  snprintf(prefixoChave, sizeof prefixoChave, "%s", prefixo ? prefixo : "");
}

// Typed or pasted text. In key mode a pasted whole key ("sk_live_…") loses its
// prefix, letters are lowercased and spaces, dashes and line breaks between
// groups are dropped, so pasting from a password manager just works.
static void inserir(const char *p) {
  if (!p) return;
  if (modoChave && prefixoChave[0]) {
    const char *q = strstr(p, prefixoChave);
    if (q) p = q + strlen(prefixoChave);
  }
  for (; *p && n < maxN; p++) {
    char ch = modoChave ? (char)tolower((unsigned char)*p) : *p;
    if (ch && strchr(alfa(), ch)) texto[n++] = ch;
  }
  texto[n] = 0;
}

static int colunasDe(int f) {
  int n;
  if (f >= nFileiras - 1) return 3;         // apagar / limpar / pronto
  // THE LAST CHARACTER ROW MAY BE PARTIAL: a 39-symbol alphabet fills
  // six columns in six rows and leaves three on the seventh. Without this the focus
  // would enter an empty cell and "type" the byte after the end of the string.
  n = (int)strlen(alfa()) - f * nCols;
  return n > nCols ? nCols : (n > 0 ? n : 1);
}

static GfxRect retangulo(int f, int c) {
  GfxRect r;
  r.y = teY() + TE_CAB + (float)f * TE_PASSO;
  r.h = TE_TECLA;
  if (f < nFileiras - 1) {
    r.x = TE_X + TE_PAD + (float)c * TE_PASSO;
    r.w = TE_TECLA;
  } else {
    r.w = (gradeW() - 2.0f * TE_GAP) / 3.0f;
    r.x = TE_X + TE_PAD + (float)c * (r.w + TE_GAP);
  }
  return r;
}

// The label of the last row. The three keys are the only point in the modal with a
// word instead of a character, and that is why all three are in the i18n table.
static const char *rotuloExtra(int c) {
  return c == 0 ? "apagar" : (c == 1 ? "limpar" : "pronto");
}

static void aplicar(void) {
  if (fileira < nFileiras - 1) {
    if (n < maxN) { texto[n++] = alfa()[fileira * nCols + coluna]; texto[n] = 0; }
    return;
  }
  if (coluna == 0) { if (n > 0) texto[--n] = 0; return; }
  if (coluna == 1) { n = 0; texto[0] = 0; return; }
  // "pronto" (done) with an empty field confirms nothing: whoever gets there
  // without typing wanted to look at the keyboard, and closing the modal with a DONE result
  // would make the friends screen try to link an empty string.
  if (n < 1 && !modoChave) return;
  // A key that is too short is never saved: say how many are missing instead
  // of closing and showing "invalid key" in Settings with no way to fix it.
  if (modoChave && n && n != maxN) { avisoChaveAte = SDL_GetTicks() + 4000; return; }
  aberto = 0;
  SDL_StopTextInput();
  resultado = TECLADO_PRONTO;
}

void teclado_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!aberto) return;
  if (e->type == SDL_TEXTINPUT) { inserir(e->text.text); return; }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // Ctrl+V / Cmd+V from a USB or Bluetooth keyboard pastes the clipboard.
  if (k == SDLK_v && (e->key.keysym.mod & (KMOD_CTRL | KMOD_GUI))) {
    char *clip = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    inserir(clip); SDL_free(clip);
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    aberto = 0;
    SDL_StopTextInput();
    resultado = TECLADO_CANCELOU;
    return;
  }
  if (k == SDLK_UP) {
    if (fileira > 0) {
      if (fileira == nFileiras - 1) coluna = colunaAntes;
      fileira--;
    }
    if (coluna >= colunasDe(fileira)) coluna = colunasDe(fileira) - 1;
    return;
  }
  if (k == SDLK_DOWN) {
    if (fileira + 1 < nFileiras) {
      if (fileira + 1 == nFileiras - 1) colunaAntes = coluna;
      fileira++;
    }
    if (coluna >= colunasDe(fileira)) coluna = colunasDe(fileira) - 1;
    return;
  }
  if (k == SDLK_LEFT)  { if (coluna > 0) coluna--; return; }
  if (k == SDLK_RIGHT) { if (coluna + 1 < colunasDe(fileira)) coluna++; return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (e->key.repeat) return;   // holding OK down does not type the same letter
    aplicar();
    return;
  }
}

void teclado_atualizar(float dt, Uint32 agora) {
  int f, c;
  (void)agora;
  if (!aberto && anim < 0.002f) { anim = 0.0f; return; }
  anim = ajustes_animacoes_reduzidas()
           ? (aberto ? 1.0f : 0.0f)
           : anim_mola(anim, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  for (f = 0; f < nFileiras; f++)
    for (c = 0; c < nCols; c++) {
      float alvo = (aberto && f == fileira && c == coluna) ? 1.0f : 0.0f;
      focoAnim[f][c] = ajustes_animacoes_reduzidas()
        ? alvo : anim_mola(focoAnim[f][c], alvo, dt, NV_MOLA_FOCO);
    }
}

void teclado_desenhar(Uint32 agora) {
  float a = anim_suave(anim), dy, x, y;
  int f, c, i;
  if (anim < 0.01f) return;
  dy = (1.0f - a) * 36.0f;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.76f * anim);
  { GfxRect p = { TE_X, teY() + dy, TE_W, teH() };
    gfx_cor(p, 24.0f / teH(), 0.075f, 0.078f, 0.088f, 0.99f * a); }

  x = TE_X + TE_PAD;
  y = teY() + dy + TE_PAD;
  { TxtLinha t = txt_linha(TXT_HEADLINE, tituloAtual, 245, 248, 255, 255);
    txt_desenhar_alpha(t, x, y, a); }
  // AS A BLOCK: the hint does not fit on a 504px line in Portuguese, and in the screenshot
  // it came out ending in "...que ele te...".
  if (dicaAtual[0])
    txt_bloco(TXT_CAPTION2, dicaAtual, 160, 164, 175,
              x, teY() + dy + TE_DICA_Y, gradeW(), 28.0f, a * 0.9f, 2);

  // WHAT WAS TYPED — in BOXES or in a LINE, and the calculation decides, not
  // the caller.
  //
  // One box per character only works while the box fits the glyph. With
  // maxN = 4 (the friend code) each box is 117 px and the row of empty slots
  // says "three missing" without needing any phrase. With maxN = 24 (the
  // public list search) the same calculation gives 9.5 px per box, and the TXT_TITULO2
  // glyph is over 30: the letters overlapped each other and the
  // owner photographed the result — three "a"s became a smudge on top of a
  // fence of little bars.
  //
  // So: a box only when it fits the glyph (TE_CX_MIN), otherwise a TEXT FIELD
  // with a cursor, which is the right form for free text of any length. And the
  // row of empty slots is not needed here — in a search there is no number of
  // characters to complete.
  if (modoChave) {
    GfxRect campo = { TE_X + TE_PAD, teY() + dy + TE_CAIXA_Y, gradeW(), campoH() };
    int porLinha = (maxN + TE_CH_LINHAS - 1) / TE_CH_LINHAS, g, l;
    char rot[64];
    gfx_cor(campo, 14.0f / campo.h, 1.0f, 1.0f, 1.0f, 0.07f * a);
    for (l = 0; l < TE_CH_LINHAS; l++) {
      float ly = campo.y + 18.0f + (float)l * TE_CH_LINHA, gx = campo.x + 22.0f;
      for (g = 0; g < porLinha; g += 4) {
        int ini = l * porLinha + g, k2;
        char feito[8] = "", falta[16] = "";
        float gw = 0.0f;
        for (k2 = 0; k2 < 4 && ini + k2 < maxN; k2++) {
          if (ini + k2 < n) feito[strlen(feito)] = texto[ini + k2];
          else strcat(falta, "\xC2\xB7");   // middle dot, one per missing character
        }
        if (feito[0]) {
          TxtLinha t = txt_linha(TXT_HEADLINE, feito, 246, 248, 255, 255);
          txt_desenhar_alpha(t, gx, ly, a); gw = t.w;
        }
        if (falta[0]) {
          TxtLinha t = txt_linha(TXT_HEADLINE, falta, 120, 124, 134, 255);
          txt_desenhar_alpha(t, gx + gw, ly, a);
        }
        // Cursor before the next empty slot.
        if (ini <= n && n < ini + 4 && aberto) {
          float op = ajustes_animacoes_reduzidas()
                       ? 0.85f : 0.35f + 0.5f * (((agora / 500) % 2) ? 0.0f : 1.0f);
          gfx_cor((GfxRect){ gx + gw + 1.0f, ly + 4.0f, 3.0f, 30.0f }, 0.5f,
                  0.95f, 0.96f, 0.99f, op * a);
        }
        gx += 118.0f;
      }
    }
    if (avisoChaveAte && SDL_GetTicks() < avisoChaveAte)
      snprintf(rot, sizeof rot, i18n("Faltam %d caracteres"), maxN - n);
    else
      snprintf(rot, sizeof rot, "%s  ·  %d / %d", prefixoChave, n, maxN);
    { int erro = avisoChaveAte && SDL_GetTicks() < avisoChaveAte;
      TxtLinha t = txt_linha(TXT_CAPTION2, rot, erro ? 255 : 160, erro ? 140 : 164,
                             erro ? 120 : 175, 255);
      txt_desenhar_alpha(t, campo.x + campo.w - t.w - 18.0f, campo.y + campo.h + 8.0f, a); }
  } else if ((gradeW() - (float)(maxN - 1) * TE_CGAP) / (float)maxN >= TE_CX_MIN) {
    float bw = (gradeW() - (float)(maxN - 1) * TE_CGAP) / (float)maxN;
    float bx, by = teY() + dy + TE_CAIXA_Y;
    if (bw > TE_CX) bw = TE_CX;
    bx = TE_X + (TE_W - ((float)maxN * bw + (float)(maxN - 1) * TE_CGAP)) * 0.5f;
    for (i = 0; i < maxN; i++) {
      GfxRect b = { bx, by, bw, TE_CY };
      char ch[2];
      // 0.055 of the shorter side, like NV_RAIO_CARD: gfx_cor's radius is a FRACTION,
      // not pixels, and a 12 here would become a pill.
      // THE FILLED ONE MUCH LIGHTER THAN THE EMPTY ONE, for the same reason: with 0.13
      // against 0.09 for a resting key, filled and empty were the same
      // smudge at three meters.
      gfx_cor(b, NV_RAIO_CARD, 1.0f, 1.0f, 1.0f, (i < n ? 0.22f : 0.04f) * a);
      if (i < n) {
        TxtLinha t;
        ch[0] = texto[i]; ch[1] = 0;
        t = txt_linha(TXT_TITULO2, ch, 246, 248, 255, 255);
        txt_desenhar_alpha(t, b.x + (b.w - t.w) * 0.5f,
                           b.y + (b.h - t.h) * 0.5f, a);
      }
      bx += bw + TE_CGAP;
    }
  } else {
    GfxRect campo = { TE_X + TE_PAD, teY() + dy + TE_CAIXA_Y,
                      gradeW(), TE_CY };
    float tx = campo.x + TE_CAMPO_PAD, cursorX = tx;
    gfx_cor(campo, NV_RAIO_CARD, 1.0f, 1.0f, 1.0f, 0.07f * a);
    if (n) {
      TxtLinha t = txt_linha(TXT_TITULO2, texto, 246, 248, 255, 255);
      // TEXT WIDER THAN THE FIELD SCROLLS FROM THE END, not from the start: whoever
      // types needs to see the last letter they pressed, not the first.
      float larg = campo.w - TE_CAMPO_PAD * 2.0f;
      float ox = t.w > larg ? t.w - larg : 0.0f;
      gfx_recorte(campo.x + TE_CAMPO_PAD, campo.y,
                  larg, campo.h);
      txt_desenhar_alpha(t, tx - ox, campo.y + (campo.h - t.h) * 0.5f, a);
      gfx_sem_recorte();
      cursorX = tx + (t.w - ox);
    }
    // CURSOR WITHOUT BLINKING when animations are reduced — blinking is
    // motion, and the rule holds here as it does in the rest of the app.
    { float op = ajustes_animacoes_reduzidas()
                   ? 0.85f
                   : 0.35f + 0.5f * (((agora / 500) % 2) ? 0.0f : 1.0f);
      GfxRect cur = { cursorX + 3.0f, campo.y + 22.0f, 3.0f, campo.h - 44.0f };
      if (cur.x > campo.x + campo.w - TE_CAMPO_PAD)
        cur.x = campo.x + campo.w - TE_CAMPO_PAD;
      gfx_cor(cur, 0.5f, 0.95f, 0.96f, 0.99f, op * a); }
  }

  for (f = 0; f < nFileiras; f++) {
    for (c = 0; c < colunasDe(f); c++) {
      float k = focoAnim[f][c];
      GfxRect base = retangulo(f, c);
      float esc = 1.0f + TE_ESCALA * k;
      GfxRect t;
      const char *s;
      char ch[2];
      int tom;
      base.y += dy;
      t.w = base.w * esc; t.h = base.h * esc;
      t.x = base.x - (t.w - base.w) * 0.5f;
      t.y = base.y - (t.h - base.h) * 0.5f;
      // INVERTS on focus, like the search grid: at three meters, in a grid of
      // 39 equal targets, the inversion is the only contrast you see at a glance.
      gfx_cor(t, NV_RAIO_CARD, 1.0f, 1.0f, 1.0f, anim_mistura(0.09f, 1.0f, k) * a);
      if (f < nFileiras - 1) {
        ch[0] = alfa()[f * nCols + c]; ch[1] = 0;
        s = ch;
      } else {
        s = rotuloExtra(c);
      }
      // THE TEXT COLOR IN A STEP and not interpolated: it is part of the key of
      // text.c's line cache, and a color per frame on 39 keys blows the
      // rasterization budget — and then the key comes out WITHOUT A GLYPH (the long note
      // is in ctxmenu.c). The step falls at k=0.5, where the background is at 0.55
      // luminance and both colors are still legible.
      tom = k >= 0.5f ? 26 : 236;
      { TxtLinha l = txt_linha(f < nFileiras - 1 ? TXT_TITULO3 : TXT_BODY,
                               s, tom, tom, tom, 255);
        txt_desenhar_alpha(l, t.x + (t.w - l.w) * 0.5f,
                           t.y + (t.h - l.h) * 0.5f, a); }
    }
  }

  { TxtLinha t = txt_linha(TXT_CAPTION2,
        "Setas Navegar   OK Digitar   Voltar Cancelar", 155, 159, 169, 255);
    txt_desenhar_alpha(t, x, teY() + dy + teH() - TE_PAD - t.h, a * 0.86f); }
}
